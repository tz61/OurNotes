#pragma once

#include <QString>

#include "core/json.h"
#include "formats/translate.h"

#include <functional>
#include <optional>
#include <string>

// What the desktop's translation popup and the phone's translation card have in common.
namespace on::gui {

constexpr int kMaxTranslated = 5000;  // characters: what one request takes

// Text out of a PDF as it is sent: its lines joined, words broken at a line's end whole
// again; no more than `most` characters (*cut: there were more).
QString cleanForTranslation(const QString& text, int most = kMaxTranslated, bool* cut = nullptr);

// The language to translate into (Google's code): the one chosen, else the system's
QString translationTarget();
QString chosenTranslationTarget();  // empty: none has been
void setTranslationTarget(const QString& code);

struct Translated {
    formats::Translation answer;
    bool intoOther = false;  // it was in the language asked for already: into the other one
    QString error;             // empty: it went well
};
using Translate = std::function<formats::Translation(const std::string& text, const std::string& target)>;
// What translates, as things are now (to be called on the main thread, the result on another):
// Google, asked by this device with the key of the ournotesd server in use, so that every device
// gives the same; where Google does not take that key from here or is out of reach from here, the
// server asks it; where the server has no key or is out of reach, `otherwise`: Google Translate as
// its own page asks it, unless told.
Translate usualTranslate(Translate otherwise = {});
// The server has another key, or none: what was found out about the one before no longer holds.
void googleKeyChanged();
// What was translated, or read aloud, this month with the server's key by all its devices, of what may be
struct TranslationAllowance {
    qint64 used = 0, limit = 0;  // characters
    double part() const { return limit > 0 ? double(used) / double(limit) : used > 0 ? 1 : 0; }
    QString inWords() const;     // "1,234 of 480,000 characters"
    static QString startsAnew();  // the day it does: "1 January"
};
std::optional<TranslationAllowance> translationAllowance(const Json& status);  // of its /status; none: it has no key
std::optional<TranslationAllowance> speechAllowance(const Json& status);

// Goes online: from a worker thread. What is in `target` already is translated into `other`
// (empty: there is none).
Translated translateText(const std::string& text, const std::string& target, const Translate& translate,
                         const std::string& other = "en");

} // namespace on::gui
