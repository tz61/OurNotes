// OurNotes for phones and tablets: the library, its PDFs with their annotations, and the
// notes to read, synced with an ournotesd server.

#include <QApplication>
#include <QMessageBox>
#include <QQuickStyle>
#include <QStandardPaths>

#include <cstdlib>

#include "gui/common.h"
#include "mobile/app.h"
#include "mobile/keyboard.h"
#include "mobile/link_inbox.h"
#include "mobile/session.h"
#include "mobile/setup.h"
#include "ournotes/version.h"

extern const char* const kOurNotesBuildTime;  // (generated: cmake/BuildTime.cmake)

using namespace on;

int main(int argc, char** argv)
{
    mobile::Keyboard::get().watch();  // (before Qt's own watch of it)
#ifdef Q_OS_IOS
    mobile::askForScreenRate();
    mobile::watchScreenBuffers();
    mobile::hideHomeLine();
    mobile::guardEditMenu();
#endif
    QApplication app(argc, argv);  // (not QGuiApplication: code shared with the desktop's asks it for its palette)
    QCoreApplication::setApplicationName("OurNotes");
    QCoreApplication::setOrganizationDomain("ournotes.org");
    QCoreApplication::setApplicationVersion(OURNOTES_VERSION);
    QQuickStyle::setStyle("Material");
    mobile::chooseFonts();
    mobile::LinkInbox::get().watch();
    mobile::App::setBuildTime(QString::fromLatin1(kOurNotesBuildTime));

    int result = 1;
    try {
        // the app's own directory (its path can change with an update: never kept in the settings)
        auto dir = qEnvironmentVariableIsSet("OURNOTES_MOBILE_DIR")
                       ? gui::fspath(qEnvironmentVariable("OURNOTES_MOBILE_DIR"))
                       : gui::fspath(QStandardPaths::writableLocation(QStandardPaths::AppDataLocation));
        fs::create_directories(dir);
        mobile::unpackResources(dir / "files");
        std::error_code ec;
        bool first = !fs::exists(dir / "config.json", ec);
        Config config(dir / "config.json");
        if (first) {
            config.set("/sync/files", "on_demand");  // a phone's room: PDFs come when they are opened
            config.save();
        }
        mobile::Session session(dir, config);
        session.open();
        result = app.exec();
    } catch (const std::exception& e) {
        QMessageBox::critical(nullptr, "OurNotes", QObject::tr("Could not open the library:\n\n%1").arg(gui::qs(e.what())));
    }
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
    // (all is saved. On Android Qt unloads libraries, OpenSSL's too, before it calls exit(), which
    // then calls what they had registered: a crash. And on both a thread may still try to reach a
    // server, see SyncController's end.)
    std::_Exit(result);
#endif
    return result;
}
