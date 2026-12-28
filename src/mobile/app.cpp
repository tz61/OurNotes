#include "mobile/app.h"

#include <QApplication>
#include <QClipboard>
#include <QCollator>
#include <QCoreApplication>
#include <QPalette>
#include <QGuiApplication>
#include <QPointer>
#include <QRegularExpression>
#include <QScreen>
#include <QStyleHints>
#include <QSysInfo>
#include <QTextDocument>
#include <QUrl>

#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif

#include <algorithm>
#include <functional>
#include <map>
#include <set>
#include <thread>
#include <utility>

#include "core/fulltext.h"
#include "core/hash.h"
#include "core/links.h"
#include "core/login_link.h"
#include "core/reading_log.h"
#include "core/schema.h"
#include "formats/citation.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/math_render.h"
#include "gui/note_html.h"
#include "gui/read_aloud.h"
#include "gui/rich_text_images.h"
#include "gui/signing_in.h"
#include "gui/theme.h"
#include "mobile/accounts.h"
#include "mobile/covers.h"
#include "mobile/link_inbox.h"
#include "ournotes/version.h"
#include "sync/http_transport.h"

namespace on::mobile {

using gui::AppContext;
using gui::jqs;
using gui::qs;
using gui::ss;

static bool g_arrived = false;  // the window is a new one, for another server's library

App* App::create(QQmlEngine*, QJSEngine*) { return new App; }

App::App(QObject* parent) : QObject(parent), items_(this)
{
    auto& ctx = AppContext::get();
    sort_ = ctx.config().get("/mobile/sort", 0).get<int>();
    searchIn_ = (SearchMode)std::clamp(ctx.config().get("/mobile/searchIn", (int)searchIn_).get<int>(), 0, 2);
    refreshTimer_.setSingleShot(true);
    refreshTimer_.setInterval(100);
    connect(&refreshTimer_, &QTimer::timeout, this, &App::refresh);
    searchTimer_.setSingleShot(true);
    searchTimer_.setInterval(200);
    connect(&searchTimer_, &QTimer::timeout, this, &App::loadItems);
    connect(&ctx, &AppContext::changed, this, [this](qint64, const QString& type, const QString&, const QStringList& keys) {
        // (a page read or the time of it changes nothing that is listed)
        if (type != "setting" || keys.contains("tagColors"))
            refreshTimer_.start();
        if (!sync_.isRunning())
            unsent_ = true;
    });

    connect(&LinkInbox::get(), &LinkInbox::came, this, &App::linkCame);

    // (black paper smears as it scrolls on a phone's screen, and is hard on the eyes beside it)
    gui::setDefaultPageTones(0, 45);
    connect(&ctx, &AppContext::pageToneChanged, this, &App::brightnessChanged);
    connect(&ctx, &AppContext::readAloudSpeedChanged, this, &App::readAloudSpeedChanged);

    connect(&sync_, &gui::SyncController::started, this, [this] {
        syncStatus_ = tr("Syncing…");
        syncFailed_ = false;
        emit syncChanged();
    });
    connect(&sync_, &gui::SyncController::progress, this, [this](const QString& m) {
        syncStatus_ = m;
        emit syncChanged();
    });
    connect(&sync_, &gui::SyncController::finished, this, [this](bool ok, const QString& summary) {
        if (!next_.empty() || !signedIn()) {  // (ended for another server's sake, or signed out of it)
            QMetaObject::invokeMethod(this, &App::goOver, Qt::QueuedConnection);
            return;
        }
        syncStatus_ = summary;
        syncFailed_ = !ok;
        if (ok) {
            unsent_ = false;
            auto& config = AppContext::get().config();
            config.set("/mobile/lastSync", (int64_t)QDateTime::currentSecsSinceEpoch());
            config.save();
        }
        emit syncChanged();
    });
    // The text of the PDFs here, for searches
    auto indexed = [this] {
        int files = 0;
        for (auto& l : AppContext::get().library().libraries())
            files += AppContext::get().library().fulltext().count(l.id);
        indexStatus_ = files == 1 ? tr("1 file can be searched") : tr("%1 files can be searched").arg(files);
        emit indexChanged();
    };
    connect(&indexer_, &gui::FulltextIndexer::progress, this, [this](int done, int total) {
        indexStatus_ = tr("Reading %1 of %2…").arg(done).arg(total);
        emit indexChanged();
    });
    connect(&indexer_, &gui::FulltextIndexer::finished, this, [this, indexed](int read) {
        indexed();
        if (read > 0 && !query_.trimmed().isEmpty())
            refreshTimer_.start();
    });
    indexed();
    indexer_.schedule(8000);
    connect(&sync_, &gui::SyncController::filesDownloaded, this, [this] {
        indexer_.schedule(5000);
        items_.fileChanged({});
        refreshTimer_.start();  // (what shows an item says whether its files are here)
    });
    connect(&sync_, &gui::SyncController::fileDownloaded, this,
            [this](qint64, const QString& key, bool ok, const QString& error) {
                items_.fileChanged(key);
                if (ok)
                    indexer_.schedule(5000);
                if (ok && fileHere(key))
                    emit fileReady(key);
                else
                    emit fileFailed(key, error.isEmpty() ? tr("The server does not have this file.") : error);
            });
    // Back in front: what other computers changed meanwhile (a phone's connection to the
    // server ends when the app is left). Left: what was changed here, while the system still
    // lets it run.
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            // (once what else hears of it has saved what it had: a note, the page read, its time)
            QMetaObject::invokeMethod(this, [this, state] {
                if (state != Qt::ApplicationActive)
                    emit left();
                // (behind other apps it may go on for long, while a PDF is read aloud)
                if (state == Qt::ApplicationSuspended || state == Qt::ApplicationActive)
                    sync_.rest(state == Qt::ApplicationSuspended);
                if (signedIn() && (state == Qt::ApplicationActive || (unsent_ && !sync_.isRunning())))
                    sync_.syncNow();
            }, Qt::QueuedConnection);
        });
    // the time PDFs are read, with the user's other computers'
