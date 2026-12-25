#include "sync/google_service.h"

#include <httplib.h>

#include <algorithm>
#include <cctype>

#include "core/hash.h"
#include "core/ascii.h"
#include "core/net.h"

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

std::string month() { return nowIso().substr(0, 7); }

const char* limitField(GoogleUse use) { return use == GoogleUse::Speech ? "speechLimit" : "monthlyLimit"; }
const char* usedField(GoogleUse use) { return use == GoogleUse::Speech ? "speech" : "characters"; }

int64_t limitOf(const Json& settings, GoogleUse use)
{
    const auto* field = limitField(use);
    return settings.contains(field) ? jint(settings, field) : GoogleService::limitUnlessTold(use);
}

httplib::Client clientFor(const std::string& base)
{
    outliveBrokenConnections();
    httplib::Client cli(base);
    if (!cli.is_valid())
        throw SyncError("Google cannot be reached: this was built without TLS.", 502);
    cli.set_connection_timeout(6);
    cli.set_read_timeout(20);
    cli.set_write_timeout(10);
#ifdef CPPHTTPLIB_SSL_ENABLED
    if (auto file = certificateAuthorities(); !file.empty())
        cli.set_ca_cert_path(file);
#endif
    return cli;
}

// What Google says of it that is not an answer. Why is in `message`, and for machines in the
// `reason` of one of `details`.
[[noreturn]] void refuse(const httplib::Response& res, const std::string& key, const std::string& what)
{
    std::string why, reasons;
    auto j = Json::parse(res.body, nullptr, false);
    if (j.is_object() && j.contains("error") && j["error"].is_object()) {
        auto& e = j["error"];
        why = replaceAll(jstr(e, "message"), key, "…");
        if (e.contains("details") && e["details"].is_array())
            for (auto& d : e["details"])
                if (d.is_object())
                    reasons += jstr(d, "reason") + " ";
    }
    if (why.empty())
        why = "HTTP " + std::to_string(res.status);
    const bool unknown = reasons.find("API_KEY_INVALID") != std::string::npos ||
                         (res.status == 400 && toLower(why).find("api key") != std::string::npos);
    throw GoogleError(what + why, unknown || res.status == 401 || res.status == 403, unknown);
}

} // namespace

const char* googleUseName(GoogleUse use) { return use == GoogleUse::Speech ? "speech" : "translate"; }

std::optional<GoogleUse> googleUseNamed(const std::string& name)
{
    for (auto use : {GoogleUse::Translate, GoogleUse::Speech})
        if (name == googleUseName(use))
            return use;
    return std::nullopt;
}

GoogleAddresses& googleAddresses()
{
    static GoogleAddresses a;
    return a;
}

int64_t googleCharacters(const std::string& text)
{
    return std::count_if(text.begin(), text.end(), [](char c) { return ((unsigned char)c & 0xc0) != 0x80; });
}

GoogleTranslation askGoogle(const std::string& base, const std::string& key, const std::string& text, const std::string& target)
{
    auto cli = clientFor(base);
    Json body{{"q", text}, {"target", target}, {"format", "text"}};
    auto res = cli.Post("/language/translate/v2", httplib::Headers{{"X-goog-api-key", key}},
                        body.dump(-1, ' ', false, Json::error_handler_t::replace), "application/json");
    if (!res)
        throw SyncError("Google cannot be reached: " + httplib::to_string(res.error()), 502);
    if (res->status != 200)
        refuse(*res, key, "Google does not translate: ");
    auto j = Json::parse(res->body, nullptr, false);
    if (j.is_object() && j.contains("data") && j["data"].is_object() && j["data"].contains("translations")) {
        auto& all = j["data"]["translations"];
        if (all.is_array() && !all.empty() && all[0].is_object() && !jstr(all[0], "translatedText").empty())
            return {jstr(all[0], "translatedText"), jstr(all[0], "detectedSourceLanguage")};
    }
    throw SyncError("Google's answer is not a translation.", 502);
}

void askGoogleVoices(const std::string& base, const std::string& key)
{
    auto cli = clientFor(base);
    auto res = cli.Get("/v1/voices?languageCode=en-US", httplib::Headers{{"X-goog-api-key", key}});
    if (!res)
        throw SyncError("Google cannot be reached: " + httplib::to_string(res.error()), 502);
    if (res->status != 200)
        refuse(*res, key, "Google does not speak: ");
}

GoogleService::GoogleService(fs::path dir, Ask ask, AskSpeech askSpeech)
    : dir_(std::move(dir)), ask_(std::move(ask)), askSpeech_(std::move(askSpeech))
{
    if (!ask_)
        ask_ = [](const std::string& key, const std::string& text, const std::string& target) {
            return askGoogle(googleAddresses().translate, key, text, target);
        };
    if (!askSpeech_)
        askSpeech_ = [](const std::string& key) { askGoogleVoices(googleAddresses().speech, key); };
}

