#pragma once

#include <functional>

#include <QObject>
#include <QString>

#include "formats/updates.h"

class QWidget;

namespace on::gui {

// Looks for a later release of OurNotes on GitHub, and says so in a window over `parent`:
// when the program starts, unless reminders are turned off (there, or in Preferences), and
// when asked in the Help menu. Nothing is downloaded or installed.
class UpdateCheck : public QObject {
    Q_OBJECT
public:
    explicit UpdateCheck(QWidget* parent);

    void atStart();  // silent if there is none, or GitHub cannot be reached
    void asked();    // always answers

    static bool reminds();
    static void setReminds(bool on);

    std::function<formats::Release()> source = formats::latestRelease;  // (called in a thread; tests set it)

signals:
    void finished();

private:
    void check(bool asked);
    void show(const formats::Release& release, const QString& error, bool asked);

    QWidget* window_;
    bool running_ = false;
    bool asked_ = false;
};

} // namespace on::gui