#ifdef Q_OS_ANDROID
    gui::ReadingTimer::setDeviceName(QJniObject::getStaticObjectField<jstring>("android/os/Build", "MODEL").toString());
#elif defined(Q_OS_IOS)
    auto* screen = QGuiApplication::primaryScreen();
    gui::ReadingTimer::setDeviceName(screen && std::min(screen->size().width(), screen->size().height()) >= 700 ? "iPad" : "iPhone");
#endif
    reading_.target = [this]() -> std::optional<gui::ReadingTimer::Target> {
        if (readNow_.attachmentKey.isEmpty() || QGuiApplication::applicationState() != Qt::ApplicationActive)
            return std::nullopt;
        return readNow_;
    };
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, &reading_, &gui::ReadingTimer::activity);
    connect(&reading_, &gui::ReadingTimer::changed, this, &App::readingChanged);
    applyAppearance();
    chooseLibrary();
    comeBack();
    loadItems();
    if (g_arrived && signedIn())
        QTimer::singleShot(0, this, [this] { sync_.syncNow(); });
}

void App::refresh()
{
    chooseLibrary();
    loadItems();
    ++revision_;
    emit libraryChanged();
    emit revisionChanged();
    emit recentChanged();
    emit readingChanged();
}

// The one looked at, as long as it is there (a first sync replaces the empty one the app began with).
void App::chooseLibrary()
{
    auto& ctx = AppContext::get();
    if (!libraryId_)
        libraryId_ = ctx.config().get("/mobile/library", 0).get<int64_t>();
    if (libraryId_ && ctx.library().library(libraryId_))
        return;
    auto all = ctx.library().libraries();
    libraryId_ = all.empty() ? ctx.library().defaultLibrary() : all.front().id;
    collection_.clear();
    inTrash_ = false;
    tagged_.clear();
    emit scopeChanged();
}

void App::loadItems()
{
    items_.load(libraryId_, ss(collection_), tagged_, query_, (ItemsModel::Sort)std::clamp(sort_, 0, 3), inTrash_, searchIn_);
}

QVariantList App::libraries() const
{
    QVariantList out;
    for (auto& l : AppContext::get().library().libraries())
        out << QVariantMap{{"id", (qint64)l.id}, {"name", qs(l.name)}};
    return out;
}

void App::setLibraryId(qint64 id)
{
    if (id == libraryId_ || !AppContext::get().library().library(id))
        return;
    libraryId_ = id;
    collection_.clear();
    inTrash_ = false;
    tagged_.clear();
    auto& config = AppContext::get().config();
    config.set("/mobile/library", (int64_t)id);
    config.save();
    loadItems();
    emit libraryChanged();
    emit scopeChanged();
    emit recentChanged();
}

QString App::libraryName() const
{
    auto l = AppContext::get().library().library(libraryId_);
    return l ? qs(l->name) : QString();
}

QVariantList App::collections() const
{
    auto all = AppContext::get().library().collections(libraryId_);
    std::multimap<std::string, const Json*> under;
    std::set<std::string> keys;
    for (auto& c : all)
        keys.insert(jstr(c, "key"));
    for (auto& c : all) {
        auto parent = jstr(c, "parentCollection");
        under.emplace(keys.count(parent) ? parent : std::string(), &c);
    }
    QCollator names;
    names.setNumericMode(true);  // ("Lecture 9" before "Lecture 10")
    names.setCaseSensitivity(Qt::CaseInsensitive);
    QVariantList out;
    std::function<void(const std::string&, int)> add = [&](const std::string& parent, int depth) {
        std::vector<const Json*> here;
        for (auto [i, end] = under.equal_range(parent); i != end; ++i)
            here.push_back(i->second);
        std::sort(here.begin(), here.end(), [&](auto* a, auto* b) { return names.compare(jqs(*a, "name"), jqs(*b, "name")) < 0; });
        for (auto* c : here) {
            if (depth > 30)
                return;  // (two inside each other)
            out << QVariantMap{{"key", jqs(*c, "key")}, {"name", jqs(*c, "name")}, {"depth", depth},
                               {"parent", qs(parent)}, {"children", (int)under.count(jstr(*c, "key"))}};
            add(jstr(*c, "key"), depth + 1);
        }
    };
    add({}, 0);
    return out;
}

QStringList App::openCollections() const
{
    QStringList out;
    for (auto& k : AppContext::get().config().get("/mobile/openCollections", Json::array()))
        if (k.is_string())
            out << qs(k.get<std::string>());
    return out;
}

void App::openCollection(const QString& key, bool open)
{
    auto keys = openCollections();
    if (keys.contains(key) == open)
        return;
    keys.removeAll(key);
    if (open)
        keys << key;
    while (keys.size() > 500)  // (those deleted since, and of servers no longer used)
        keys.removeFirst();
    Json all = Json::array();
    for (auto& k : keys)
        all.push_back(ss(k));
    auto& config = AppContext::get().config();
    config.set("/mobile/openCollections", all);
    config.save();
    emit openCollectionsChanged();
}

