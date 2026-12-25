#pragma once

#include <QImage>
#include <QString>

#include <functional>
#include <optional>

#include "core/config.h"
#include "core/json.h"
#include "core/login_link.h"

class QObject;

// Signing other devices in with a code, and the server's key for Google: what the desktop's
// windows and the phone's pages for them have in common.
namespace on::gui {

// What the user is told before a link is followed: where it signs in to and as whom, and what is
// not as it should be ("" when all is). Nothing has been asked of the server by then.
QString signInQuestion(const LoginLink& link);
QString signInWarning(const LoginLink& link);

// Goes online, from a worker thread: the account signed in to with the link, and its token. Throws
// when the server takes the code for another user than the link says.
SyncTarget signInWith(const LoginLink& link, const std::string& device);

// A code for another device, asked of the server of `target`, as the link it goes in; its seconds
struct SignInCode {
    QString link;
    int seconds = 0;
    QString error;    // instead of the others
    QString warning;  // no other device reaches the server by this address
};
SignInCode makeSignInCode(const SyncTarget& target);  // goes online

// Black on white with its light border, whatever the theme: `modulePixels` a side of a module
QImage qrImage(const QString& text, int modulePixels);

// The key the server has for Google, from its /status. nullopt: it can have none (before 0.3.8).
struct GoogleKeyState {
    bool there = false;
    QString inWords;  // "There is a key, since 25 December 2026."
};
std::optional<GoogleKeyState> googleKeyState(const Json& status);
// What became of a new one (HttpTransport::setGoogleKey): for translations and for speech, a line each
QString googleKeyAnswer(const Json& answer);

// `work` on a thread of its own, then `done` with what it gave on the main thread, if `self` is still
// there. (Both are to keep what they need by value.)
template <typename T>
void inBackground(QObject* self, std::function<T()> work, std::function<void(T)> done);

} // namespace on::gui

#include <QCoreApplication>
#include <QPointer>

#include <memory>
#include <thread>

template <typename T>
void on::gui::inBackground(QObject* self, std::function<T()> work, std::function<void(T)> done)
{
    std::thread([self = QPointer<QObject>(self), work = std::move(work), done = std::move(done)] {
        auto result = std::make_shared<T>(work());
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, done, result] {
            if (self)
                done(std::move(*result));
        }, Qt::QueuedConnection);
    }).detach();
}
