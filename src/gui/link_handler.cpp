#include "gui/link_handler.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QGuiApplication>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>
#include <QTimer>
#include <QWidget>

#include "core/hash.h"
#include "core/links.h"
#include "gui/common.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
#ifdef ON_HAVE_XCB
#include <cstdlib>
#include <xcb/xcb.h>
#endif

namespace on::gui {

namespace {

constexpr int kMost = 64 * 1024;  // bytes of what is handed over
constexpr int kPatience = 3000;   // ms: the other one may be busy

// One for each library and user
QString serverName(const fs::path& dataDir)
{
    std::error_code ec;
    auto path = fs::weakly_canonical(dataDir, ec);
    const auto name = "ournotes-" + QString::fromStdString(sha256Hex(pathString(ec ? dataDir : path) + "\n" + ss(QDir::homePath())).substr(0, 20));
#ifdef Q_OS_UNIX
    // A file: in the user's own folder for such, the same whoever starts the program (TMPDIR may differ).
    // Its whole path has some 100 bytes at most, and Qt makes it in a folder beside it first.
    auto folder = qEnvironmentVariable("XDG_RUNTIME_DIR");
    if (folder.isEmpty() || !QFileInfo(folder).isWritable())
        folder = QDir::tempPath();
    if (folder.toUtf8().size() + name.size() > 80)
        folder = "/tmp";
    return folder + "/" + name;
#else
    return name;
#endif
}

} // namespace

bool LinkHandler::isLink(const QString& argument) { return parseItemLink(ss(argument)).has_value(); }

LinkHandler::LinkHandler(const fs::path& dataDir, QObject* parent) : QObject(parent)
{
    qApp->installEventFilter(this);
    const auto name = serverName(dataDir);
    {
        // Another one has it: this is a second window of the same library, and leaves it the links. (To
        // be asked first: listening under a name that is taken takes it away.)
        QLocalSocket other;
        other.connectToServer(name);
        if (other.waitForConnected(300))
            return;
    }
    QLocalServer::removeServer(name);  // (left when the program was ended)
    server_ = new QLocalServer(this);
    server_->setSocketOptions(QLocalServer::UserAccessOption);
    connect(server_, &QLocalServer::newConnection, this, &LinkHandler::receive);
    server_->listen(name);
}

void LinkHandler::receive()
{
    while (auto* s = server_->nextPendingConnection()) {
        connect(s, &QLocalSocket::disconnected, s, &QObject::deleteLater);
        QTimer::singleShot(kPatience, s, [s] { s->abort(); });
        auto read = [this, s] {
            if (s->bytesAvailable() > kMost)
                return s->abort();
            while (s->canReadLine()) {
                const auto line = QString::fromUtf8(s->readLine()).trimmed();
                if (line.startsWith("token ")) {  // (Wayland's leave to come to the front)
                    qputenv("XDG_ACTIVATION_TOKEN", line.mid(6).toUtf8());
                } else if (line == "end") {
                    s->write("ok\n");
                    s->flush();
                    s->disconnectFromServer();
                    return;
                } else if (isLink(line)) {
                    // (after the answer is out: what opens may ask the user something)
                    QTimer::singleShot(0, this, [this, line] { emit opened(QUrl(line)); });
                }
            }
        };
        connect(s, &QLocalSocket::readyRead, s, read);
        read();
    }
}

bool LinkHandler::handOver(const QStringList& links, const fs::path& dataDir)
{
    QLocalSocket s;
    s.connectToServer(serverName(dataDir));
    if (!s.waitForConnected(500))
        return false;
#ifdef Q_OS_WIN
    AllowSetForegroundWindow(ASFW_ANY);  // (this program was started by the user's click, that one was not)
#endif
    QByteArray message;
    if (auto token = qgetenv("XDG_ACTIVATION_TOKEN"); !token.isEmpty() && !token.contains('\n'))
        message += "token " + token + "\n";
    for (auto& link : links)
        message += link.toUtf8() + "\n";
    message += "end\n";
    s.write(message);
    if (!s.waitForBytesWritten(kPatience))
        return false;
    while (!s.canReadLine())
        if (!s.waitForReadyRead(kPatience))
            return false;
    return s.readLine().trimmed() == "ok";
}

bool LinkHandler::eventFilter(QObject* watched, QEvent* e)
{
    if (e->type() == QEvent::FileOpen) {  // macOS
        const auto url = static_cast<QFileOpenEvent*>(e)->url();
        if (isLink(url.toString(QUrl::FullyEncoded))) {
            QTimer::singleShot(0, this, [this, url] { emit opened(url); });
            return true;
        }
    }
    return QObject::eventFilter(watched, e);
}

void LinkHandler::registerWithSystem()
{
#if defined(Q_OS_WIN)
    const auto program = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
    const auto command = "\"" + program + "\" \"%1\"";
    QSettings scheme("HKEY_CURRENT_USER\\Software\\Classes\\ournotes", QSettings::NativeFormat);
    if (scheme.value("shell/open/command/.").toString() == command)
        return;
    scheme.setValue(".", "URL:OurNotes");
    scheme.setValue("URL Protocol", "");
    scheme.setValue("DefaultIcon/.", "\"" + program + "\",0");
    scheme.setValue("shell/open/command/.", command);
#elif defined(Q_OS_LINUX) && !defined(Q_OS_ANDROID)
    auto program = qEnvironmentVariable("APPIMAGE");
    const auto own = QCoreApplication::applicationDirPath() + "/../share/applications/ournotes-links.desktop";
    if (program.isEmpty() && QFileInfo::exists(own))
        program = QCoreApplication::applicationFilePath();
    if (program.isEmpty() || program.contains(QRegularExpression("[\"\\\\`$%\\n]")))
        return;  // (one that is being worked on)
    // An entry that starts a program which is there: that of an installer, or of another copy
    static const QRegularExpression starts("^Exec=\"?([^\"\\n]+?)\"? %u$", QRegularExpression::MultilineOption);
    for (auto& file : QStandardPaths::locateAll(QStandardPaths::ApplicationsLocation, "ournotes-links.desktop")) {
        QFile f(file);
        if (!f.open(QIODevice::ReadOnly))
            continue;
        const auto there = starts.match(QString::fromUtf8(f.readAll())).captured(1);
        if (!there.isEmpty() && (QFileInfo(there).isExecutable() || !QStandardPaths::findExecutable(there).isEmpty()))
            return;
    }
    const auto folder = QStandardPaths::writableLocation(QStandardPaths::ApplicationsLocation);
    QDir().mkpath(folder);
    QFile f(folder + "/ournotes-links.desktop");
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(("[Desktop Entry]\nType=Application\nName=OurNotes\nComment=Opens links into an OurNotes library (ournotes://item/...)\nExec=\"" + program +
             "\" %u\nIcon=ournotes\nTerminal=false\nNoDisplay=true\nStartupNotify=true\nMimeType=x-scheme-handler/ournotes;\n")
                .toUtf8());
    f.close();
    QProcess::startDetached("update-desktop-database", {"-q", folder});
#endif
}

void bringToFront(QWidget* window)
{
    if (window->isMinimized())
        window->setWindowState(window->windowState() & ~Qt::WindowMinimized);
    window->show();
    window->raise();
    window->activateWindow();
#ifdef ON_HAVE_XCB
    // Window managers let no program come to the front by itself while the user is in another one, but
    // for those that manage windows ("source indication" 2). The user did ask for it, by the click.
    auto* x11 = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (auto* c = x11 ? x11->connection() : nullptr) {
        auto cookie = xcb_intern_atom(c, 0, 18, "_NET_ACTIVE_WINDOW");
        if (auto* atom = xcb_intern_atom_reply(c, cookie, nullptr)) {
            xcb_client_message_event_t e = {};
            e.response_type = XCB_CLIENT_MESSAGE;
            e.format = 32;
            e.window = (xcb_window_t)window->winId();
            e.type = atom->atom;
            e.data.data32[0] = 2;
            e.data.data32[1] = XCB_CURRENT_TIME;
            std::free(atom);
            const auto root = xcb_setup_roots_iterator(xcb_get_setup(c)).data->root;
            xcb_send_event(c, 0, root, XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY, reinterpret_cast<const char*>(&e));
            xcb_flush(c);
        }
    }
#endif
}

} // namespace on::gui
