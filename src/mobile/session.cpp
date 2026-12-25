#include "mobile/session.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QQuickWindow>
#include <QTimer>

#include "gui/memory.h"
#include "mobile/accounts.h"
#include "mobile/app.h"
#include "mobile/setup.h"

namespace on::mobile {

Session::Shown::Shown(const fs::path& dir, Config& config) : library(dir), context(config, library) {}

Session::Session(fs::path dir, Config& config) : dir_(std::move(dir)), config_(config)
{
    accounts::adopt(config_);
    App::setReopen([this] { QMetaObject::invokeMethod(this, &Session::open, Qt::QueuedConnection); });
}

Session::~Session()
{
    App::setReopen({});
}

void Session::open()
{
    // (without a window for a moment: not the end)
    const bool quits = QGuiApplication::quitOnLastWindowClosed();
    QGuiApplication::setQuitOnLastWindowClosed(false);
    shown_.reset();
    auto active = [this] {
        auto t = config_.activeTarget();
        return t ? t->id : std::string();
    };
    try {
        shown_ = std::make_unique<Shown>(dir_ / accounts::libraryDir(config_), config_);
        shown_->library.defaultLibrary();
    } catch (const std::exception&) {
        shown_.reset();
        if (lastDir_.empty())
            throw;
        // back to the one before, and its account: never one's library with the other
        config_.set("/mobile/libraryDir", lastDir_);
        config_.setActiveTarget(lastAccount_);
        config_.save();
        shown_ = std::make_unique<Shown>(dir_ / lastDir_, config_);
    }
    lastDir_ = accounts::libraryDir(config_);
    lastAccount_ = active();
    auto& engine = shown_->engine;
    addImages(&engine, dir_ / "covers");
    QObject::connect(&engine, &QQmlApplicationEngine::objectCreationFailed, qApp, [] { QCoreApplication::exit(1); },
                     Qt::QueuedConnection);
    engine.loadFromModule("OurNotesMobile", "Main");
    // Behind another app its window's textures and buffers are let go (hundreds of megabytes, on a
    // screen of a phone): the system ends the sooner what holds more. They are made anew, from what
    // is in memory, before the window is seen again.
    if (auto* window = engine.rootObjects().isEmpty() ? nullptr : qobject_cast<QQuickWindow*>(engine.rootObjects().first())) {
        window->setPersistentSceneGraph(false);
        window->setPersistentGraphics(false);
        QObject::connect(qApp, &QGuiApplication::applicationStateChanged, window, [window, engine = &engine](Qt::ApplicationState state) {
            if (state != Qt::ApplicationSuspended)
                return;
            auto letGo = [window, engine] {  // (the window is the engine's)
                window->releaseResources();
                engine->collectGarbage();
                engine->trimComponentCache();
                releaseFontTables();
                gui::giveBackMemory();
            };
            auto stillAway = [] { return QGuiApplication::applicationState() == Qt::ApplicationSuspended; };
            if (!window->isExposed())
                letGo();  // (Android: nothing runs any more once this has been told)
            else
                QTimer::singleShot(50, window, [letGo, stillAway] {  // once the window has heard that it is not seen
                    if (stillAway())
                        letGo();
                });
#ifdef Q_OS_IOS
            dropScreenBuffers(window, [stillAway] {  // (whichever of the two it heard first)
                if (stillAway())
                    gui::giveBackMemory();
                return stillAway();
            });
#endif
        });
    }
    QTimer::singleShot(0, qApp, [quits] { QGuiApplication::setQuitOnLastWindowClosed(quits); });
    if (opened)
        opened();
}

} // namespace on::mobile
