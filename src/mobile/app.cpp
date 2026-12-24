#include "mobile/app.h"

#include <QApplication>
#include <QClipboard>
#include <QCoreApplication>
#include <QPalette>
#include <QGuiApplication>
#include <QPointer>
#include <QStyleHints>
#include <QSysInfo>
#include <QTextDocument>
#include <QUrl>

#include <functional>
#include <map>
#include <set>
#include <thread>

#include "core/hash.h"
#include "core/schema.h"
#include "formats/citation.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/note_html.h"
#include "gui/rich_text_images.h"
#include "gui/theme.h"
#include "mobile/covers.h"
#include "ournotes/version.h"
#include "sync/http_transport.h"

namespace on::mobile {

using gui::AppContext;
using gui::jqs;
using gui::qs;
using gui::ss;

App* App::create(QQmlEngine*, QJSEngine*) { return new App; }

App::App(QObject* parent) : QObject(parent), items_(this)
{
    auto& ctx = AppContext::get();
    sort_ = ctx.config().get("/mobile/sort", 0).get<int>();
    refreshTimer_.setSingleShot(true);
    refreshTimer_.setInterval(100);
    connect(&refreshTimer_, &QTimer::timeout, this, &App::refresh);
    searchTimer_.setSingleShot(true);
    searchTimer_.setInterval(200);
    connect(&searchTimer_, &QTimer::timeout, this, &App::loadItems);
    connect(&ctx, &AppContext::changed, this, [this] {
        refreshTimer_.start();
        if (!sync_.isRunning())
            unsent_ = true;
    });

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
    connect(&sync_, &gui::SyncController::fileDownloaded, this,
            [this](qint64, const QString& key, bool ok, const QString& error) {
                items_.fileChanged(key);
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
            if (signedIn() && (state == Qt::ApplicationActive || (unsent_ && !sync_.isRunning())))
                sync_.syncNow();
        });
    applyAppearance();
    chooseLibrary();
    loadItems();
}

void App::refresh()
{
    chooseLibrary();
    loadItems();
    ++revision_;
    emit libraryChanged();
    emit revisionChanged();
    emit recentChanged();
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
    emit scopeChanged();
}

void App::loadItems()
{
    items_.load(libraryId_, ss(collection_), query_, (ItemsModel::Sort)std::clamp(sort_, 0, 3));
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
    auto& config = AppContext::get().config();
    config.set("/mobile/library", (int64_t)id);
    config.save();
    loadItems();
    emit libraryChanged();
    emit scopeChanged();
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
    QVariantList out;
    std::function<void(const std::string&, int)> add = [&](const std::string& parent, int depth) {
        std::vector<const Json*> here;
        for (auto [i, end] = under.equal_range(parent); i != end; ++i)
            here.push_back(i->second);
        std::sort(here.begin(), here.end(), [](auto* a, auto* b) {
            return jqs(*a, "name").localeAwareCompare(jqs(*b, "name")) < 0;
        });
        for (auto* c : here) {
            if (depth > 30)
                return;  // (two inside each other)
            out << QVariantMap{{"key", jqs(*c, "key")}, {"name", jqs(*c, "name")}, {"depth", depth}};
            add(jstr(*c, "key"), depth + 1);
        }
    };
    add({}, 0);
    return out;
}

void App::setCollection(const QString& key)
{
    if (key == collection_)
        return;
    collection_ = key;
    loadItems();
    emit scopeChanged();
}

QString App::collectionName() const
{
    auto c = AppContext::get().library().collection(libraryId_, ss(collection_));
    return c ? jqs(*c, "name") : QString();
}

void App::setQuery(const QString& query)
{
    if (query == query_)
        return;
    query_ = query;
    searchTimer_.start();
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
    auto addFile = [&](const Json& a) {
        auto mode = jstr(a, "linkMode");
        if (mode == "embedded_image" || jbool(a, "deleted") || jint(a, "deleted"))
            return;
        files << QVariantMap{{"key", jqs(a, "key")},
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
    QString pdf = pdfOf(key);
    return {{"key", key},
            {"title", type == "note" ? qs(on::noteTitle(jstr(*d, "note"))) : jqs(*d, "title")},
            {"type", qs(schema::typeLabel(type))},
            {"creators", creators.join(", ")},
            {"date", jqs(*d, "date")},
            {"publication", qs(schema::getField(*d, "publicationTitle"))},
            {"abstract", jqs(*d, "abstractNote")},
            {"doi", jqs(*d, "DOI")},
            {"url", jqs(*d, "url")},
            {"tags", tags},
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
}

void App::reading(const QString& pdf, int page, int pages)
{
    auto& config = AppContext::get().config();
    auto all = config.get("/mobile/recent", Json::array());
    Json now = Json::array({Json{{"library", libraryId_}, {"key", ss(pdf)}, {"page", page}, {"pages", pages}}});
    if (all.is_array())
        for (auto& r : all)
            if (now.size() < kRecent && r.is_object() && (jstr(r, "key") != ss(pdf) || jint(r, "library") != libraryId_))
                now.push_back(r);
    if (now == all)
        return;
    config.set("/mobile/recent", now);
    config.save();
    emit recentChanged();
}

QVariantList App::recent() const
{
    auto& lib = AppContext::get().library();
    QVariantList out;
    auto all = AppContext::get().config().get("/mobile/recent", Json::array());
    if (!all.is_array())
        return out;
    for (auto& r : all) {
        if (!r.is_object() || jint(r, "library") != libraryId_)
            continue;
        auto pdf = lib.item(libraryId_, jstr(r, "key"));
        if (!pdf || jbool(*pdf, "deleted") || jint(*pdf, "deleted"))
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
        int pages = (int)jint(r, "pages");
        out << QVariantMap{{"key", jqs(r, "key")},
                           {"title", jqs(d, "title")},
                           {"subtitle", by},
                           {"cover", Covers::url(jqs(r, "key"), lib.attachmentFile(libraryId_, *pdf))},
                           {"progress", pages > 1 ? std::clamp(double(jint(r, "page")) / (pages - 1), 0.0, 1.0) : 1.0}};
    }
    return out;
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
    else
        sync_.downloadFile(libraryId_, key);
}

void App::showNote(QQuickTextDocument* document, const QString& key, const QColor& textColor)
{
    auto* doc = document ? document->textDocument() : nullptr;
    if (!doc)
        return;
    auto& lib = AppContext::get().library();
    auto note = lib.item(libraryId_, ss(key));
    // pictures not on this device yet: fetched, and the note shown again
    std::vector<std::string> missing;
    if (note)
        for (auto& c : lib.children(libraryId_, ss(key), "attachment"))
            if (jstr(c, "linkMode") == "embedded_image" && !lib.attachmentFileExists(libraryId_, c))
                missing.push_back(jstr(c, "key"));
    auto* images = doc->findChild<gui::FittedImageHandler*>();
    if (!images)
        images = gui::FittedImageHandler::install(doc, doc);
    images->setColorSource([textColor] { return gui::formulaColor(textColor); });
    auto html = note ? gui::noteHtmlForEditor(jqs(*note, "note"), libraryId_, doc) : QString();
    doc->setHtml(html);
    gui::styleNoteTables(doc);
    gui::markCaptions(doc);
    if (!missing.empty() && signedIn() && !property("fetched").toStringList().contains(key)) {
        setProperty("fetched", property("fetched").toStringList() << key);  // (once: what the server lacks stays missing)
        gui::SyncController::downloadFiles(libraryId_, missing, document,
                                           [this](const std::map<std::string, std::string>&) {
                                               ++revision_;
                                               emit revisionChanged();
                                           });
    }
}

QString App::noteTitle(const QString& key) const
{
    auto d = AppContext::get().library().item(libraryId_, ss(key));
    return d ? qs(on::noteTitle(jstr(*d, "note"))) : QString();
}

// --- the account ------------------------------------------------------------------------------------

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
    if (signingIn_)
        return;
    QString url = server.trimmed();
    if (!url.contains("://"))
        url = "https://" + url;
    SyncTarget t;
    t.id = randomToken(4);
    t.kind = "remote";
    t.url = ss(url);
    t.name = ss(QUrl(url).host());
    t.username = ss(user.trimmed());
    t.verifyTls = verifyTls;
    signingIn_ = true;
    emit accountChanged();
    QPointer<App> self(this);
    auto device = ss("OurNotes on " + QSysInfo::prettyProductName());
    std::thread([self, t, device, password = ss(password)]() mutable {
        QString error;
        try {
            t.token = sync::HttpTransport::login(t.url, t.username, password, device, t.verifyTls);
        } catch (const std::exception& e) {
            error = qs(e.what());
        }
        QMetaObject::invokeMethod(
            QCoreApplication::instance(),
            [self, t, error] {
                if (!self)
                    return;
                self->signingIn_ = false;
                if (error.isEmpty()) {
                    auto& config = AppContext::get().config();
                    // the same account again: what was synced with it stays synced
                    SyncTarget now = t;
                    if (auto old = config.activeTarget(); old && old->url == t.url && old->username == t.username)
                        now.id = old->id;
                    for (auto& other : config.targets())
                        if (other.id != now.id)
                            config.removeTarget(other.id);
                    config.upsertTarget(now);
                    config.setActiveTarget(now.id);
                    config.save();
                    self->sync_.reloadSettings();
                    self->sync_.syncNow();
                }
                emit self->accountChanged();
                if (!error.isEmpty())
                    emit self->signInFailed(error);
            },
            Qt::QueuedConnection);
    }).detach();
}

void App::signOut()
{
    auto& config = AppContext::get().config();
    auto t = config.activeTarget();
    if (!t)
        return;
    sync_.cancel();
    config.removeTarget(t->id);
    config.save();
    sync_.reloadSettings();
    syncStatus_.clear();
    syncFailed_ = false;
    emit accountChanged();
    emit syncChanged();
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

void App::setDarkTheme(bool dark)
{
    if (dark == gui::isDarkTheme())
        return;
    QPalette p = QGuiApplication::palette();
    p.setColor(QPalette::Window, dark ? QColor(0x1c, 0x1b, 0x1f) : QColor(Qt::white));
    p.setColor(QPalette::WindowText, dark ? QColor(0xe6, 0xe1, 0xe5) : QColor(0x1c, 0x1b, 0x1f));
    p.setColor(QPalette::Base, p.color(QPalette::Window));
    p.setColor(QPalette::Text, p.color(QPalette::WindowText));
    p.setColor(QPalette::Button, p.color(QPalette::Window));
    p.setColor(QPalette::ButtonText, p.color(QPalette::WindowText));
    QApplication::setPalette(p);
    emit AppContext::get().appearanceChanged();
}

int App::appearance() const
{
    return std::clamp(AppContext::get().config().get("/mobile/appearance", 0).get<int>(), 0, 2);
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
                                                  : a == 2 ? Qt::ColorScheme::Dark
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
