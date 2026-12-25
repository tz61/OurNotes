#include "formats/speech.h"

#include <algorithm>
#include <array>
#include <cctype>

#include "core/json.h"
#include "core/ascii.h"
#include "core/util.h"
#include "formats/http.h"

namespace on::formats {

namespace {

constexpr int kTimeoutSeconds = 12;
constexpr size_t kMostBytes = 5000;  // of a request's text, with its marks
constexpr const char* kService = "Google's voice";

struct Of {
    const char* language;
    const char* voices;  // a letter, and f or m, for each
};

// (Google's list of 2026-12-25)
constexpr Of kVoices[] = {
    {"am-ET", "AfBm"},
    {"ar-XA", "AfBmCmDf"},
    {"bn-IN", "AfBmCfDm"},
    {"cmn-CN", "AfBmCmDf"},
    {"cmn-TW", "AfBmCm"},
    {"cs-CZ", "Bf"},
    {"da-DK", "FfGm"},
    {"de-DE", "GfHm"},
    {"el-GR", "Bf"},
    {"en-AU", "AfBmCfDm"},
    {"en-GB", "AfBmCfDmFfNfOm"},
    {"en-IN", "AfBmCmDfEfFm"},
    {"en-US", "AmBmCfDmEfFfGfHfImJm"},
    {"es-ES", "EmFfGmHf"},
    {"es-US", "AfBmCm"},
    {"fi-FI", "Bf"},
    {"fil-PH", "AfBfCmDm"},
    {"fr-CA", "AfBmCfDm"},
    {"fr-FR", "FfGm"},
    {"gu-IN", "AfBmCfDm"},
    {"he-IL", "AfBmCfDm"},
    {"hi-IN", "AfBmCmDfEfFm"},
    {"hu-HU", "Bf"},
    {"id-ID", "AfBmCmDf"},
    {"it-IT", "EfFm"},
    {"ja-JP", "AfBfCmDm"},
    {"kn-IN", "AfBmCfDm"},
    {"ko-KR", "AfBfCmDm"},
    {"ml-IN", "AfBmCfDm"},
    {"mr-IN", "AfBmCf"},
    {"ms-MY", "AfBmCfDm"},
    {"nb-NO", "FfGm"},
    {"nl-BE", "CfDm"},
    {"nl-NL", "FfGm"},
    {"pa-IN", "AfBmCfDm"},
    {"pl-PL", "FfGm"},
    {"pt-BR", "AfBmCfDfEm"},
    {"pt-PT", "EfFm"},
    {"ro-RO", "Bf"},
    {"ru-RU", "AfBmCfDmEf"},
    {"sk-SK", "Bf"},
    {"sv-SE", "AfBfCmDfEmFfGm"},
    {"ta-IN", "AfBmCfDm"},
    {"tr-TR", "AfBmCfDfEm"},
    {"uk-UA", "Bf"},
    {"ur-IN", "AfBm"},
    {"vi-VN", "AfBmCfDm"},
};

std::string primary(const std::string& code) { return toLower(code.substr(0, code.find_first_of("-_"))); }

void escapeInto(std::string& out, const char* from, const char* to)
{
    for (; from < to; ++from)
        switch (*from) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&apos;"; break;
        default:
            if ((unsigned char)*from >= 0x20)
                out += *from;
            else
                out += ' ';  // (XML has no other control characters)
        }
}

std::string unmarked(const std::string& text)
{
    std::string out = "<speak>";
    escapeInto(out, text.data(), text.data() + text.size());
    return out + "</speak>";
}

std::string decodeBase64(const std::string& in)
{
    static const auto table = [] {
        std::array<signed char, 256> t{};
        t.fill(-1);
        const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        for (int i = 0; i < 64; ++i)
            t[(unsigned char)letters[i]] = (signed char)i;
        return t;
    }();
    std::string out;
    out.reserve(in.size() / 4 * 3);
    unsigned bits = 0;
    int n = 0;
    for (unsigned char c : in) {
        if (table[c] < 0)
            continue;  // (= at the end)
        bits = bits << 6 | (unsigned)table[c];
        n += 6;
        if (n >= 8) {
            n -= 8;
            out += (char)(bits >> n & 0xFF);
        }
    }
    return out;
}

} // namespace