Json GoogleService::settings() const { return readObject(dir_ / kSettings); }

void GoogleService::save(const Json& settings)
{
    // (ournotesd's umask keeps it from others; said again, should another program do this)
    auto file = dir_ / kSettings;
    writeFileAtomic(file, settings.dump(2) + "\n");
    std::error_code ec;
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write, ec);
}

bool GoogleService::configured() const { return !key().empty(); }

std::string GoogleService::key() const
{
    std::lock_guard lock(mutex_);
    return jstr(settings(), "key");
}

std::string GoogleService::since() const
{
    std::lock_guard lock(mutex_);
    auto s = settings();
    return jstr(s, "key").empty() ? std::string() : jstr(s, "since");
}

void GoogleService::setKey(const std::string& key)
{
    std::lock_guard lock(mutex_);
    auto s = settings();
    s.erase("key");
    s.erase("since");
    if (!key.empty()) {
        s["key"] = key;
        s["since"] = nowIso();
    }
    std::error_code ec;
    if (s.empty())
        fs::remove(dir_ / kSettings, ec);
    else
        save(s);
}

void GoogleService::setLimit(GoogleUse use, int64_t characters)
{
    std::lock_guard lock(mutex_);
    auto s = settings();
    s[limitField(use)] = characters;
    save(s);
}

int64_t GoogleService::limit(GoogleUse use) const
{
    std::lock_guard lock(mutex_);
    return limitOf(settings(), use);
}

int64_t GoogleService::used(GoogleUse use) const
{
    std::lock_guard lock(mutex_);
    auto u = readObject(dir_ / kUsage);
    return jstr(u, "month") == month() ? jint(u, usedField(use)) : 0;
}

void GoogleService::count(GoogleUse use, int64_t n)
{
    std::lock_guard lock(mutex_);
    auto u = readObject(dir_ / kUsage);
    if (const auto now = month(); jstr(u, "month") != now)
        u = Json{{"month", now}, {"characters", 0}};
    const int64_t before = jint(u, usedField(use)), most = limitOf(settings(), use);
    if (n > 0 && before + n > most)
        throw SyncError("The server's " + std::to_string(most) + " characters for " +
                            (use == GoogleUse::Speech ? "reading aloud" : "translations") + " are used up for this month.",
                        429);
    u[usedField(use)] = std::max<int64_t>(0, before + n);
    writeFileAtomic(dir_ / kUsage, u.dump() + "\n");
}

GoogleService::Check GoogleService::check(const std::string& key)
{
    auto tried = [](auto&& ask) {
        Tried t;
        try {
            ask();
            t.works = true;
        } catch (const GoogleError& e) {
            t.unknownKey = e.unknownKey;
            t.why = e.what();
        } catch (const std::exception& e) {
            t.why = e.what();
        }
        return t;
    };
    Check out;
    out.translate = tried([&] {
        const std::string text = "Good morning";
        count(GoogleUse::Translate, googleCharacters(text));
        try {
            ask_(key, text, "zh-CN");
        } catch (...) {
            count(GoogleUse::Translate, -googleCharacters(text));
            throw;
        }
    });
    out.speech = tried([&] { askSpeech_(key); });
    return out;
}

GoogleService::Answer GoogleService::translate(const std::string& text, const std::string& target)
{
    const auto key = this->key();
    if (key.empty())
        throw SyncError("This server has no key for translations.", 501);
    const auto n = googleCharacters(text);
    if (trim(text).empty() || n > kMaxCharacters)
        throw SyncError("a text of 1 to " + std::to_string(kMaxCharacters) + " characters is needed", 400);
    if (target.empty() || target.size() > 16 ||
        !std::all_of(target.begin(), target.end(), [](unsigned char c) { return ascii::isalnum(c) || c == '-'; }))
        throw SyncError("invalid language '" + target.substr(0, 16) + "'", 400);
    count(GoogleUse::Translate, n);  // (before: two at a time do not go over the limit together)
    try {
        return ask_(key, text, target);
    } catch (...) {
        count(GoogleUse::Translate, -n);  // (nothing came of it)
        throw;
    }
}

std::string GoogleService::idOf(const std::string& key) { return key.empty() ? std::string() : sha256Hex("ournotes key " + key).substr(0, 16); }

bool GoogleService::canBeKey(const std::string& key)
{
    return key.size() >= 8 && key.size() <= 512 && std::all_of(key.begin(), key.end(), [](char c) { return c > ' ' && c < 0x7f && c != '"' && c != '\''; });
}

} // namespace on::sync
