#pragma once

#include <functional>
#include <mutex>
#include <string>

#include "core/json.h"
#include "core/util.h"

namespace on::sync {

// Translations by the server for those signed in to it: Google's Cloud Translation API, with
// the key the server's owner has given it (`ournotesd translate-key`). So the key is in one
// place, and no app has it.
//
// The key and the limit are in <dir>/translate.json, what was sent this month in
// <dir>/translate-usage.json; both are read at each request, so that a new key needs no restart.
class TranslationService {
public:
    struct Answer {
        std::string text;
        std::string source;  // the language it was in, as Google names it
    };
    // Google's answer, or a SyncError that says what is wrong (never with the key in it)
    using Ask = std::function<Answer(const std::string& key, const std::string& text, const std::string& target)>;

    static constexpr int64_t kMaxCharacters = 5000;  // of a request: what Google recommends
    // A month's, unless told: what Google gives for nothing (500000), and some room
    static constexpr int64_t kMonthlyLimit = 400000;

    explicit TranslationService(fs::path dir, Ask ask = {});

    bool configured() const;
    void setKey(const std::string& key, int64_t monthlyLimit);  // empty: none any more
    int64_t limit() const;
    int64_t used() const;  // characters, this month (UTC)
    // SyncError: 400 a text or language that will not do, 429 the month's are used up, 501 no
    // key, 502 Google refuses or is out of reach
    Answer translate(const std::string& text, const std::string& target);

    // POST <base>/language/translate/v2
    static Answer askGoogle(const std::string& base, const std::string& key, const std::string& text, const std::string& target);

private:
    Json settings() const;
    void count(int64_t characters);
    fs::path dir_;
    Ask ask_;
    mutable std::mutex mutex_;
};

} // namespace on::sync
