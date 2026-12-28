#include "mobile/tools.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>
#include <QPointer>

#include <algorithm>
#include <set>
#include <thread>

#include "core/library.h"
#include "core/reading_log.h"
#include "core/schema.h"
#include "core/sync/history.h"
#include "core/sync/protocol.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/reading_day.h"
#include "gui/sync_texts.h"
#include "mobile/app.h"
#include "mobile/translator.h"

namespace on::mobile {

using gui::AppContext;
using gui::jqs;
using gui::qs;
using gui::ss;

namespace {

constexpr int kDays = 14;       // bars
constexpr int kPaperDays = 30;  // the papers read most, of these days

QString bytes(const Json& j, const char* key)
{
    auto v = j.value(key, Json(0));
    return gui::dataSize(v.is_number() ? v.get<int64_t>() : 0);
}

int64_t number(const Json& j, const char* key)
{
    auto v = j.value(key, Json(0));
    return v.is_number() ? v.get<int64_t>() : 0;
}

QString count(int64_t n) { return QLocale().toString((qlonglong)n); }

QString files(int64_t n) { return n == 1 ? Tools::tr("1 file") : Tools::tr("%1 files").arg(count(n)); }

// {free, of, used (0..1)}; empty: it cannot be told
QVariantMap disk(const Json& space)
{
    int64_t capacity = space.is_object() ? number(space, "capacity") : 0;
    if (capacity <= 0)
        return {};
    return {{"free", bytes(space, "available")}, {"of", bytes(space, "capacity")},
            {"used", double(capacity - number(space, "free")) / capacity}};
}

QString runningFor(int64_t seconds)
{
    if (seconds >= 2 * 86400)
        return Tools::tr("%1 days").arg(seconds / 86400);
    if (seconds >= 3600)
        return Tools::tr("%1 h %2 min").arg(seconds / 3600).arg(seconds % 3600 / 60);
    return Tools::tr("%1 min").arg(std::max<int64_t>(seconds / 60, 1));
}

QString about(const Json& library)
{
    auto of = [&](const char* key, const QString& one, const QString& more) {
        auto n = number(library, key);
        return n == 1 ? one : more.arg(count(n));
    };
    return QStringList{of("items", Tools::tr("1 item"), Tools::tr("%1 items")), of("notes", Tools::tr("1 note"), Tools::tr("%1 notes")),
                       of("annotations", Tools::tr("1 annotation"), Tools::tr("%1 annotations"))}
        .join(", ");
}

int64_t startOf(QDate day) { return day.startOfDay().toSecsSinceEpoch(); }

// One side of a conflict to read: a note's words; else its fields, those the other side has
// otherwise
QString inFull(const Json& d, const Json& other)
{
    if (!d.is_object())
        return Tools::tr("(deleted)");
    if (jstr(d, "itemType") == "note")
        return qs(htmlToText(jstr(d, "note"))).trimmed();
    static const std::set<std::string> meta = {"key", "version", "dateAdded", "dateModified", "itemType", "parentItem",
                                               "annotationSortIndex", "md5", "mtime", "relations"};
    QStringList lines;
    for (auto& [name, value] : d.items()) {
        if (meta.count(name) || (other.is_object() && other.contains(name) && other[name] == value))
            continue;
        QString text;
        if (value.is_string()) {
            text = qs(value.get<std::string>());
        } else if (name == "creators" && value.is_array()) {
            QStringList names;
            for (auto& c : value)
                names << (jqs(c, "name").isEmpty() ? (jqs(c, "firstName") + ' ' + jqs(c, "lastName")).trimmed() : jqs(c, "name"));
            text = names.join(", ");
        } else if (name == "tags" && value.is_array()) {
            QStringList names;
            for (auto& t : value)
                names << jqs(t, "tag");
            text = names.join(", ");
        } else if (value.is_number() || value.is_boolean()) {
            text = qs(value.dump());
        }
        if (text.isEmpty())
            continue;
        auto label = name == "annotationText"      ? Tools::tr("Text")
                     : name == "annotationComment" ? Tools::tr("Comment")
                     : name == "annotationColor"   ? Tools::tr("Colour")
                     : name == "tags"              ? Tools::tr("Tags")
                     : name == "creators"          ? Tools::tr("Creators")
                     : name == "name"              ? Tools::tr("Name")
                                                   : qs(schema::fieldLabel(name));
        lines << (label.isEmpty() ? qs(name) : label) + ": " + text;
    }
    return lines.isEmpty() ? gui::conflictTitle(d) : lines.join('\n');
}

} // namespace

Tools::Tools(App* app) : QObject(app), app_(app)
{
    connect(&app->controller(), &gui::SyncController::historyChanged, this, [this] {
        ++syncs_;
        emit syncsChanged();
        emit conflictsChanged();
    });
}

// --- the syncs --------------------------------------------------------------------------------------

QVariantList Tools::runs() const
{
    QVariantList out;
    for (auto& run : app_->controller().history().runs()) {
        QStringList errors;
        for (auto& e : run.value("errors", Json::array()))
            if (e.is_string())
                errors << qs(e.get<std::string>());
        bool ok = run.value("ok", true);
        out << QVariantMap{{"when", gui::syncTimeText(jstr(run, "time"))},
                           {"server", jqs(run, "target")},
                           {"by", jqs(run, "by")},
                           {"ok", ok},
                           {"what", gui::syncRunText(run)},
                           {"error", errors.join('\n')},
                           {"changes", (int)run.value("changes", Json::array()).size()},
                           {"more", run.value("more", 0)}};
    }
    return out;
}

QVariantList Tools::changes(int run) const
{
    auto& runs = app_->controller().history().runs();
    if (run < 0 || run >= (int)runs.size())
        return {};
    QVariantList out;
    for (auto& c : runs[run].value("changes", Json::array())) {
        auto kind = jstr(c, "kind");
        auto title = gui::syncChangeTitle(c);
        auto action = jstr(c, "action");
        out << QVariantMap{{"title", title.isEmpty() ? gui::syncKindText(kind) : title},
                           {"about", (title.isEmpty() ? QString() : gui::syncKindText(kind) + " · ") + gui::syncActionText(action) +
                                         (jqs(c, "by").isEmpty() ? QString() : " · " + jqs(c, "by"))},
                           {"kind", qs(kind)},
                           {"incoming", c.value("incoming", false)},
                           {"gone", action == "deleted"},
                           {"libraryId", (qint64)c.value("libraryId", int64_t(0))},
                           {"key", jqs(c, "key")},
                           {"parent", jqs(c, "parentKey")}};
    }
    return out;
}

int Tools::conflictCount() const { return (int)AppContext::get().library().conflicts().size(); }

QVariantList Tools::conflicts() const
{
    QVariantList out;
    for (auto& c : AppContext::get().library().conflicts()) {
        auto& known = c.local.is_object() ? c.local : c.remote;
        auto kind = c.type == "item" ? jstr(known, "itemType") : c.type;
        out << QVariantMap{{"id", (qint64)c.id},
                           {"kind", qs(kind)},
                           {"kindName", gui::syncKindText(kind)},
                           {"when", gui::syncTimeText(c.created)},
                           {"kept", c.kept == "local"},
                           {"here", gui::conflictTitle(c.local)},
                           {"there", gui::conflictTitle(c.remote)}};
    }
    return out;
}

QVariantMap Tools::conflict(qint64 id) const
{
    for (auto& c : AppContext::get().library().conflicts())
        if (c.id == id)
            return {{"here", inFull(c.local, c.remote)}, {"there", inFull(c.remote, c.local)}};
    return {};
}

void Tools::forgetConflicts()
{
    auto& lib = AppContext::get().library();
    for (auto& c : lib.conflicts())
        lib.deleteConflict(c.id);
    emit conflictsChanged();
}

// --- the room taken --------------------------------------------------------------------------------------

void Tools::look()
{
    int generation = ++generation_;  // (answers to an earlier look are dropped)
    pending_ = 1;
    server_.clear();
    QPointer<Tools> self(this);
    auto done = [self, generation](QVariantMap Tools::* where, const QVariantMap& found) {
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, generation, where, found] {
            if (!self || self->generation_ != generation)
                return;
            self->*where = found;
            --self->pending_;
            emit self->storageChanged();
        });
    };
    auto target = AppContext::get().config().activeTarget();
    std::thread([done, dataDir = AppContext::get().library().dataDir(), synced = target.has_value()] {
        QVariantMap out;
        try {
            Library lib(dataDir);  // a connection of its own, on this thread
            auto usage = lib.diskUsage();
            int64_t n = 0, size = 0, missing = 0, unsent = 0;
            QVariantList libraries;
            for (auto& l : usage.value("libraries", Json::array())) {
                n += number(l, "files");
                size += number(l, "fileBytes");
                missing += number(l, "missingFiles");
                libraries << QVariantMap{{"name", jqs(l, "name")}, {"about", about(l)}, {"size", bytes(l, "fileBytes")}};
                if (synced)
                    unsent += int64_t(lib.dirtyObjects(number(l, "id")).size() + lib.tombstones(number(l, "id")).size());
            }
            out = {{"disk", disk(usage.value("disk", Json()))},
                   {"database", bytes(usage, "database")},
                   {"files", files(n)},
                   {"fileSize", bytes(Json{{"n", size}}, "n")},
                   {"missing", missing ? files(missing) : QString()},
                   {"unsent", unsent == 1 ? tr("1 change") : unsent ? tr("%1 changes").arg(count(unsent)) : QString()},
                   {"libraries", libraries}};
        } catch (const std::exception& e) {
            out = {{"error", qs(e.what())}};
        }
        done(&Tools::storage_, out);
    }).detach();
    if (target) {
        ++pending_;
        std::thread([done, t = *target] {
            QVariantMap out;
            try {
                auto transport = gui::makeTransport(t);
                if (auto s = transport->status()) {
                    auto stored = s->value("files", Json::object());
                    QVariantList libraries;
                    for (auto& l : s->value("libraries", Json::array()))
                        libraries << QVariantMap{{"name", jqs(l, "name")}, {"about", about(l)},
                                                 {"size", bytes(l, "fileBytes")},
                                                 {"readOnly", jstr(l, "role") == "read"}};
                    out = {{"version", jqs(*s, "server") + ' ' + jqs(*s, "version")},
                           {"running", runningFor(number(*s, "uptime"))},
                           {"disk", disk(s->value("disk", Json()))},
                           {"database", bytes(*s, "database")},
                           {"files", files(number(stored, "count"))},
                           {"fileSize", bytes(stored, "bytes")},
                           {"translated", Translator::allowanceOf(*s)},
                           {"spoken", Translator::spokenOf(*s)},
                           {"libraries", libraries}};
                } else {  // a server before 0.1.11
                    auto info = transport->info();
                    out = {{"version", jqs(info, "server") + ' ' + jqs(info, "version")}};
                }
            } catch (const sync::SyncError& e) {
                out = {{"error", e.status == 401 ? tr("Not signed in any more: sign out in the settings, and in again.") : qs(e.what())}};
            } catch (const std::exception& e) {
                out = {{"error", qs(e.what())}};
            }
            done(&Tools::server_, out);
        }).detach();
    }
    emit storageChanged();
}

