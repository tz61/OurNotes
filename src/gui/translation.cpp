#include "gui/translation.h"

#include <QDateTime>
#include <QLocale>
#include <QObject>

#include <chrono>
#include <map>
#include <mutex>

#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/speaker_google.h"
#include "sync/google_access.h"
#include "sync/http_transport.h"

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

QString TranslationAllowance::inWords() const
{
    QLocale english(QLocale::English);
    return QObject::tr("%1 of %2 characters").arg(english.toString(used), english.toString(limit));
}

QString TranslationAllowance::startsAnew()
{
    auto today = QDateTime::currentDateTimeUtc().date();  // (the server counts by it)
    return QLocale(QLocale::English).toString(QDate(today.year(), today.month(), 1).addMonths(1), "d MMMM");
}

static std::optional<TranslationAllowance> allowance(const Json& status, const char* use)
{
    if (!status.is_object() || !status.contains(use) || !status[use].is_object())
        return std::nullopt;
    auto& t = status[use];
    return TranslationAllowance{(qint64)jint(t, "used"), (qint64)jint(t, "limit")};
}

std::optional<TranslationAllowance> translationAllowance(const Json& status) { return allowance(status, "translation"); }
std::optional<TranslationAllowance> speechAllowance(const Json& status) { return allowance(status, "speech"); }

namespace {

using Clock = std::chrono::steady_clock;

// Servers that are not asked (for something) again for a while
class Pause {
public:
    bool over(const std::string& url)
    {
        std::lock_guard lock(mutex_);
        auto it = until_.find(url);
        return it == until_.end() || Clock::now() >= it->second;
    }
    void begin(const std::string& url, std::chrono::seconds time)
    {
        std::lock_guard lock(mutex_);
        until_[url] = Clock::now() + time;
    }
    void end()
    {
        std::lock_guard lock(mutex_);
        until_.clear();
    }

private:
    std::mutex mutex_;
    std::map<std::string, Clock::time_point> until_;
};

Pause& noKeyThere()  // or out of reach
{
    static Pause p;
    return p;
}
Pause& notFromHere()  // the server has no key, Google does not take it from here, or is not reached
{
    static Pause p;
    return p;
}

// Google asked by this device, with the server's key. nullopt: the server is to do it.
std::optional<formats::Translation> askGoogleHere(const SyncTarget& server, const std::string& text, const std::string& target)
{
    if (!notFromHere().over(server.url))
        return std::nullopt;
    sync::GoogleAccess google(server);
    const auto n = sync::googleCharacters(text);
    for (int tries = 0; tries < 2; ++tries) {
        auto key = google.reserve(sync::GoogleUse::Translate, n);
        if (!key)
            break;
        try {
            auto answer = sync::askGoogle(sync::googleAddresses().translate, *key, text, target);
            formats::Translation t;
            t.text = answer.text;
            t.source = answer.source;
            t.target = target;
            return t;
        } catch (const sync::GoogleError& e) {
            google.giveBack(sync::GoogleUse::Translate, n);
            if (!e.aboutKey)
                return std::nullopt;
            if (!google.refused(*key))
                break;
        } catch (const sync::SyncError&) {
            google.giveBack(sync::GoogleUse::Translate, n);
            break;
        }
    }
    notFromHere().begin(server.url, std::chrono::minutes(10));
    return std::nullopt;
}

} // namespace

void googleKeyChanged()
{
    noKeyThere().end();
    notFromHere().end();
    GoogleSpeaker::look();
}

Translate usualTranslate(Translate otherwise)
{
    if (!otherwise)
        otherwise = [](const std::string& text, const std::string& target) { return formats::translate(text, target); };
    auto* ctx = AppContext::tryGet();
    auto server = ctx ? ctx->config().activeTarget() : std::nullopt;
    if (!server || server->kind != "remote")
        return otherwise;
    return [server = *server, otherwise](const std::string& text, const std::string& target) {
        auto& pause = noKeyThere();
        std::string said;
        if (pause.over(server.url)) {
            try {
                if (auto t = askGoogleHere(server, text, target))
                    return *t;
                if (auto answer = sync::HttpTransport(server.url, server.token, server.verifyTls).translate(text, target)) {
                    formats::Translation t;
                    t.text = answer->text;
                    t.source = answer->source;
                    t.target = target;
                    return t;
                }
                pause.begin(server.url, std::chrono::minutes(2));
            } catch (const sync::SyncError& e) {
                if (e.status == 0)
                    pause.begin(server.url, std::chrono::seconds(30));
                else
                    said = e.what();  // (that the server is away is known, or shown elsewhere)
            }
        }
        try {
            return otherwise(text, target);
        } catch (const std::exception&) {
            if (said.empty())
                throw;
        }
        throw Error(said);
    };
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
