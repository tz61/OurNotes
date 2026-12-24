#pragma once

#include <QObject>
#include <QQmlApplicationEngine>

#include <functional>
#include <memory>
#include <string>

#include "core/config.h"
#include "core/library.h"
#include "gui/app_context.h"

namespace on::mobile {

// The library shown, and the window that shows it. Another server's library: all of it made
// anew, so that nothing on the screen or on its way belongs to the one before.
class Session : public QObject {
    Q_OBJECT
public:
    Session(fs::path dir, Config& config);
    ~Session() override;

    void open();  // or again, with the library that accounts::libraryDir() names now
    Library& library() { return shown_->library; }
    QQmlApplicationEngine& engine() { return shown_->engine; }

    std::function<void()> opened;  // (for the tests: the window is another one)

private:
    struct Shown {
        Library library;
        gui::AppContext context;
        QQmlApplicationEngine engine;
        Shown(const fs::path& dir, Config& config);
    };
    fs::path dir_;
    Config& config_;
    std::unique_ptr<Shown> shown_;
    std::string lastDir_, lastAccount_;  // that opened
};

} // namespace on::mobile