// --- the time read ----------------------------------------------------------------------------------------

QVariantMap Tools::reading() const
{
    auto today = QDate::currentDate();
    auto sessions = app_->reading().sessions(today.addDays(1 - kPaperDays), today);
    auto end = startOf(today.addDays(1));
    auto since = [&](int days) { return gui::readingDuration(readingSeconds(sessions, startOf(today.addDays(1 - days)), end)); };
    QVariantList days, papers;
    int64_t most = 3600;
    for (int i = kDays - 1; i >= 0; --i) {
        auto day = today.addDays(-i);
        auto seconds = readingSeconds(sessions, startOf(day), startOf(day.addDays(1)));
        most = std::max(most, seconds);
        days << QVariantMap{{"day", day.toString(Qt::ISODate)}, {"number", day.day()}, {"seconds", (qint64)seconds},
                            {"text", gui::readingDuration(seconds)}, {"today", i == 0},
                            {"name", QLocale().toString(day, QLocale::LongFormat)}};
    }
    for (auto& p : papersRead(sessions, startOf(today.addDays(1 - kPaperDays)), end)) {
        auto whole = p.latest;  // (its paper's title, also where a note of it was read last)
        whole.note = p.latest.note && p.latest.item == p.latest.attachment;
        auto [library, key] = gui::readWhere(p.latest);
        papers << QVariantMap{{"title", gui::readTitle(whole)},
                              {"text", gui::readingDuration(p.seconds)},
                              {"about", (p.sessions == 1 ? tr("once") : tr("%1 times").arg(p.sessions)) + " · " +
                                            tr("last on %1").arg(QLocale().toString(QDateTime::fromSecsSinceEpoch(p.last).date(),
                                                                                    QLocale::ShortFormat))},
                              {"library", library},
                              {"key", key},
                              {"note", p.latest.note}};
    }
    return {{"today", since(1)}, {"week", since(7)}, {"month", since(kPaperDays)}, {"days", days},
            {"most", (qint64)((most + 3599) / 3600 * 3600)}, {"papers", papers}};
}

