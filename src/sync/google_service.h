#pragma once

#include <functional>
#include <mutex>
#include <optional>
#include <string>

#include "core/json.h"
#include "core/sync/protocol.h"
#include "core/util.h"

namespace on::sync {

// What Google's key is for: each is counted by itself, and has a month's limit of its own.
enum class GoogleUse { Translate, Speech };
const char* googleUseName(GoogleUse use);  // "translate", "speech": in the protocol
std::optional<GoogleUse> googleUseNamed(const std::string& name);

// What Google said no to; the message never has the key in it.
class GoogleError : public SyncError {
public:
    GoogleError(const std::string& message, bool key, bool unknown) : SyncError(message, 502), aboutKey(key), unknownKey(unknown) {}
    bool aboutKey;    // it does not take the key for this, or not from here
    bool unknownKey;  // it knows no such key (any more)
};

struct GoogleTranslation {
    std::string text;
    std::string source;  // the language it was in, as Google names it
};
// Google's Cloud Translation API: a text translated. GoogleError; SyncError 502: out of reach, no answer
GoogleTranslation askGoogle(const std::string& base, const std::string& key, const std::string& text, const std::string& target);
// Whether the Cloud Text-to-Speech API takes the key (it is asked for its voices, which costs nothing)
void askGoogleVoices(const std::string& base, const std::string& key);
// Where the two are; tests put others in their place
struct GoogleAddresses {
    std::string translate = "https://translation.googleapis.com";
    std::string speech = "https://texttospeech.googleapis.com";
};
GoogleAddresses& googleAddresses();
// Characters as Google counts them: code points of the UTF-8
int64_t googleCharacters(const std::string& text);

// The key of Google's Cloud APIs that a server has for those signed in to it, for translations and
// for speech: one, the one given last (`ournotesd google-key`, or by a client). Clients fetch it and
// ask Google themselves; how much is counted here, for all of them together.
//
// The key and the limits are in <dir>/translate.json (from when it was for translations alone), what
// was used this month in <dir>/translate-usage.json; both are read at each request, so that a new
// key needs no restart.
class GoogleService {
public:
    using Answer = GoogleTranslation;
    // Google's answer, or a SyncError that says what is wrong (never with the key in it)
    using Ask = std::function<Answer(const std::string& key, const std::string& text, const std::string& target)>;
    using AskSpeech = std::function<void(const std::string& key)>;

    static constexpr int64_t kMaxCharacters = 5000;  // of a text to translate: what Google recommends
    static constexpr int64_t kMostAtOnce = 20000;    // counted by one request of a client
    // A month's, unless told: 80 % of what Google gives for nothing (500,000; 4,000,000 of WaveNet)
    static constexpr int64_t limitUnlessTold(GoogleUse use) { return use == GoogleUse::Speech ? 3200000 : 400000; }

    explicit GoogleService(fs::path dir, Ask ask = {}, AskSpeech askSpeech = {});

    bool configured() const;
    std::string key() const;
    std::string since() const;  // when it was given; empty: there is none, or it is from before 0.3.8
    // Another key in its place, with the limits there are; empty: none any more
    void setKey(const std::string& key);
    void setLimit(GoogleUse use, int64_t characters);
    int64_t limit(GoogleUse use) const;
    int64_t used(GoogleUse use) const;  // characters, this month (UTC)
    // Counts characters before Google is asked; SyncError 429: more than are left. Less than 0: given
    // back, nothing came of it.
    void count(GoogleUse use, int64_t characters);

    // Asks Google once for each: whether it takes the key
    struct Tried {
        bool works = false;
        bool unknownKey = false;
        std::string why;  // it does not
    };
    struct Check {
        Tried translate, speech;
        bool unknownKey() const { return translate.unknownKey && speech.unknownKey; }
    };
    Check check(const std::string& key);

    // SyncError: 400 a text or language that will not do, 429 the month's are used up, 501 no
    // key, 502 Google refuses or is out of reach
    Answer translate(const std::string& text, const std::string& target);

    // Which key it is, without telling it: a client sees that the one it has is another by now
    static std::string idOf(const std::string& key);
    static bool canBeKey(const std::string& key);

private:
    Json settings() const;
    void save(const Json& settings);
    fs::path dir_;
    Ask ask_;
    AskSpeech askSpeech_;
    mutable std::mutex mutex_;
};

} // namespace on::sync
