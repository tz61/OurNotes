#include "sync/translation_service.h"

#include <httplib.h>

#include <algorithm>

#include "core/net.h"
#include "core/sync/protocol.h"

namespace on::sync {

namespace {

constexpr const char* kSettings = "translate.json";
constexpr const char* kUsage = "translate-usage.json";

Json readObject(const fs::path& file)
{
    std::error_code ec;
    if (!fs::exists(file, ec))
        return Json::object();
    auto j = Json::parse(readFile(file), nullptr, false);
    return j.is_object() ? j : Json::object();
}

int64_t characters(const std::string& utf8)  // as Google counts them: code points
{
    return std::count_if(utf8.begin(), utf8.end(), [](char c) { return ((unsigned char)c & 0xc0) != 0x80; });
}

std::string month() { return nowIso().substr(0, 7); }

} // namespace

TranslationService::TranslationService(fs::path dir, Ask ask) : dir_(std::move(dir)), ask_(std::move(ask))
{
    if (!ask_)
        ask_ = [](const std::string& key, const std::string& text, const std::string& target) {
            return askGoogle("https://translation.googleapis.com", key, text, target);
        };
}

Json TranslationService::settings() const { return readObject(dir_ / kSettings); }

bool TranslationService::configured() const
{
    std::lock_guard lock(mutex_);
    return !jstr(settings(), "key").empty();
}

void TranslationService::setKey(const std::string& key, int64_t monthlyLimit)
{
    std::lock_guard lock(mutex_);
    auto file = dir_ / kSettings;
    if (key.empty()) {
        std::error_code ec;
        fs::remove(file, ec);
        return;
    }
    // (ournotesd's umask keeps it from others; said again, should another program do this)
    writeFileAtomic(file, Json{{"key", key}, {"monthlyLimit", monthlyLimit}}.dump(2) + "\n");
    std::error_code ec;
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write, ec);
}

int64_t TranslationService::limit() const
{
    std::lock_guard lock(mutex_);
    auto s = settings();
    return s.contains("monthlyLimit") ? jint(s, "monthlyLimit") : kMonthlyLimit;
}

int64_t TranslationService::used() const
{
    std::lock_guard lock(mutex_);
    auto u = readObject(dir_ / kUsage);
    return jstr(u, "month") == month() ? jint(u, "characters") : 0;
}

void TranslationService::count(int64_t n)
{
    std::lock_guard lock(mutex_);
    auto u = readObject(dir_ / kUsage);
    auto s = settings();
    const auto now = month();
    int64_t before = jstr(u, "month") == now ? jint(u, "characters") : 0;
    int64_t most = s.contains("monthlyLimit") ? jint(s, "monthlyLimit") : kMonthlyLimit;
    if (n > 0 && before + n > most)
        throw SyncError("The server's " + std::to_string(most) + " characters for translations are used up for this month.", 429);
    writeFileAtomic(dir_ / kUsage, Json{{"month", now}, {"characters", std::max<int64_t>(0, before + n)}}.dump() + "\n");
}

TranslationService::Answer TranslationService::translate(const std::string& text, const std::string& target)
{
    std::string key;
    {
        std::lock_guard lock(mutex_);
        key = jstr(settings(), "key");
    }
    if (key.empty())
        throw SyncError("This server has no key for translations.", 501);
    const auto n = characters(text);
    if (trim(text).empty() || n > kMaxCharacters)
        throw SyncError("a text of 1 to " + std::to_string(kMaxCharacters) + " characters is needed", 400);
    if (target.empty() || target.size() > 16 ||
        !std::all_of(target.begin(), target.end(), [](unsigned char c) { return std::isalnum(c) || c == '-'; }))
        throw SyncError("invalid language '" + target.substr(0, 16) + "'", 400);
    count(n);  // (before: two at a time do not go over the limit together)
    try {
        return ask_(key, text, target);
    } catch (...) {
        count(-n);  // (nothing came of it)
        throw;
    }
}

TranslationService::Answer TranslationService::askGoogle(const std::string& base, const std::string& key, const std::string& text,
                                                         const std::string& target)
{
    outliveBrokenConnections();
    httplib::Client cli(base);
    if (!cli.is_valid())
        throw SyncError("This server cannot reach Google: it was built without TLS.", 502);
    cli.set_connection_timeout(10);
    cli.set_read_timeout(20);
    cli.set_write_timeout(10);
#ifdef CPPHTTPLIB_SSL_ENABLED
    if (auto file = certificateAuthorities(); !file.empty())
        cli.set_ca_cert_path(file);
#endif
    Json body{{"q", text}, {"target", target}, {"format", "text"}};
    auto res = cli.Post("/language/translate/v2", httplib::Headers{{"X-goog-api-key", key}},
                        body.dump(-1, ' ', false, Json::error_handler_t::replace), "application/json");
    if (!res)
        throw SyncError("The server cannot reach Google: " + httplib::to_string(res.error()), 502);
    auto j = Json::parse(res->body, nullptr, false);
    if (res->status != 200) {
        std::string why = "HTTP " + std::to_string(res->status);
        if (j.is_object() && j.contains("error") && j["error"].is_object() && !jstr(j["error"], "message").empty())
            why = replaceAll(jstr(j["error"], "message"), key, "…");
        throw SyncError("Google does not translate for this server: " + why, 502);
    }
    if (j.is_object() && j.contains("data") && j["data"].is_object() && j["data"].contains("translations")) {
        auto& all = j["data"]["translations"];
        if (all.is_array() && !all.empty() && all[0].is_object() && !jstr(all[0], "translatedText").empty())
            return {jstr(all[0], "translatedText"), jstr(all[0], "detectedSourceLanguage")};
    }
    throw SyncError("Google's answer is not a translation.", 502);
}

} // namespace on::sync
