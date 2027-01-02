#pragma once

#include <QDateTime>
#include <QObject>
#include <QQuickItem>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <string>

#include "core/config.h"
#include "gui/reading_timer.h"
#include "gui/fulltext_indexer.h"
#include "gui/sync_controller.h"
#include "mobile/items_model.h"
#include "mobile/tools.h"

class QQmlEngine;
class QJSEngine;

namespace on::mobile {

// What the QML shows of the library, its sync and the settings. AppContext exists before it.
class App : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList libraries READ libraries NOTIFY libraryChanged)
    Q_PROPERTY(qint64 libraryId READ libraryId WRITE setLibraryId NOTIFY libraryChanged)
    Q_PROPERTY(bool editable READ editable NOTIFY libraryChanged)  // (a group's may be read only)
    Q_PROPERTY(QString libraryName READ libraryName NOTIFY libraryChanged)
    Q_PROPERTY(QVariantList collections READ collections NOTIFY libraryChanged)
    Q_PROPERTY(QStringList openCollections READ openCollections NOTIFY openCollectionsChanged)  // whose own are shown under them
    Q_PROPERTY(QString collection READ collection WRITE setCollection NOTIFY scopeChanged)
    Q_PROPERTY(QString collectionName READ collectionName NOTIFY scopeChanged)
    Q_PROPERTY(bool inTrash READ inTrash WRITE setInTrash NOTIFY scopeChanged)  // what is listed: the trash
    Q_PROPERTY(QVariantList tags READ tags NOTIFY libraryChanged)  // {name, color}: those with one first, then the most used
    Q_PROPERTY(QStringList tagged READ tagged WRITE setTagged NOTIFY scopeChanged)  // only what has these
    Q_PROPERTY(QString query READ query WRITE setQuery NOTIFY scopeChanged)
    Q_PROPERTY(int searchIn READ searchIn WRITE setSearchIn NOTIFY scopeChanged)  // 0 titles, authors and years, 1 every field, 2 PDFs too
    Q_PROPERTY(int sort READ sort WRITE setSort NOTIFY scopeChanged)
    Q_PROPERTY(QAbstractItemModel* items READ items CONSTANT)
    Q_PROPERTY(int revision READ revision NOTIFY revisionChanged)  // of the library: what shows items reads them again

    Q_PROPERTY(bool signedIn READ signedIn NOTIFY accountChanged)
    Q_PROPERTY(QString server READ server NOTIFY accountChanged)
    Q_PROPERTY(QString username READ username NOTIFY accountChanged)
    Q_PROPERTY(bool signingIn READ signingIn NOTIFY accountChanged)
    Q_PROPERTY(QVariantList accounts READ accounts NOTIFY accountChanged)  // {id, server, username, active} of each server
    Q_PROPERTY(QString goingOver READ goingOver NOTIFY accountChanged)  // to this server, once the sync with the other has ended
    Q_PROPERTY(on::mobile::Tools* tools READ tools CONSTANT)
    Q_PROPERTY(QString indexStatus READ indexStatus NOTIFY indexChanged)  // of the text in PDFs: "12 files", "Reading 3 of 20…"
    Q_PROPERTY(bool syncing READ syncing NOTIFY syncChanged)
    Q_PROPERTY(QString syncStatus READ syncStatus NOTIFY syncChanged)
    Q_PROPERTY(bool syncFailed READ syncFailed NOTIFY syncChanged)
    Q_PROPERTY(QDateTime lastSync READ lastSync NOTIFY syncChanged)  // the last one that went well
    Q_PROPERTY(bool downloadAll READ downloadAll WRITE setDownloadAll NOTIFY settingsChanged)
    Q_PROPERTY(bool fitsText READ fitsText WRITE setFitsText NOTIFY settingsChanged)
    // Of the paper of a PDF's pages, 0 to 100, for every PDF: light ones (gray .. white), dark
    // ones (black .. gray). The desktop's page colour, by how bright it is.
    Q_PROPERTY(int lightBrightness READ lightBrightness WRITE setLightBrightness NOTIFY brightnessChanged)
    Q_PROPERTY(int darkBrightness READ darkBrightness WRITE setDarkBrightness NOTIFY brightnessChanged)
    Q_PROPERTY(qreal readAloudSpeed READ readAloudSpeed WRITE setReadAloudSpeed NOTIFY readAloudSpeedChanged)  // of every PDF
    Q_PROPERTY(QVariantList readAloudSpeeds READ readAloudSpeeds CONSTANT)  // to choose from
    // How loud, on this device: 1 as the voice is by itself; as far as the one that is chosen gets
    Q_PROPERTY(qreal readAloudVolume READ readAloudVolume WRITE setReadAloudVolume NOTIFY readAloudVolumeChanged)
    Q_PROPERTY(qreal readAloudLoudest READ readAloudLoudest NOTIFY readAloudVolumeChanged)
    Q_PROPERTY(bool penOnly READ penOnly WRITE setPenOnly NOTIFY settingsChanged)
    Q_PROPERTY(bool numbersFormulas READ numbersFormulas WRITE setNumbersFormulas NOTIFY settingsChanged)  // new ones in notes
    Q_PROPERTY(int appearance READ appearance WRITE setAppearance NOTIFY settingsChanged)  // 0 the system's, 1 light, 2 dark, 3 HUD
    Q_PROPERTY(QVariantList recent READ recent NOTIFY recentChanged)  // what was read last
    Q_PROPERTY(QString readToday READ readToday NOTIFY readingChanged)  // "23 min", on every device; empty: nothing yet
    Q_PROPERTY(bool countsReading READ countsReading WRITE setCountsReading NOTIFY settingsChanged)
    Q_PROPERTY(int readingIdleMinutes READ readingIdleMinutes WRITE setReadingIdleMinutes NOTIFY settingsChanged)  // without a touch, that count: on every device
    Q_PROPERTY(bool listening MEMBER listening_ NOTIFY listeningChanged)  // the PDF in front is read aloud
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(QString built READ built CONSTANT)  // when, in local time; empty: not known

