#include "gui/translation.h"

#include <QLocale>

#include "gui/app_context.h"
#include "gui/common.h"

namespace on::gui {

namespace {

bool isCjk(QChar c)
{
    auto u = c.unicode();
    return (u >= 0x2E80 && u <= 0x9FFF) || (u >= 0xAC00 && u <= 0xD7AF) || (u >= 0xF900 && u <= 0xFAFF) ||
           (u >= 0xFF00 && u <= 0xFFEF);
}

bool isLineBreak(QChar c)
{
    return c == '\n' || c == '\r' || c == QChar::LineSeparator || c == QChar::ParagraphSeparator;
}

} // namespace

QString chosenTranslationTarget()
{
    auto* ctx = AppContext::tryGet();
    return ctx ? qs(ctx->config().get("/translate/target", "").get<std::string>()) : QString();
}

QString translationTarget()
{
    if (auto code = chosenTranslationTarget(); !code.isEmpty())
        return code;
    auto locale = QLocale::system();
    return qs(formats::translationLanguageFor(ss(locale.uiLanguages().value(0, locale.name()))));
}

void setTranslationTarget(const QString& code)
{
    if (auto* ctx = AppContext::tryGet()) {
        ctx->config().set("/translate/target", ss(code));
        try {
            ctx->config().save();
        } catch (const std::exception&) {
        }
    }
}

QString cleanForTranslation(const QString& text, int most, bool* cut)
{
    QString out;
    out.reserve(text.size());
    for (int i = 0; i < text.size(); ++i) {
        if (!isLineBreak(text[i])) {
            out += text[i].isSpace() ? QChar(' ') : text[i];
            continue;
        }
        int j = i + 1;
        while (j < text.size() && text[j].isSpace())
            ++j;
        QChar next = j < text.size() ? text[j] : QChar();
        while (out.endsWith(' '))
            out.chop(1);
        QChar prev = out.isEmpty() ? QChar() : out.back();
        if (prev == '-' && out.size() >= 2 && out[out.size() - 2].isLetter()) {
            if (next.isLower())
                out.chop(1);  // a word broken at the line's end; ("Self-Attention": a hyphen of its own)
        } else if (!out.isEmpty() && !(isCjk(prev) && isCjk(next)))
            out += ' ';  // (Chinese, Japanese: the lines run on without one)
        i = j - 1;
    }
    out = out.simplified();
    bool longer = out.size() > most;
    if (longer) {
        int end = most;
        int space = out.lastIndexOf(' ', end);
        if (space > end - 200)
            end = space;  // (not in a word)
        if (end > 0 && out[end - 1].isHighSurrogate())
            --end;
        out.truncate(end);
    }
    if (cut)
        *cut = longer;
    return out;
}

Translated translateText(const std::string& text, const std::string& target, const Translate& translate,
                         const std::string& other)
{
    Translated t;
    try {
        t.answer = translate(text, target);
        if (formats::sameLanguage(t.answer.source, target) && !other.empty() && !formats::sameLanguage(target, other)) {
            auto source = t.answer.source;
            t.answer = translate(text, other);
            t.answer.source = source;
            t.answer.target = other;
            t.intoOther = true;
        }
    } catch (const std::exception& e) {
        t = {};  // (what the first of two said is no translation)
        t.error = QString::fromUtf8(e.what());
    }
    return t;
}

} // namespace on::gui