void App::setCollection(const QString& key)
{
    if (key == collection_ && !inTrash_)
        return;
    inTrash_ = false;
    collection_ = key;
    loadItems();
    emit scopeChanged();
}

void App::setInTrash(bool on)
{
    if (on == inTrash_)
        return;
    inTrash_ = on;
    collection_.clear();
    tagged_.clear();
    loadItems();
    emit scopeChanged();
}

QString App::collectionName() const
{
    auto c = AppContext::get().library().collection(libraryId_, ss(collection_));
    return c ? jqs(*c, "name") : QString();
}

QVariantList App::tags() const
{
    auto all = AppContext::get().library().tags(libraryId_);
    std::stable_sort(all.begin(), all.end(), [](const TagInfo& a, const TagInfo& b) {
        if ((a.position >= 0) != (b.position >= 0))
            return a.position >= 0;
        return a.position >= 0 ? a.position < b.position : a.count > b.count;
    });
    QVariantList out;
    for (auto& t : all)
        if (t.count > 0 || tagged_.contains(qs(t.name)))
            out << QVariantMap{{"name", qs(t.name)}, {"color", qs(t.color)}};
    return out;
}

void App::setTagged(const QStringList& tags)
{
    if (tags == tagged_)
        return;
    tagged_ = tags;
    inTrash_ = false;
    loadItems();
    emit scopeChanged();
}

void App::setQuery(const QString& query)
{
    if (query == query_)
        return;
    query_ = query;
    searchTimer_.start();
    emit scopeChanged();
}

void App::setSearchIn(int where)
{
    if (where == searchIn() || where < 0 || where > 2)
        return;
    searchIn_ = (SearchMode)where;
    auto& config = AppContext::get().config();
    config.set("/mobile/searchIn", where);
    config.save();
    if (!query_.trimmed().isEmpty())
        loadItems();
    emit scopeChanged();
}

void App::setSort(int sort)
{
    if (sort == sort_)
        return;
    sort_ = sort;
    auto& config = AppContext::get().config();
    config.set("/mobile/sort", sort);
    config.save();
    loadItems();
    emit scopeChanged();
}

// --- items -----------------------------------------------------------------------------------------

// "1905-06-30" as people write it; a date in words, or a year, as it is
static QString dateInWords(const QString& date)
{
    static const QRegularExpression iso(R"(^(\d{4})-(\d\d?)(?:-(\d\d?))?$)");
    auto m = iso.match(date.trimmed());
    if (!m.hasMatch())
        return date;
    bool day = !m.captured(3).isEmpty();
    QDate d(m.captured(1).toInt(), m.captured(2).toInt(), day ? m.captured(3).toInt() : 1);
    return d.isValid() ? QLocale(QLocale::English).toString(d, day ? "d MMMM yyyy" : "MMMM yyyy") : date;
}

