#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "gui/voice_trial.h"

namespace on::mobile {

// The voices PDFs are read aloud with, to choose from: this device's, or Google's by language.
class Voices : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool offered READ offered NOTIFY changed)  // Google's: the server has a key
    Q_PROPERTY(bool google READ google NOTIFY changed)    // they read
    Q_PROPERTY(QString said READ said NOTIFY changed)     // what reads, in words
    // [{language, code, name}]: a language's own row has no code. Which of them is chosen: isChosen()
    Q_PROPERTY(QVariantList all READ all CONSTANT)
    Q_PROPERTY(int turn READ turn NOTIFY changed)          // (another at every change, for isChosen())
public:
    explicit Voices(QObject* parent = nullptr);

    bool offered() const;
    bool google() const;
    QString said() const;
    QVariantList all() const;
    int turn() const { return turn_; }

    Q_INVOKABLE bool isChosen(const QString& language, const QString& code, int turn) const;
    Q_INVOKABLE void choose(const QString& language, const QString& code);  // and it is heard
    Q_INVOKABLE void chooseDevice();
    Q_INVOKABLE void hush() { trial_.stop(); }
    Q_INVOKABLE void look() { tell(); }  // whether there is a key by now

signals:
    void changed();
    void failed(const QString& message);

private:
    void tell();

    gui::VoiceTrial trial_;
    int turn_ = 0;
};

} // namespace on::mobile