public:
    explicit App(QObject* parent = nullptr);
    static App* create(QQmlEngine*, QJSEngine*);

    QVariantList libraries() const;
    qint64 libraryId() const { return libraryId_; }
    void setLibraryId(qint64 id);
    bool editable() const;
    QString libraryName() const;
    QVariantList collections() const;  // {key, name, depth}, in order
    QString collection() const { return collection_; }
    void setCollection(const QString& key);
    QString collectionName() const;
    bool inTrash() const { return inTrash_; }
    void setInTrash(bool on);
    QVariantList tags() const;
    QStringList tagged() const { return tagged_; }
    void setTagged(const QStringList& tags);
    QString query() const { return query_; }
    void setQuery(const QString& query);
    int searchIn() const { return (int)searchIn_; }
    void setSearchIn(int where);
    int sort() const { return sort_; }
    void setSort(int sort);
    QAbstractItemModel* items() { return &items_; }
    int revision() const { return revision_; }

    Q_INVOKABLE QVariantMap item(const QString& key) const;
    // The PDF an item opens with a tap; empty if none.
    Q_INVOKABLE QString pdfOf(const QString& key) const;
    Q_INVOKABLE QString webOf(const QString& key) const;  // of a web page: its address (webAddress())
    Q_INVOKABLE bool fileHere(const QString& key) const;
    // Where a link into the library leads: {library, key, kind, parent, page (from 1), y (points from
    // its top), mark}; empty: to nothing that is here.
    Q_INVOKABLE QVariantMap whereTo(const QString& link) const;
    Q_INVOKABLE QString linkThatCame();  // from another app (LinkInbox), once; empty: none
    Q_INVOKABLE QString cover(const QString& pdf) const;  // its first page, small; empty: not here
    // A PDF is read: at `page` of `pages`. {key, title, subtitle, note, words, at, cover, progress}
    // of each in `recent` (gui/recent_reading.h).
    Q_INVOKABLE void reading(const QString& pdf, int page, int pages);
    Q_INVOKABLE void readingNote(const QString& note);  // one under no item
    QVariantList recent() const;
    // The PDF in front now, for the time it is read; empty: none.
    Q_INVOKABLE void readNow(const QString& key, const QString& title);
    QString readToday() const;
    bool countsReading() const { return gui::ReadingTimer::enabled(); }
    void setCountsReading(bool on);
    int readingIdleMinutes() const { return gui::ReadingTimer::idleMinutes(); }
    void setReadingIdleMinutes(int minutes);
    gui::ReadingTimer& reading() { return reading_; }
    // The item as a reference (in the style of the computer's Copy Bibliography), to the clipboard
    Q_INVOKABLE bool copyReference(const QString& key);
    Q_INVOKABLE void copy(const QString& text);
    // A text to be scrolled with what it is in. (Qt: a new one keeps the pointer to itself until
    // it was pressed once, so that the first flick over it moved nothing.)
    Q_INVOKABLE void letScroll(QQuickItem* text);
    // Android: behind what was before it, still there when it is called again. False: elsewhere.
    Q_INVOKABLE bool stepBack();
    Q_INVOKABLE void trash(const QString& key, bool trashed = true);  // an item or a note, or back from there
    Q_INVOKABLE void erase(const QString& key);  // for good, what is in the trash; nothing else
    Q_INVOKABLE void emptyTrash();
    // An item's fields to write in: {name, label, value, tall, main}, the creators as lines of one
    // of them. Set: what went wrong, or nothing.
    Q_INVOKABLE QVariantList fields(const QString& key) const;
    Q_INVOKABLE QString setField(const QString& key, const QString& name, const QString& value);
    // An item's tag, or a collection it is in: set or taken away
    Q_INVOKABLE void setTag(const QString& key, const QString& tag, bool on);
    Q_INVOKABLE void setFiled(const QString& key, const QString& collection, bool on);
    // To another collection: out of the one shown, or of the only one it is in. {from, to: their
    // keys, name: of `to`, was: it was there too}; from is empty where it is not clear which one
    // it should leave. moveBack() takes that and undoes it.
    Q_INVOKABLE QVariantMap move(const QString& key, const QString& to);
    Q_INVOKABLE void moveBack(const QString& key, const QVariantMap& moved);
    Q_INVOKABLE QString movesFrom(const QString& key) const;
    Q_INVOKABLE QString newCollection(const QString& name);  // its key; empty: not made
    Q_INVOKABLE void fetchFile(const QString& key);  // then fileReady or fileFailed
    Q_INVOKABLE QString noteTitle(const QString& key) const;
    // A formula's next line, aligned at its =: {mark, text} (see gui::alignedLine)
    Q_INVOKABLE QVariantMap alignedLine(const QString& latex, int at) const;
    Q_INVOKABLE QString pdfTitle(const QString& key) const;  // of what it is a file of

    bool signedIn() const { return sync_.hasTarget(); }
    QString server() const;
    QString username() const;
    bool signingIn() const { return signingIn_; }
    // The server's address, "https://" added if it names no scheme. Only a token is kept. Its
    // library is shown then: each account has one of its own on this device (accounts.h).
    Q_INVOKABLE void signIn(const QString& server, const QString& user, const QString& password, bool verifyTls);
    // A link that another device made to sign this one in (core/login_link.h). What is asked before
    // it is followed: {title, words, server, user}; {error} if it is one that cannot be right; empty:
    // it is none at all. Nothing goes to the server in it until signInWith().
    Q_INVOKABLE QVariantMap signInLink(const QString& link) const;
    Q_INVOKABLE void signInWith(const QString& link);
    QVariantList accounts() const;
    // To this one's library. What was changed in the one shown is sent first; a sync that runs
    // is ended.
    Q_INVOKABLE void useAccount(const QString& id);
    QString goingOver() const;
    // Its library stays on this device, and is there again when it is signed in to. Of the one
    // in use (or ""): the first of the others is shown then, if there are any.
    Q_INVOKABLE void signOut(const QString& id = {});
    // How another library is shown: all is made anew (Session)
    static void setReopen(std::function<void()> reopen);
    // The system may end the app while it is away. What is shown (the collection, and the pages
    // over the library as Main's pagesOpen() gives them) is kept as the app is left; at the next
    // start the collection is there again, and the pages are given back, once: should one of them
    // be what ended the app, the start after that is without them.
    Q_INVOKABLE void keepPlace(const QString& pages);
    Q_INVOKABLE QString placeKept();  // JSON; empty: none, or it was in another server's library
    // Said once, where one has come to: the server's address; empty: nowhere new
    Q_INVOKABLE QString arrival();
    Tools* tools() { return &tools_; }
    QString indexStatus() const { return indexStatus_; }
    Q_INVOKABLE void rebuildIndex() { indexer_.rebuild(); }
    Q_INVOKABLE void sync() { sync_.syncNow(); }
    bool syncing() const { return sync_.isRunning(); }
    QString syncStatus() const { return syncStatus_; }
    bool syncFailed() const { return syncFailed_; }
    QDateTime lastSync() const;
    bool downloadAll() const;
    void setDownloadAll(bool all);
    bool fitsText() const;  // a PDF's words are as wide as the screen, not its page
    void setFitsText(bool on);
    QStringList openCollections() const;
    Q_INVOKABLE void openCollection(const QString& key, bool open);  // kept
    int lightBrightness() const;
    int darkBrightness() const;
    void setLightBrightness(int brightness);
    void setDarkBrightness(int brightness);
    Q_INVOKABLE void keepBrightness();  // in the settings: once it is let go
    qreal readAloudSpeed() const;
    void setReadAloudSpeed(qreal speed);
    QVariantList readAloudSpeeds() const;
    qreal readAloudVolume() const;
    void setReadAloudVolume(qreal volume);
    qreal readAloudLoudest() const;
    Q_INVOKABLE void keepReadAloudVolume();  // in the settings: once it is let go
    bool numbersFormulas() const;
    void setNumbersFormulas(bool on);
    // A formula's number in its LaTeX: {body: without it, tagged, counted}
    Q_INVOKABLE QVariantMap formulaNumber(const QString& latex) const;
    bool penOnly() const;  // a finger scrolls, only a pen draws
    void setPenOnly(bool on);
    QString version() const;
    QString built() const;
    static void setBuildTime(const QString& isoUtc);
    // The screen's light or dark, for what is drawn in C++ (icons, formulas, PDF pages).
    Q_INVOKABLE void useTheme(int theme);          // 0 light, 1 dark, 2 HUD: for notes, formulas and pages
    Q_INVOKABLE QVariantMap colorsOf(int theme) const;  // by the names of gui::Colors, the desktop's too
    int appearance() const;
    void setAppearance(int appearance);
    gui::SyncController& controller() { return sync_; }