QVariantMap App::item(const QString& key) const
{
    auto& lib = AppContext::get().library();
    auto d = lib.item(libraryId_, ss(key));
    if (!d)
        return {};
    auto type = jstr(*d, "itemType");
    QStringList creators;
    for (auto& c : d->value("creators", Json::array()))
        creators << (jstr(c, "name").empty() ? (jqs(c, "firstName") + ' ' + jqs(c, "lastName")).trimmed() : jqs(c, "name"));
    QVariantList files, notes;
    QMap<QString, std::pair<int, int>> readAt;  // where its PDFs are read (from 1), of how many pages
    if (auto recent = AppContext::get().config().get("/mobile/recent", Json::array()); recent.is_array())
        for (auto& r : recent)
            if (r.is_object() && jint(r, "library") == libraryId_)
                readAt[jqs(r, "key")] = {(int)jint(r, "page") + 1, (int)jint(r, "pages")};
    auto addFile = [&](const Json& a) {
        auto mode = jstr(a, "linkMode");
        if (mode == "embedded_image" || jbool(a, "deleted") || jint(a, "deleted"))
            return;
        QStringList about;
        if (auto it = readAt.constFind(jqs(a, "key")); it != readAt.constEnd() && it->second > 1)
            about << tr("%1 pages").arg(it->second);
        if (auto n = lib.children(libraryId_, jstr(a, "key"), "annotation").size())
            about << (n == 1 ? tr("1 annotation") : tr("%1 annotations").arg(n));
        files << QVariantMap{{"key", jqs(a, "key")},
                             {"about", about.join(" · ")},
                             {"title", jqs(a, "title").isEmpty() ? jqs(a, "filename") : jqs(a, "title")},
                             {"pdf", jstr(a, "contentType") == "application/pdf" && mode != "linked_url"},
                             {"url", mode == "linked_url" ? jqs(a, "url") : QString()},
                             {"here", lib.attachmentFileExists(libraryId_, a)}};
    };
    auto addNote = [&](const Json& n) {
        if (jbool(n, "deleted") || jint(n, "deleted"))
            return;
        auto title = qs(on::noteTitle(jstr(n, "note")));
        notes << QVariantMap{{"key", jqs(n, "key")}, {"title", title.isEmpty() ? tr("(empty note)") : title}};
    };
    if (type == "attachment")
        addFile(*d);
    else if (type == "note")
        addNote(*d);
    for (auto& c : lib.children(libraryId_, ss(key))) {
        auto t = jstr(c, "itemType");
        if (t == "attachment")
            addFile(c);
        else if (t == "note")
            addNote(c);
    }
    QStringList tags;
    for (auto& t : d->value("tags", Json::array()))
        tags << jqs(t, "tag");
    QVariantList in;
    for (auto& c : d->value("collections", Json::array()))
        if (auto collection = c.is_string() ? lib.collection(libraryId_, c.get<std::string>()) : std::nullopt)
            in << QVariantMap{{"key", jqs(*collection, "key")}, {"name", jqs(*collection, "name")}};

    // what the item says of itself, beside what is at the head of its page
    QVariantList fields;
    static const std::set<std::string> elsewhere = {"title", "abstractNote", "DOI", "url", "date", "publicationTitle",
                                                    "accessDate", "extra", "libraryCatalog", "shortTitle"};
    auto base = schema::baseFieldMap(type);
    for (auto& f : schema::fieldsFor(type)) {
        auto b = base.count(f) ? base[f] : f;
        auto value = jqs(*d, f.c_str());
        if (!value.trimmed().isEmpty() && !elsewhere.count(f) && !elsewhere.count(b))
            fields << QVariantMap{{"name", qs(schema::fieldLabel(f))}, {"value", value}};
    }
    const auto added = qs(isoToLocalDisplay(jstr(*d, "dateAdded")));  // "2026-12-23 19:12"
    QString pdf = pdfOf(key);
    QVariant reading;
    if (auto it = readAt.constFind(pdf); it != readAt.constEnd() && it->first > 1 && it->first <= it->second)
        reading = QVariantMap{{"page", it->first}, {"pages", it->second}};
    return {{"key", key},
            {"reading", reading},
            {"title", type == "note" ? qs(on::noteTitle(jstr(*d, "note"))) : jqs(*d, "title")},
            {"type", qs(schema::typeLabel(type))},
            {"creators", creators.join(", ")},
            {"date", dateInWords(jqs(*d, "date"))},
            {"added", dateInWords(added.section(' ', 0, 0)) + (added.contains(' ') ? ", " + added.section(' ', 1) : QString())},
            {"publication", qs(schema::getField(*d, "publicationTitle"))},
            {"abstract", jqs(*d, "abstractNote")},
            {"doi", jqs(*d, "DOI")},
            {"url", jqs(*d, "url")},
            {"tags", tags},
            {"collections", in},
            {"child", !jstr(*d, "parentItem").empty()},
            {"trashed", jbool(*d, "deleted") || jint(*d, "deleted") != 0},
            {"kind", qs(type)},
            {"fields", fields},
            {"pdf", pdf},
            {"cover", pdf.isEmpty() ? QString() : cover(pdf)},
            {"files", files},
            {"notes", notes}};
}

QString App::pdfOf(const QString& key) const
{
    auto& lib = AppContext::get().library();
    auto d = lib.item(libraryId_, ss(key));
    if (!d)
        return {};
    if (jstr(*d, "itemType") == "attachment")
        return jstr(*d, "contentType") == "application/pdf" ? key : QString();
    auto best = lib.bestAttachment(libraryId_, ss(key));
    return best && jstr(*best, "contentType") == "application/pdf" ? jqs(*best, "key") : QString();
}

QString App::webOf(const QString& key) const
{
    auto d = AppContext::get().library().item(libraryId_, ss(key));
    return d ? webAddress(*d) : QString();
}

QVariantMap App::whereTo(const QString& url) const
{
    auto& lib = AppContext::get().library();
    auto link = parseItemLink(ss(url));
    auto target = link ? linkTarget(lib, *link) : std::nullopt;
    if (!target)
        return {};
    return {{"library", (qint64)target->libraryId},
            {"key", qs(link->key)},
            {"kind", jqs(target->item, "itemType")},
            {"parent", jqs(target->item, "parentItem")},
            {"page", link->page},
            {"y", link->rect ? std::min((*link->rect)[1], (*link->rect)[3]) : 0.0},
            {"mark", qs(link->annotation)}};
}

QString App::linkThatCame() { return LinkInbox::get().take(); }

bool App::fileHere(const QString& key) const
{
    auto& lib = AppContext::get().library();
    auto d = lib.item(libraryId_, ss(key));
    return d && lib.attachmentFileExists(libraryId_, *d);
}

QString App::cover(const QString& pdf) const
{
    auto& lib = AppContext::get().library();
    auto d = lib.item(libraryId_, ss(pdf));
    return d && jstr(*d, "contentType") == "application/pdf" ? Covers::url(pdf, lib.attachmentFile(libraryId_, *d)) : QString();
}

namespace {
constexpr size_t kRecent = 12;
constexpr int kRecentDays = 30;

} // namespace

void App::reading(const QString& pdf, int page, int pages)
{
    auto& config = AppContext::get().config();
    auto all = config.get("/mobile/recent", Json::array());
    Json now = Json::array({Json{{"library", libraryId_}, {"key", ss(pdf)}, {"page", page}, {"pages", pages},
                                 {"time", (int64_t)QDateTime::currentSecsSinceEpoch()}}});
    if (all.is_array())
        for (auto& r : all)
            if (now.size() < kRecent && r.is_object() && (jstr(r, "key") != ss(pdf) || jint(r, "library") != libraryId_))
                now.push_back(r);
    config.set("/mobile/recent", now);
    config.save();
    emit recentChanged();
}

