#include "gui/voice_trial.h"

#include "gui/read_aloud.h"
#include "gui/speaker_google.h"

namespace on::gui {

VoiceTrial::VoiceTrial(QObject* parent) : QObject(parent) {}
VoiceTrial::~VoiceTrial()
{
    blockSignals(true);  // (what listens is going away too, and may have lost its parts: the settings' window)
    stop();
}

void VoiceTrial::play(const QString& language)
{
    stop();
    ReadAloud::pauseAll();  // (a PDF that is being read)
    if (!speaker_) {
        speaker_ = std::make_unique<GoogleSpeaker>();
        connect(speaker_.get(), &Speaker::finished, this, [this](int id) {
            if (id == id_)
                end();
        });
        connect(speaker_.get(), &Speaker::interrupted, this, &VoiceTrial::stop);
        connect(speaker_.get(), &Speaker::failed, this, [this](const QString& message) {
            end();
            emit failed(message);
        });
    }
    on_ = true;
    speaker_->setUse(Speaker::Use::Reading);
    speaker_->say(++id_, GoogleSpeaker::sampleOf(language), language, ReadAloud::defaultSpeed());
    emit changed();
}

void VoiceTrial::stop()
{
    if (!on_)
        return;
    speaker_->stop();
    end();
}

void VoiceTrial::end()
{
    on_ = false;
    speaker_->setUse(Speaker::Use::None);
    emit changed();
}

} // namespace on::gui
