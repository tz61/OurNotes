#pragma once

#include <QObject>
#include <QStringList>
#include <QUrl>

#include "core/util.h"

class QLocalServer;
class QWidget;

namespace on::gui {

// Links into the library (ournotes://item/..., core/links.h) that are clicked in another program: a
// browser, a chat, a note elsewhere. The system starts OurNotes with one. When it runs already, with the
// same library, that one is given the link and opens it, and the new one ends.
class LinkHandler : public QObject {
    Q_OBJECT

public:
    // Listens for those that others hand over from now on (and for the system's, on macOS)
    explicit LinkHandler(const fs::path& dataDir, QObject* parent = nullptr);

    static bool isLink(const QString& argument);
    // To the OurNotes that has this library open: true when it took them
    static bool handOver(const QStringList& links, const fs::path& dataDir);
    // So that the system starts this program with such links, where no installer has said so: on Windows,
    // and on Linux for an AppImage or an unpacked folder
    static void registerWithSystem();

signals:
    void opened(const QUrl& link);

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void receive();
    QLocalServer* server_ = nullptr;
};

// A window shown, over the others and with the keyboard, though the user was in another program just now
void bringToFront(QWidget* window);

} // namespace on::gui