const std::vector<SpeechVoice>& speechVoices()
{
    static const auto list = [] {
        std::vector<SpeechVoice> out;
        for (auto& of : kVoices)
            for (const char* v = of.voices; *v; v += 2)
                out.push_back({of.language, v[0], v[1] == 'f'});
        return out;
    }();
    return list;
}

std::string speechLanguage(const std::string& language)
{
    auto l = toLower(replaceAll(language, "_", "-"));
    auto p = primary(l);
    if (p == "zh" || p == "cmn" || p == "yue") {
        for (const char* traditional : {"hant", "-tw", "-hk", "-mo"})
            if (l.find(traditional) != std::string::npos)
                return "cmn-TW";
        return p == "yue" ? "cmn-TW" : "cmn-CN";
    }
    if (p == "iw")  // (its former code; so is no for nb)
        p = "he";
    if (p == "no" || p == "nn")
        p = "nb";
    if (p == "tl")
        p = "fil";
    for (auto& of : kVoices)
        if (iequals(of.language, l))
            return of.language;
    for (const char* common : {"en-US", "es-US", "fr-FR", "nl-NL", "pt-BR"})  // (of those with several)
        if (primary(common) == p)
            return p == "es" && l.size() < 4 ? "es-ES" : common;
    for (auto& of : kVoices)
        if (primary(of.language) == p)
            return of.language;
    return {};
}

const SpeechVoice* defaultSpeechVoice(const std::string& language)
{
    const auto code = speechLanguage(language);
    const SpeechVoice* first = nullptr;
    for (auto& v : speechVoices()) {
        if (v.language != code)
            continue;
        if (code == "en-US" && v.letter == 'F')
            return &v;
        if (!first)
            first = &v;
    }
    return first;
}

const SpeechVoice* findSpeechVoice(const std::string& name)
{
    for (auto& v : speechVoices())
        if (v.name() == name)
            return &v;
    return nullptr;
}

std::string speechMarkup(const SpeechRequest& request)
{
    const auto& text = request.text;
    const size_t plain = unmarked(text).size();
    // <mark name="123"/> before each word, or before every second, third... if they are too many
    size_t every = 1;
    auto fits = [&] {
        size_t bytes = plain;
        for (size_t i = 0; i < request.words.size(); i += every)
            bytes += std::to_string(i).size() + 15;
        return bytes <= kMostBytes;
    };
    while (every < request.words.size() && !fits())
        ++every;
    std::string out = "<speak>";
    size_t at = 0;
    for (size_t i = 0; i < request.words.size() && plain < kMostBytes; i += every) {
        const size_t offset = request.words[i].first;
        if (offset < at || offset >= text.size())
            continue;
        escapeInto(out, text.data() + at, text.data() + offset);
        out += "<mark name=\"" + std::to_string(i) + "\"/>";
        at = offset;
    }
    escapeInto(out, text.data() + at, text.data() + text.size());
    return out + "</speak>";
}

std::string speechBody(const SpeechRequest& request)
{
    Json voice;
    const auto* known = findSpeechVoice(request.voice);
    voice["languageCode"] = known ? known->language : request.voice.substr(0, request.voice.find("-Wavenet"));
    voice["name"] = request.voice;
    Json audio;
    audio["audioEncoding"] = request.compressed ? "MP3" : "LINEAR16";
    audio["sampleRateHertz"] = 24000;
    audio["speakingRate"] = std::clamp(request.rate, 0.25, 4.0);
    Json body;
    body["input"]["ssml"] = speechMarkup(request);
    body["voice"] = voice;
    body["audioConfig"] = audio;
    body["enableTimePointing"] = Json::array({"SSML_MARK"});
    return body.dump();
}

