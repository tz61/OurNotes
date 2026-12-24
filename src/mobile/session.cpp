#include "mobile/session.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QTimer>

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
    QTimer::singleShot(0, qApp, [quits] { QGuiApplication::setQuitOnLastWindowClosed(quits); });
    if (opened)
        opened();
}

} // namespace on::mobile
