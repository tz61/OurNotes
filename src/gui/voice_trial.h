#pragma once

#include <QObject>

#include <memory>

namespace on::gui {

class GoogleSpeaker;

// Lets one of Google's voices say a few words, to choose it by.
class VoiceTrial : public QObject {
    Q_OBJECT
public:
    explicit VoiceTrial(QObject* parent = nullptr);
    ~VoiceTrial() override;

    void play(const QString& language);  // in the voice that is chosen for it
    void stop();
    bool isOn() const { return on_; }

signals:
    void changed();
    void failed(const QString& message);

private:
    void end();

    std::unique_ptr<GoogleSpeaker> speaker_;
    int id_ = 0;
    bool on_ = false;
};

} // namespace on::gui