// What was read here, and on the user's other computers (their reading time is synced), the
// last first.
QVariantList App::recent() const
{
    auto& lib = AppContext::get().library();
    struct Read {
        std::string key;
        int64_t time = 0;
        int page = -1, pages = 0;
    };
    std::vector<Read> read;
    auto of = [&](const std::string& key) -> Read& {
        for (auto& r : read)
            if (r.key == key)
                return r;
        read.push_back({key});
        return read.back();
    };
    auto here = AppContext::get().config().get("/mobile/recent", Json::array());
    if (here.is_array())
        for (auto& r : here)
            if (r.is_object() && jint(r, "library") == libraryId_) {
                auto& e = of(jstr(r, "key"));
                e.time = jint(r, "time");
                e.page = (int)jint(r, "page");
                e.pages = (int)jint(r, "pages");
            }
    auto info = lib.library(libraryId_);
    if (auto log = readingLogLibrary(lib); log && info) {
        auto today = QDate::currentDate();
        for (auto& s : readingSessions(lib, *log, gui::readingDay(today.addDays(-kRecentDays)), gui::readingDay(today)))
            if (s.library == info->uid && !s.note) {
                auto& e = of(s.attachment);
                e.time = std::max(e.time, s.end);
            }
    }
    std::stable_sort(read.begin(), read.end(), [](const Read& a, const Read& b) { return a.time > b.time; });

    QVariantList out;
    for (auto& r : read) {
        if (out.size() >= (int)kRecent)
            break;
        auto pdf = lib.item(libraryId_, r.key);
        if (!pdf || jbool(*pdf, "deleted") || jint(*pdf, "deleted") || jstr(*pdf, "contentType") != "application/pdf")
            continue;
        auto parent = lib.item(libraryId_, jstr(*pdf, "parentItem"));
        if (parent && (jbool(*parent, "deleted") || jint(*parent, "deleted")))
            continue;
        auto& d = parent ? *parent : *pdf;
        QString by;
        for (auto& c : d.value("creators", Json::array())) {
            by = jqs(c, "name").isEmpty() ? jqs(c, "lastName") : jqs(c, "name");
            break;
        }
        // (read further elsewhere: the page there)
        if (auto shared = lib.setting(libraryId_, "lastPageIndex_" + r.key); shared.is_number_integer())
            r.page = shared.get<int>();
        out << QVariantMap{{"key", qs(r.key)},
                           {"title", jqs(d, "title")},
                           {"subtitle", by},
                           {"cover", Covers::url(qs(r.key), lib.attachmentFile(libraryId_, *pdf))},
                           // (-1: how many pages it has is not known here)
                           {"progress", r.pages > 1 ? std::clamp(double(r.page) / (r.pages - 1), 0.0, 1.0) : r.pages == 1 ? 1.0 : -1.0}};
    }
    return out;
}

void App::readNow(const QString& key, const QString& title)
{
    readNow_ = {libraryId_, key, title};
    reading_.activity();
}

QString App::readToday() const
{
    auto seconds = countsReading() ? reading_.secondsOn(QDate::currentDate()) : 0;
    return seconds < 60 ? QString() : gui::readingDuration(seconds);
}

void App::setCountsReading(bool on)
{
    auto& config = AppContext::get().config();
    config.set("/reading/enabled", on);
    config.save();
    reading_.activity();
    emit settingsChanged();
    emit readingChanged();
}

bool App::editable() const { return libraryId_ && AppContext::get().editable(libraryId_); }

void App::trash(const QString& key, bool trashed)
{
    if (editable())
        AppContext::get().library().trashItems(libraryId_, {ss(key)}, trashed);
}

void App::erase(const QString& key)
{
    auto& lib = AppContext::get().library();
    auto item = lib.item(libraryId_, ss(key));
    if (editable() && item && (jbool(*item, "deleted") || jint(*item, "deleted")))
        lib.eraseItems(libraryId_, {ss(key)});
}

void App::emptyTrash()
{
    if (editable())
        AppContext::get().library().emptyTrash(libraryId_);
}

void App::setTag(const QString& key, const QString& tag, bool on)
{
    auto name = ss(tag.trimmed());
    if (!editable() || name.empty())
        return;
    auto& lib = AppContext::get().library();
    on ? lib.addTag(libraryId_, {ss(key)}, name) : lib.removeTag(libraryId_, {ss(key)}, name);
}

void App::setFiled(const QString& key, const QString& collection, bool on)
{
    if (!editable() || collection.isEmpty())
        return;
    auto& lib = AppContext::get().library();
    on ? lib.addToCollection(libraryId_, ss(collection), {ss(key)})
       : lib.removeFromCollection(libraryId_, ss(collection), {ss(key)});
}

QString App::movesFrom(const QString& key) const
{
    auto item = AppContext::get().library().item(libraryId_, ss(key));
    if (!item)
        return {};
    std::set<QString> in;
    for (auto& c : item->value("collections", Json::array()))
        if (c.is_string())
            in.insert(qs(c.get<std::string>()));
    if (in.count(collection_))
        return collection_;
    // those there are, and of these the ones in what is shown
    QStringList some;
    std::set<QString> shown;
    for (auto& v : collections()) {  // (each after the one it is in)
        auto c = v.toMap();
        auto its = c["key"].toString();
        if (collection_.isEmpty() || its == collection_ || shown.count(c["parent"].toString()))
            shown.insert(its);
        if (in.count(its) && shown.count(its))
            some << its;
    }
    return some.size() == 1 ? some.first() : QString();
}

