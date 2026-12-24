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
void setTranslationTarget(const QString& code);

struct Translated {
    formats::Translation answer;
    bool intoEnglish = false;  // it was in the language asked for already
    QString error;             // empty: it went well
};
using Translate = std::function<formats::Translation(const std::string& text, const std::string& target)>;
// Goes online: from a worker thread
Translated translateText(const std::string& text, const std::string& target, const Translate& translate);

} // namespace on::gui