// Of a day: what its time went to, by paper and note, in which hours, and when exactly
QVariantMap Tools::readingOn(const QString& iso) const
{
    auto date = QDate::fromString(iso, Qt::ISODate);
    if (!date.isValid())
        return {};
    const auto day = gui::readOn(date, app_->reading().sessions(date, date), colours_);
    auto now = app_->reading().session();
    QVariantList items, hours, spans, list;
    for (auto& i : day.items) {
        items << QVariantMap{{"title", i.title},
                             {"text", gui::readingDuration(i.seconds)},
                             {"share", gui::sharePart(i, day)},
                             {"notes", gui::notesPart(i)},  // (how much of it was in its notes, if some was)
                             {"part", double(i.seconds) / double(day.items[0].seconds)},
                             {"colour", i.colour},
                             {"library", i.libraryId},
                             {"key", i.key},
                             {"note", i.note},
                             {"noteLast", i.latest.note}};
    }
    // (each hour's parts, the most first, of an hour, or of the fullest where two devices made it longer)
    const double full = double(std::max<int64_t>(3600, day.fullest));
    for (int h = 0; h < 24; ++h) {
        QVariantList parts;
        double from = 0;
        for (auto& i : day.items)
            if (i.hours[h]) {
                parts << QVariantMap{{"colour", i.colour}, {"from", from}, {"part", i.hours[h] / full}};
                from += i.hours[h] / full;
            }
        hours << QVariant(parts);
    }
    const double length = double(day.to - day.from);
    for (size_t i = 0; i < day.sessions.size(); ++i)
        if (day.itemOf[i] >= 0) {
            auto& s = day.sessions[i];
            const double from = (std::max(s.start, day.from) - day.from) / length;
            spans << QVariantMap{{"from", from}, {"part", (std::min(s.end, day.to) - day.from) / length - from}, {"colour", day.items[day.itemOf[i]].colour}};
        }
    for (auto& s : readingStretches(day.sessions, gui::kSameStretch)) {
        auto [library, key] = gui::readWhere(s.session);
        list << QVariantMap{{"span", gui::readingSpan(s.session.start, s.session.end, now && now->attachment == s.session.attachment && now->end == s.session.end)},
                            {"text", gui::readingDuration(s.seconds)},
                            {"title", gui::readTitle(s.session)},
                            {"device", qs(s.session.device)},
                            {"library", library},
                            {"key", key},
                            {"note", s.session.note}};
    }
    return {{"title", QLocale().toString(date, QLocale::LongFormat)}, {"text", gui::readingDuration(day.seconds)},
            {"items", items}, {"hours", hours}, {"hour", 3600 / full}, {"spans", spans}, {"sessions", list}};
}

