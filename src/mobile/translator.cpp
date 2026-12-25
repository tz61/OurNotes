#include "mobile/translator.h"

#include <QCoreApplication>
#include <QLocale>
#include <QPointer>
#include <QThreadPool>

#include <thread>

#include "core/sync/protocol.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/sync_controller.h"

namespace on::mobile {

using gui::qs;
using gui::ss;

gui::Translate& Translator::service()
{
    static gui::Translate s;
    return s;
}

QStringList& Translator::deviceLanguages()
{
    static QStringList list = QLocale::system().uiLanguages();
    return list;
}

QString Translator::target() const
{
    auto chosen = gui::chosenTranslationTarget();
    return chosen.isEmpty() ? QString("en") : chosen;
}

QString Translator::other() const
{
    auto into = ss(target());
    if (!formats::sameLanguage(into, "en"))
        return "en";
    for (auto& l : deviceLanguages())
        if (auto code = formats::translationLanguageFor(ss(l)); !formats::sameLanguage(code, into))
            return qs(code);
    return {};
}

void Translator::translate(const QString& text)
{
    text_ = gui::cleanForTranslation(text, gui::kMaxTranslated, &cut_);
    ask();
}

void Translator::setTarget(const QString& code)
{
    if (code == target())
        return;
    gui::setTranslationTarget(code);
    ask();
}

void Translator::clear()
{
    text_.clear();
    ask();
}

// The server; then the system on iOS, elsewhere Google's own page's way
static gui::Translate usual()
{
#ifdef Q_OS_IOS
    return gui::usualTranslate(systemTranslate);
#else
    return gui::usualTranslate();
#endif
}

void Translator::ask()
{
    auto turn = ++turn_;
    result_ = {};
    busy_ = !text_.isEmpty();
    emit changed();
    if (!busy_)
        return;
    QThreadPool::globalInstance()->start([self = QPointer<Translator>(this), turn, text = ss(text_), target = ss(target()),
                                          other = ss(other()), service = service() ? service() : usual()] {
        auto result = gui::translateText(text, target, service, other);
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, turn, result] {
            if (!self || self->turn_ != turn)
                return;  // (something else was asked since)
            self->busy_ = false;
            self->result_ = result;
            emit self->changed();
        }, Qt::QueuedConnection);
    });
}

QString Translator::answer() const { return qs(result_.answer.text); }

QString Translator::phonetic() const
{
    return text_.size() <= 60 && text_.count(' ') <= 2 ? qs(result_.answer.phonetic) : QString();
}

QString Translator::from() const
{
    return result_.answer.source.empty() ? QString() : qs(formats::languageName(result_.answer.source));
}

QString Translator::remark() const
{
    QStringList out;
    if (result_.intoOther)
        out << tr("It is in %1 already: into %2.").arg(from(), intoName());
    else if (!result_.answer.text.empty() && formats::sameLanguage(result_.answer.source, ss(target())))
        out << tr("It is in %1 already: choose another language above.").arg(from());
    if (cut_)
        out << tr("Only the first %1 characters are translated.").arg(gui::kMaxTranslated);
    return out.join(' ');
}

QVariantList Translator::meanings() const
{
    QVariantList out;
    for (auto& m : result_.answer.dictionary) {
        QStringList terms;
        for (auto& t : m.terms)
            terms << qs(t);
        out << QVariantMap{{"kind", qs(m.partOfSpeech)}, {"terms", terms.join(", ")}};
    }
    return out;
}

QString Translator::targetName() const { return qs(formats::languageName(ss(target()))); }

QString Translator::otherName() const { return other().isEmpty() ? QString() : qs(formats::languageName(ss(other()))); }

QString Translator::intoName() const
{
    return result_.intoOther ? qs(formats::languageName(result_.answer.target)) : targetName();
}

QVariantList Translator::languages() const
{
    static const QVariantList list = [] {  // (once: QML asks for it again for each of its entries)
        QVariantList out;
        for (auto& l : formats::translationLanguages())
            out << QVariantMap{{"code", QString::fromUtf8(l.code)}, {"name", QString::fromUtf8(l.name)}};
        return out;
    }();
    return list;
}

static QVariantMap told(const std::optional<gui::TranslationAllowance>& a)
{
    if (!a)
        return {};
    return {{"said", a->inWords()}, {"part", a->part()}, {"again", a->startsAnew()}};
}

QVariantMap Translator::allowanceOf(const Json& status) { return told(gui::translationAllowance(status)); }
QVariantMap Translator::spokenOf(const Json& status) { return told(gui::speechAllowance(status)); }

void Translator::askAllowance()
{
    auto* ctx = gui::AppContext::tryGet();
    auto server = ctx ? ctx->config().activeTarget() : std::nullopt;
    if (!server || server->kind != "remote")
        return;
    std::thread([self = QPointer<Translator>(this), server = *server] {
        QVariantMap out, spoken;
        try {
            if (auto s = gui::makeTransport(server)->status()) {
                out = allowanceOf(*s);
                spoken = spokenOf(*s);
            }
        } catch (const std::exception&) {  // (out of reach: nothing is said of it)
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, out, spoken] {
            if (!self || (self->allowance_ == out && self->spoken_ == spoken))
                return;
            self->allowance_ = out;
            self->spoken_ = spoken;
            emit self->allowanceChanged();
        }, Qt::QueuedConnection);
    }).detach();
}

QString Translator::by() const
{
#ifdef Q_OS_IOS
    return tr("Google Translate through your server, or by this device");
#else
    return "Google Translate";
#endif
}

QString Translator::page() const { return qs(formats::googleTranslatePage(ss(text_), ss(target()))); }

} // namespace on::mobile