signals:
    void linkCame();
    void left();  // the app, for another or for the home screen: what was open has been saved
    void indexChanged();
    void openCollectionsChanged();
    void brightnessChanged();
    void readAloudSpeedChanged();
    void readAloudVolumeChanged();
    void libraryChanged();
    void scopeChanged();
    void revisionChanged();
    void accountChanged();
    void signInFailed(const QString& message);
    void signedInTo(const QString& server);
    void syncChanged();
    void settingsChanged();
    void recentChanged();
    void readingChanged();
    void listeningChanged();
    void fileReady(const QString& key);
    void fileFailed(const QString& key, const QString& message);

private:
    void refresh();
    void applyAppearance();
    void chooseLibrary();
    void loadItems();
    void goOver();
    void signInTo(const SyncTarget& account, std::function<SyncTarget(const std::string&)> ask);
    void comeBack();
    bool anythingUnsent() const;

    gui::SyncController sync_;
    gui::ReadingTimer reading_;
    gui::ReadingTimer::Target readNow_;
    bool listening_ = false;
    ItemsModel items_;
    QTimer refreshTimer_, searchTimer_;
    qint64 libraryId_ = 0;
    QString collection_, query_;
    bool inTrash_ = false;
    QStringList tagged_;
    int sort_ = 0, revision_ = 0;
    SearchMode searchIn_ = SearchMode::Everything;
    QString placeKept_;
    bool signingIn_ = false, syncFailed_ = false;
    bool unsent_ = false;  // changed here since the last sync
    QString syncStatus_;
    std::string next_;  // the server to go over to
    Tools tools_{this};
    gui::FulltextIndexer indexer_{this};
    QString indexStatus_;
};

} // namespace on::mobile
