#pragma once

#include <QString>

#include "formats/translate.h"

#include <functional>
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
// Goes online: from a worker thread. What is in `target` already is translated into `other`
// (empty: there is none).
Translated translateText(const std::string& text, const std::string& target, const Translate& translate,
                         const std::string& other = "en");

} // namespace on::gui