QVariantList Tools::readingColours(int theme) const
{
    QVariantList out;
    for (auto& c : gui::readingColors(gui::Theme(std::clamp(theme, 0, 2))))
        out << c;
    return out;
}

// --- there twice -------------------------------------------------------------------------------------------

QVariantList Tools::duplicates() const
{
    auto& lib = AppContext::get().library();
    auto id = app_->libraryId();
    QVariantList out;
    for (auto& keys : lib.duplicateGroups(id)) {
        auto items = lib.items(id, keys);
        std::stable_sort(items.begin(), items.end(), [](const Json& a, const Json& b) { return jstr(a, "dateAdded") < jstr(b, "dateAdded"); });
        QVariantList group;
        for (auto& d : items) {
            auto key = jqs(d, "key");
            QStringList by, has;
            for (auto& c : d.value("creators", Json::array())) {
                by << (jqs(c, "name").isEmpty() ? jqs(c, "lastName") : jqs(c, "name"));
                break;
            }
            by << jqs(d, "date").left(4) << qs(schema::getField(d, "publicationTitle"));
            by.removeAll(QString());
            int nFiles = 0, nNotes = 0;
            for (auto& c : lib.children(id, jstr(d, "key")))
                ++(jstr(c, "itemType") == "note" ? nNotes : nFiles);
            auto added = QDateTime::fromString(jqs(d, "dateAdded"), Qt::ISODate).toLocalTime().date();
            has << qs(schema::typeLabel(jstr(d, "itemType")));
            if (nFiles)
                has << files(nFiles);
            if (nNotes)
                has << (nNotes == 1 ? tr("1 note") : tr("%1 notes").arg(nNotes));
            if (added.isValid())
                has << tr("added %1").arg(QLocale().toString(added, QLocale::ShortFormat));
            auto pdf = app_->pdfOf(key);
            group << QVariantMap{{"key", key}, {"title", jqs(d, "title")}, {"subtitle", by.join(" · ")}, {"about", has.join(" · ")},
                                 {"kind", jqs(d, "itemType")}, {"cover", pdf.isEmpty() ? QString() : app_->cover(pdf)}};
        }
        if (group.size() > 1)
            out << QVariant(group);
    }
    return out;
}

bool Tools::merge(const QString& keep, const QStringList& others)
{
    if (!app_->editable() || others.isEmpty())
        return false;
    std::vector<std::string> keys;
    for (auto& k : others)
        if (k != keep)
            keys.push_back(ss(k));
    try {
        AppContext::get().library().mergeItems(app_->libraryId(), ss(keep), keys);
    } catch (const std::exception&) {  // (deleted meanwhile, by a sync)
        return false;
    }
    return true;
}

} // namespace on::mobile
