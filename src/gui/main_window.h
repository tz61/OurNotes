#pragma once

#include <QMainWindow>
#include <QPointer>
#include <QRectF>
#include <QElapsedTimer>
#include <QTimer>

#include <optional>
#include <utility>
#include <vector>

class QLabel;
class QMenu;
class QTabWidget;
class QToolButton;

namespace on::gui {

class ArticleLabel;
class LibraryView;
class ReaderTab;
class ReadingTimer;
class ReadingWindow;
class ShortcutsWindow;
class SyncController;
class SyncHistoryWindow;
class StorageWindow;
class ConnectorServer;
class UpdateCheck;
class FulltextIndexer;
struct Scope;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    MainWindow();
    ~MainWindow() override;
    // When the program was built (ISO 8601, UTC), for About; main() sets it.
    static void setBuildTime(const QString& isoUtc);
    UpdateCheck* updates() const { return updates_; }

    // A PDF in a tab, at a page (from 0), at a place on it (see PdfView::showPlace), or at
    // an annotation.
    void openAttachment(int64_t libraryId, const QString& key, int page = -1, const QString& annotation = {},
                        const QRectF& place = {});
    // A note in a tab of its own (see NoteTab), or its tab if it has one.
    void openNote(int64_t libraryId, const QString& key);
    void openFiles(const QStringList& files);
    void offerZoteroImport();
    void selectItem(const QString& key);
    void importZotero();
    // Moves the tabs and everything below them down by this much: in macOS full screen,
    // for the menu and title bar macOS shows over the window (see followTitleBar()).
    void setTitleBarOverlap(int pixels);

public slots:
    // A link to something in a library (ournotes://item/..., see core/links.h; any the app
    // opens comes here): a note opened, a PDF at its page and place or annotation, an item
    // shown in the library.
    void openLink(const QUrl& url);

protected:
    bool event(QEvent* e) override;  // the minimum size, see followMinimumSize()
    bool eventFilter(QObject* watched, QEvent* e) override;
    void changeEvent(QEvent* e) override;
    void closeEvent(QCloseEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dropEvent(QDropEvent* e) override;

private:
    void followTitleBar();
    // The window's minimum size, the contents' (set here rather than by the layout), but
    // not while maximized or full screen: at a fractional scale (150%) KWin shrank the
    // window by a pixel at every change of it, leaving a strip at the bottom of the screen.
    void followMinimumSize();
    void buildActions();
    void toggleTabRows();  // =: the tabs in one row, or in as many as they need
    int findTab(int64_t libraryId, const QString& key) const;  // a reader, loaded or not
    void reopenClosedTab();
    struct ClosedTab {
        int64_t libraryId;
        QString key;
        int index;
    };
    std::vector<ClosedTab> closedTabs_;  // newest last; this window's only, not kept
    // Open tabs and the library's view are saved on quit and restored on start; restored
    // tabs load when they are first shown.
    void saveSession();
    void restoreSession();
    void loadPendingTab(int index);
    void stepTab(int by);
    // The PDFs' tabs named after their items' titles as they are now (renamed in the
    // library, or by a sync).
    void refreshTabTitles();
    void shutDown();
    void updateTabActions();
    // The tab that is in front now: what it shows is named in the status bar; the library, come
    // back to from a tab, selects the item of that.
    void followShownTab();
    void nameArticle();
    // For the library's Continue Reading: the tab that is left, or closed, if it was in front for
    // a while (shortestRead_ ms), and where; and the one in front now, from now on
    void rememberRead();
    QPointer<QWidget> readTab_;
    QElapsedTimer readSince_;
    void showLibrary();  // for something to be selected or made there: not the item of the tab left
    void addReferences(int index, QMenu& menu);  // to a tab's menu
    void showPreferences(int page = 0);
    void restartApplication();
    void showAbout();
    void exportItems(const Scope& scope, const QStringList& keys);
    void importFile();
    void createBibliography(const Scope& scope, const QStringList& keys);
    void copyCitation(bool bibliography);
    void addByIdentifier();
    void retrieveMetadata(int64_t libraryId, const QStringList& keys);
    void newLibrary();
    // Only an empty library: on the sync target first, when it is synced there.
    void deleteLibrary(int64_t libraryId);
    void showConflicts();
    void showSyncHistory();
    void showStorage();
    void showReadingTime();
    void setStatus(const QString& text, int timeoutMs = 0);

    QTabWidget* tabs_;
    LibraryView* library_;
    QToolButton* syncButton_ = nullptr;
    SyncHistoryWindow* syncHistory_ = nullptr;
    StorageWindow* storage_ = nullptr;
    ReadingTimer* reading_ = nullptr;
    ReadingWindow* readingWindow_ = nullptr;
    ShortcutsWindow* shortcuts_ = nullptr;
    ConnectorServer* connector_ = nullptr;
    UpdateCheck* updates_ = nullptr;
    void startConnector(bool on);
    QLabel* status_;
    ArticleLabel* article_;
    std::optional<std::pair<int64_t, QString>> shownItem_;  // of the tab shown last, when not the library
    SyncController* sync_ = nullptr;
    FulltextIndexer* indexer_ = nullptr;
    bool shutDown_ = false;
    bool maximizeWhenShown_ = false;  // see the constructor
    QTimer titleBarTimer_;  // while full screen on macOS
    QTimer tabTitlesTimer_;  // after items changed
    QElapsedTimer steppedTab_;  // since Next Tab or Previous Tab
    bool passingTabs_ = false;  // one after the other: those not loaded yet are, where it ends
    QTimer passedTabs_;
};

} // namespace on::gui