QVariantMap App::move(const QString& key, const QString& to)
{
    auto item = AppContext::get().library().item(libraryId_, ss(key));
    const QString from = movesFrom(key);
    if (!editable() || !item || to.isEmpty() || to == from)
        return {};
    auto in = item->value("collections", Json::array());
    const bool was = std::find(in.begin(), in.end(), Json(ss(to))) != in.end();
    // (first there, then away: never in none)
    if (!was)
        setFiled(key, to, true);
    setFiled(key, from, false);
    QString name;
    for (auto& c : collections())
        if (c.toMap()["key"].toString() == to)
            name = c.toMap()["name"].toString();
    return {{"from", from}, {"to", to}, {"name", name}, {"was", was}};
}

void App::moveBack(const QString& key, const QVariantMap& moved)
{
    setFiled(key, moved["from"].toString(), true);
    if (!moved["was"].toBool())
        setFiled(key, moved["to"].toString(), false);
}

QString App::newCollection(const QString& name)
{
    if (!editable() || name.trimmed().isEmpty())
        return {};
    return jqs(AppContext::get().library().createCollection(libraryId_, ss(name.trimmed())), "key");
}

bool App::copyReference(const QString& key)
{
    auto& ctx = AppContext::get();
    auto d = ctx.library().item(libraryId_, ss(key));
    if (!d || !schema::isRegularType(jstr(*d, "itemType")))
        return false;
    auto style = ctx.config().get("/ui/citationStyle", "apa").get<std::string>();
    try {
        QGuiApplication::clipboard()->setText(qs(formats::formatBibliography({*d}, style)).trimmed());
    } catch (const std::exception&) {  // (no such style)
        return false;
    }
    return true;
}

void App::letScroll(QQuickItem* text) { text->setKeepMouseGrab(false); }

bool App::stepBack()
{
#ifdef Q_OS_ANDROID
    if (QNativeInterface::QAndroidApplication::isActivityContext()) {
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        return activity.callMethod<jboolean>("moveTaskToBack", "(Z)Z", jboolean(true));
    }
#endif
    return false;
}
void App::copy(const QString& text) { QGuiApplication::clipboard()->setText(text); }

QDateTime App::lastSync() const
{
    auto at = AppContext::get().config().get("/mobile/lastSync", 0).get<int64_t>();
    return at ? QDateTime::fromSecsSinceEpoch(at) : QDateTime();
}

void App::fetchFile(const QString& key)
{
    if (fileHere(key))
        emit fileReady(key);
    else if (!signedIn())
        emit fileFailed(key, tr("This PDF is not on this device. It comes from your server, once you are signed in."));
    else
        sync_.downloadFile(libraryId_, key);
}

QString App::pdfTitle(const QString& key) const
{
    auto& lib = AppContext::get().library();
    auto pdf = lib.item(libraryId_, ss(key));
    auto parent = pdf ? lib.item(libraryId_, jstr(*pdf, "parentItem")) : std::nullopt;
    return parent ? jqs(*parent, "title") : pdf ? jqs(*pdf, "title") : QString();
}

QVariantMap App::alignedLine(const QString& latex, int at) const
{
    const auto line = gui::alignedLine(latex, at);
    return {{"mark", line.mark}, {"text", line.text}};
}

QString App::noteTitle(const QString& key) const
{
    auto d = AppContext::get().library().item(libraryId_, ss(key));
    return d ? qs(on::noteTitle(jstr(*d, "note"))) : QString();
}

// --- the account ------------------------------------------------------------------------------------

// An address as it is shown: without its scheme
static QString shown(const std::string& url)
{
    static const QRegularExpression scheme("^https?://|/+$");
    return qs(url).remove(scheme);
}

QVariantList App::accounts() const
{
    auto& config = AppContext::get().config();
    auto active = config.activeTarget();
    QVariantList out;
    for (auto& t : config.targets())
        out << QVariantMap{{"id", qs(t.id)}, {"server", shown(t.url)}, {"username", qs(t.username)},
                           {"active", active && active->id == t.id}};
    return out;
}

QString App::goingOver() const
{
    auto t = next_.empty() ? std::nullopt : AppContext::get().config().target(next_);
    return t ? shown(t->url) : QString();
}

static std::function<void()>& reopening()
{
    static std::function<void()> reopen;
    return reopen;
}
void App::setReopen(std::function<void()> reopen) { reopening() = std::move(reopen); }

void App::keepPlace(const QString& pages)
{
    auto& config = AppContext::get().config();
    Json place{{"dir", accounts::libraryDir(config)}, {"library", (int64_t)libraryId_}, {"collection", ss(collection_)},
               {"trash", inTrash_}, {"tags", Json::array()}, {"pages", Json::parse(ss(pages), nullptr, false)}};
    for (auto& t : tagged_)
        place["tags"].push_back(ss(t));
    if (config.get("/mobile/place") == place)
        return;
    config.set("/mobile/place", place);
    config.save();
}