int64_t speechCharacters(const SpeechRequest& request)
{
    const auto text = unmarked(request.text);
    return std::count_if(text.begin(), text.end(), [](char c) { return ((unsigned char)c & 0xC0) != 0x80; });
}

Speech parseSpeech(const std::string& body)
{
    Speech out;
    try {
        const auto j = Json::parse(body);
        out.sound = decodeBase64(j.at("audioContent").get<std::string>());
        if (j.contains("timepoints"))
            for (auto& t : j["timepoints"]) {
                const auto name = jstr(t, "markName");
                if (name.empty() || name.size() > 6 || !std::all_of(name.begin(), name.end(), [](unsigned char c) { return ascii::isdigit(c); }))
                    continue;
                // (a time of 0 is left out)
                out.words.push_back({(size_t)std::stoul(name), t.contains("timeSeconds") ? t["timeSeconds"].get<double>() : 0.0});
            }
    } catch (const std::exception&) {
        throw MetadataError(std::string("Unexpected response from ") + kService + ".");
    }
    if (out.sound.empty())
        throw MetadataError(std::string(kService) + " sent no sound.");
    std::stable_sort(out.words.begin(), out.words.end(), [](auto& a, auto& b) { return a.second < b.second; });
    return out;
}

SpeechError speechError(int status, const std::string& body)
{
    std::string message, state, reason;
    try {
        const auto j = Json::parse(body);
        const auto& e = j.at("error");
        message = jstr(e, "message");
        state = jstr(e, "status");
        if (e.contains("details"))
            for (auto& d : e["details"])
                if (d.is_object() && reason.empty())
                    reason = jstr(d, "reason");
    } catch (const std::exception&) {
    }
    if (reason == "API_KEY_INVALID" || status == 401 || status == 403)
        return {SpeechError::Key, "Google does not take the key for its voices" + (message.empty() ? "." : ": " + message)};
    if (status == 429)
        return {SpeechError::Quota, "Google's voices are asked for too much just now" + (message.empty() ? "." : ": " + message)};
    return {SpeechError::Other, std::string(kService) + " returned an error (HTTP " + std::to_string(status) + ")" + (message.empty() ? "." : ": " + message)};
}

struct SpeechService::Connection {
    httplib::Client client;
};

SpeechService::SpeechService(std::string origin) : origin_(std::move(origin)) {}
SpeechService::~SpeechService() = default;

Speech SpeechService::ask(const std::string& key, const SpeechRequest& request)
{
#ifndef CPPHTTPLIB_OPENSSL_SUPPORT
    if (startsWith(origin_, "https:"))
        throw MetadataError("HTTPS is unavailable: this build of OurNotes was compiled without OpenSSL, so it has no "
                            "voices of Google.");
#endif
    const bool kept = connection_ != nullptr;
    if (!connection_) {
        connection_ = std::make_unique<Connection>(Connection{connectTo(origin_, kTimeoutSeconds)});
        connection_->client.set_keep_alive(true);
    }
    // (in a header, not in the address: that is what logs and errors tell)
    const httplib::Headers headers = {{"X-Goog-Api-Key", key}, {"Accept", "application/json"}};
    const auto body = speechBody(request);
    auto res = connection_->client.Post("/v1beta1/text:synthesize", headers, body, "application/json");
    if (!res && kept && res.error() != httplib::Error::ConnectionTimeout && res.error() != httplib::Error::Timeout) {
        // (a connection that was kept may have been ended meanwhile, as when a phone slept)
        connection_.reset();
        return ask(key, request);
    }
    if (!res) {
        const auto error = res.error();
        connection_.reset();
        throwNetworkError(error, "texttospeech.googleapis.com");
    }
    if (res->status != 200)
        throw speechError(res->status, res->body);
    return parseSpeech(res->body);
}

} // namespace on::formats
