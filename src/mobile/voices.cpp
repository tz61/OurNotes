#include "mobile/voices.h"

#include "gui/app_context.h"
#include "gui/speaker_google.h"

namespace on::mobile {

using gui::GoogleSpeaker;

Voices::Voices(QObject* parent) : QObject(parent)
{
    connect(&trial_, &gui::VoiceTrial::changed, this, &Voices::tell);
    connect(&trial_, &gui::VoiceTrial::failed, this, &Voices::failed);
    connect(&gui::AppContext::get(), &gui::AppContext::googleVoicesChanged, this, &Voices::tell);
    GoogleSpeaker::look();
}

void Voices::tell()
{
    ++turn_;
    emit changed();
}

bool Voices::offered() const { return GoogleSpeaker::isAvailable(); }
bool Voices::google() const { return offered() && GoogleSpeaker::isWanted(); }

QString Voices::said() const
{
    if (!google())
        return tr("This device's");
    const auto now = GoogleSpeaker::voiceFor("en");
    for (auto& v : GoogleSpeaker::voices("en"))
        if (v.code == now)
            return tr("Google, %1").arg(v.name.section(',', 0, 0));
    return tr("Google");
}

// (once: QML asks for the whole list again for each of its entries)
QVariantList Voices::all() const
{
    static const QVariantList list = [] {
        QVariantList out;
        for (auto& language : GoogleSpeaker::languages()) {
            out << QVariantMap{{"language", language.code}, {"code", QString()}, {"name", language.name}};
            for (auto& voice : GoogleSpeaker::voices(language.code))
                out << QVariantMap{{"language", language.code}, {"code", voice.code}, {"name", voice.name}};
        }
        return out;
    }();
    return list;
}

bool Voices::isChosen(const QString& language, const QString& code, int) const { return google() && GoogleSpeaker::voiceFor(language) == code; }

void Voices::choose(const QString& language, const QString& code)
{
    GoogleSpeaker::setWanted(true);
    GoogleSpeaker::setVoiceFor(language, code);
    trial_.play(language);
}

void Voices::chooseDevice()
{
    trial_.stop();
    GoogleSpeaker::setWanted(false);
    tell();
}

} // namespace on::mobile