void App::comeBack()
{
    auto& config = AppContext::get().config();
    auto place = config.get("/mobile/place");
    if (!place.is_object())
        return;
    config.set("/mobile/place", nullptr);
    config.save();
    if (g_arrived || jstr(place, "dir") != accounts::libraryDir(config) || jint(place, "library") != libraryId_)
        return;
    auto collection = jstr(place, "collection");
    if (!collection.empty() && AppContext::get().library().collection(libraryId_, collection))
        collection_ = qs(collection);
    inTrash_ = jbool(place, "trash");
    for (auto& t : place.value("tags", Json::array()))
        if (t.is_string())
            tagged_ << qs(t.get<std::string>());
    if (auto pages = place.value("pages", Json()); pages.is_array() && !pages.empty())
        placeKept_ = qs(pages.dump());
}

QString App::placeKept() { return std::exchange(placeKept_, {}); }

QString App::arrival() { return std::exchange(g_arrived, false) ? shown(ss(server())) : QString(); }

bool App::anythingUnsent() const
{
    auto& lib = AppContext::get().library();
    for (auto& l : lib.libraries())
        if (!lib.dirtyObjects(l.id).empty() || !lib.tombstones(l.id).empty())
            return true;
    return false;
}

void App::useAccount(const QString& id)
{
    auto& config = AppContext::get().config();
    auto active = config.activeTarget();
    if (!config.target(ss(id)) || (next_.empty() && active && active->id == ss(id)))
        return;
    next_ = ss(id);
    if (sync_.isRunning())
        sync_.cancel();  // then finished()
    else if (signedIn() && !syncFailed_ && anythingUnsent())
        sync_.syncNow();  // (or it would wait here until one is back; so it does if this fails)
    else
        return goOver();
    emit accountChanged();
}

void App::goOver()
{
    auto id = std::exchange(next_, {});
    auto& config = AppContext::get().config();
    bool another = false;
    if (auto t = config.target(id)) {
        config.setActiveTarget(id);
        another = accounts::show(config, *t);
        config.save();
    }
    if (another && reopening()) {
        g_arrived = true;
        sync_.stopWatching();
        reopening()();  // (soon: this goes with it)
        return;
    }
    syncStatus_.clear();
    syncFailed_ = false;
    sync_.reloadSettings();
    emit accountChanged();
    emit syncChanged();
    if (signedIn())
        sync_.syncNow();
}

QString App::server() const
{
    auto t = AppContext::get().config().activeTarget();
    return t ? qs(t->url) : QString();
}

QString App::username() const
{
    auto t = AppContext::get().config().activeTarget();
    return t ? qs(t->username) : QString();
}

void App::signIn(const QString& server, const QString& user, const QString& password, bool verifyTls)
{
    QString url = server.trimmed();
    if (!url.contains("://"))
        url = "https://" + url;
    SyncTarget t;
    t.kind = "remote";
    t.url = ss(url);
    t.name = ss(QUrl(url).host());
    t.username = ss(user.trimmed());
    t.verifyTls = verifyTls;
    signInTo(t, [t, password = ss(password)](const std::string& device) {
        auto in = t;
        in.token = sync::HttpTransport::login(t.url, t.username, password, device, t.verifyTls);
        return in;
    });
}

QVariantMap App::signInLink(const QString& link) const
{
    if (!isLoginLink(trim(ss(link))))
        return {};
    auto parsed = parseLoginLink(ss(link));
    if (!parsed)
        return {{"error", tr("This sign-in link is damaged: make another one on the other device.")}};
    QStringList words{gui::signInQuestion(*parsed)};
    auto& lib = AppContext::get().library();
    bool some = false;
    for (auto& l : lib.libraries())
        some = some || !lib.itemRows(l.id).empty();
    auto& config = AppContext::get().config();
    SyncTarget account;
    account.url = parsed->server;
    account.username = parsed->user;
    auto active = config.activeTarget();
    if (active && active->id == config.accountId(account.url, account.username))
        words << tr("This device is signed in there already.");
    else if (accounts::takesShown(config, account))
        words << (some ? tr("What is in the library on this device goes to that server.") : QString());
    else
        words << tr("Its library is shown by itself then: nothing of the one you see now goes there.");
    words.removeAll(QString());
    if (auto warning = gui::signInWarning(*parsed); !warning.isEmpty())
        words << warning;
    return {{"title", tr("Sign In?")}, {"words", words.join("\n\n")}, {"server", qs(parsed->server)}, {"user", qs(parsed->user)}};
}

void App::signInWith(const QString& link)
{
    auto parsed = parseLoginLink(ss(link));
    if (!parsed)
        return;
    SyncTarget t;
    t.kind = "remote";
    t.url = parsed->server;
    t.username = parsed->user;
    signInTo(t, [link = *parsed](const std::string& device) { return gui::signInWith(link, device); });
}

// `ask` gets the account with its token, on a thread of its own, for a device of the name it is given
void App::signInTo(const SyncTarget& account, std::function<SyncTarget(const std::string&)> ask)
{
    if (signingIn_)
        return;
    auto id = accounts::idBefore(AppContext::get().config(), account);
    if (id.empty())
        id = AppContext::get().config().accountId(account.url, account.username);
    signingIn_ = true;
    emit accountChanged();
    QPointer<App> self(this);
    auto device = ss("OurNotes on " + QSysInfo::prettyProductName());
    std::thread([self, id, device, ask = std::move(ask)] {
        SyncTarget t;
        QString error;
        try {
            t = ask(device);
            t.id = id;
        } catch (const std::exception& e) {
            error = qs(e.what());
        }
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, t, error] {
                if (!self)
                    return;
                self->signingIn_ = false;
                if (!error.isEmpty()) {
                    emit self->accountChanged();
                    emit self->signInFailed(error);
                    return;
                }
                auto& config = AppContext::get().config();
                auto active = config.activeTarget();
                const bool another = active && active->id != t.id;
                config.upsertTarget(t);
                if (another)
                    config.setActiveTarget(active->id);  // (until its library is there)
                config.save();
                emit self->accountChanged();
                emit self->signedInTo(shown(t.url));
                if (another) {
                    self->useAccount(qs(t.id));
                } else {
                    self->next_ = t.id;
                    self->goOver();
                }
            },
            Qt::QueuedConnection);
    }).detach();
}

