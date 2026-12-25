#pragma once

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>

class QQmlEngine;
class QJSEngine;

namespace on::mobile {

// The camera, for the code that another device shows (core/login_link.h). It is opened over the
// app, by the system's means: on iOS a view of our own with the system's reader of codes
// (ios/code_scanner.mm), on Android an activity of our own (ScanActivity.java) with ours
// (core/qr_code.h). The system asks the user for the camera then, the first time. A link that is
// read comes as any other that is opened with the app: through LinkInbox.
class CodeScanner : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool there READ there CONSTANT)

public:
    static CodeScanner& get();
    static CodeScanner* create(QQmlEngine*, QJSEngine*);
    bool there() const;
    Q_INVOKABLE void scan();

    static std::function<void()>& instead();  // of the camera, for tests

signals:
    void failed(const QString& why);

private:
    CodeScanner() = default;
};

#ifdef Q_OS_IOS
bool hasCamera();
// `done` with the link that was read, or why there is none; with neither when the user closed it
void scanWithCamera(std::function<void(const QString& link, const QString& error)> done);
#endif

} // namespace on::mobile
