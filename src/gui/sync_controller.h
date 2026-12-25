#pragma once

#include <QObject>
#include <QTimer>

#include <atomic>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "core/config.h"

namespace on::sync {
class ChangeWatcher;
class SyncHistory;
class Transport;
struct SyncReport;
}

namespace on::gui {

// A connection to a sync target: a server, or a folder.
std::unique_ptr<sync::Transport> makeTransport(const SyncTarget& target);

// Runs synchronisation with the active sync target on a background thread
// (with its own database connection) and schedules automatic syncs: after changes
// here, every few minutes, and (with automatic syncs on) as soon as the target tells
// of another computer's changes.
class SyncController : public QObject {
    Q_OBJECT
public:
    explicit SyncController(QObject* parent = nullptr);
    ~SyncController() override;

    bool isRunning() const { return running_; }
    bool hasTarget() const;
    bool isWatching() const { return watcher_ != nullptr; }  // for other computers' changes
    void reloadSettings();
    const sync::SyncHistory& history() const { return *history_; }
    // Download attachment files from the active target on a thread of its own (to copy
    // them: see SyncEngine::downloadAttachments), then done(those that could not be, with
    // why) on the GUI thread, if `context` is still there.
    static void downloadFiles(qint64 libraryId, const std::vector<std::string>& keys, QObject* context,
                              std::function<void(const std::map<std::string, std::string>& failed)> done);

public slots:
    void syncNow();
    void cancel();  // at once: a request that waits for its answer is broken off
    // Before this controller goes while the program stays: its connection for others' changes is
    // closed without waiting (ten seconds, while a server is not reached).
    void stopWatching();
    // A phone's app is behind others: nothing is looked for by itself until it is back
    void rest(bool on);
    // Download one attachment file from the sync target (on-demand file mode).
    void downloadFile(qint64 libraryId, const QString& key);
    // Delete an empty library on the sync target (not here): remoteLibraryDeleted tells how
    // it went.
    void deleteRemoteLibrary(qint64 libraryId);

signals:
    void started();
    void progress(const QString& message);
    void finished(bool ok, const QString& summary);
    void filesDownloaded();  // a sync brought files: new ones, or others in their place
    void fileDownloaded(qint64 libraryId, const QString& key, bool ok, const QString& error);
    void remoteLibraryDeleted(qint64 libraryId, bool ok, const QString& error);
    void historyChanged();

private:
    std::future<void> retireWatcher();

    // What a sync's thread, or the watcher's, looks at, though this controller may be gone
    struct Shared {
        std::atomic<uint64_t> syncCount{0};  // syncs started and finished: odd while one runs
    };
    std::shared_ptr<Shared> shared_ = std::make_shared<Shared>();
    struct Run {
        std::atomic<bool> cancel{false};
        std::mutex mutex;
        sync::Transport* transport = nullptr;
        std::promise<void> over;  // its thread needs nothing any more
    };
    void ended(bool ok, const QString& summary, const std::optional<sync::SyncReport>& report, const std::string& target);
    std::shared_ptr<Run> run_;  // the last one
    std::future<void> runOver_;
    std::atomic<bool> running_{false};
    QTimer autoTimer_;
    QTimer intervalTimer_;
    QTimer historyTimer_;
    bool pendingAfterRun_ = false;
    std::unique_ptr<sync::SyncHistory> history_;
    std::unique_ptr<sync::ChangeWatcher> watcher_;
    bool resting_ = false;
};

} // namespace on::gui