void App::signOut(const QString& id)
{
    auto& config = AppContext::get().config();
    auto active = config.activeTarget();
    auto t = id.isEmpty() ? active : config.target(ss(id));
    if (!t)
        return;
    const bool used = active && active->id == t->id;
    if (next_ == t->id)
        next_.clear();
    config.removeTarget(t->id);  // (the first of the others takes its place)
    config.save();
    if (used) {
        if (auto other = config.activeTarget(); other && next_.empty())
            next_ = other->id;
        if (sync_.isRunning())
            sync_.cancel();  // then finished()
        else
            goOver();
    }
    emit accountChanged();
    std::thread([t = *t] {  // its token, no longer valid on the server
        try {
            sync::HttpTransport(t.url, t.token, t.verifyTls).logout();
        } catch (const std::exception&) {
        }
    }).detach();
}

bool App::downloadAll() const
{
    return AppContext::get().config().get("/sync/files", "on_demand").get<std::string>() != "on_demand";
}

void App::setDownloadAll(bool all)
{
    if (all == downloadAll())
        return;
    auto& config = AppContext::get().config();
    config.set("/sync/files", all ? "on_sync" : "on_demand");
    config.save();
    emit settingsChanged();
    if (all && signedIn())
        sync_.syncNow();
}

bool App::fitsText() const { return AppContext::get().config().get("/mobile/fitsText", false).get<bool>(); }

void App::setFitsText(bool on)
{
    if (on == fitsText())
        return;
    auto& config = AppContext::get().config();
    config.set("/mobile/fitsText", on);
    config.save();
    emit settingsChanged();
}

int App::lightBrightness() const { return 100 - gui::pageTone(false); }
int App::darkBrightness() const { return gui::pageTone(true); }
void App::setLightBrightness(int brightness) { gui::setPageTone(false, 100 - brightness); }
void App::setDarkBrightness(int brightness) { gui::setPageTone(true, brightness); }
void App::keepBrightness() { AppContext::get().config().save(); }

qreal App::readAloudSpeed() const { return gui::ReadAloud::defaultSpeed(); }
void App::setReadAloudSpeed(qreal speed) { gui::ReadAloud::setDefaultSpeed(speed); }

QVariantList App::readAloudSpeeds() const
{
    QVariantList out;
    for (double speed : gui::ReadAloud::speeds())
        out << speed;
    return out;
}

bool App::penOnly() const { return AppContext::get().config().get("/mobile/penOnly", false).get<bool>(); }

void App::setPenOnly(bool on)
{
    if (on == penOnly())
        return;
    auto& config = AppContext::get().config();
    config.set("/mobile/penOnly", on);
    config.save();
    emit settingsChanged();
}

static gui::Theme themeOf(int theme) { return theme == 2 ? gui::Theme::Hud : theme == 1 ? gui::Theme::Dark : gui::Theme::Light; }

void App::useTheme(int theme)
{
    auto wanted = themeOf(theme);
    if (wanted == gui::currentTheme() && QGuiApplication::palette().color(QPalette::Base) == gui::colors().paper)
        return;
    gui::useTheme(wanted);
    emit AppContext::get().appearanceChanged();
}

QVariantMap App::colorsOf(int theme) const
{
    const auto& c = gui::themeColors(themeOf(theme));
    return {{"paper", c.paper},   {"ground", c.ground},         {"surface", c.surface}, {"sheet", c.sheet},
            {"raised", c.raised}, {"fill", c.fill},             {"ink", c.ink},         {"soft", c.soft},
            {"faint", c.faint},   {"line", c.line},             {"border", c.border},   {"accent", c.accent},
            {"overAccent", c.overAccent}, {"tint", c.tint},     {"danger", c.danger},   {"desk", c.desk},
            {"shade", c.shade}};
}

int App::appearance() const
{
    return std::clamp(AppContext::get().config().get("/mobile/appearance", 0).get<int>(), 0, 3);
}

void App::setAppearance(int appearance)
{
    if (appearance == this->appearance())
        return;
    auto& config = AppContext::get().config();
    config.set("/mobile/appearance", appearance);
    config.save();
    applyAppearance();
    emit settingsChanged();
}

void App::applyAppearance()
{
    int a = appearance();
    QGuiApplication::styleHints()->setColorScheme(a == 1   ? Qt::ColorScheme::Light
                                                  : a >= 2 ? Qt::ColorScheme::Dark
                                                           : Qt::ColorScheme::Unknown);
}

QString App::version() const { return OURNOTES_VERSION; }

static QString& buildTime()
{
    static QString time;
    return time;
}

void App::setBuildTime(const QString& isoUtc) { buildTime() = isoUtc; }

QString App::built() const
{
    auto t = QDateTime::fromString(buildTime(), Qt::ISODate);
    return t.isValid() ? t.toLocalTime().toString("yyyy-MM-dd HH:mm") : QString();
}

} // namespace on::mobile
