#include "core/sync/engine.h"

#include <algorithm>
#include <deque>
#include <map>
#include <set>

#include "core/hash.h"
#include "core/schema.h"
#include "core/util.h"

namespace on::sync {

namespace {

constexpr int kPageSize = 1000;
constexpr size_t kPushBatch = 250;
constexpr int kMaxRounds = 5;

Json withoutVolatile(Json d)
{
    if (d.is_object()) {
        d.erase("version");
        d.erase("dateModified");
    }
    return d;
}

// Of an object as it is sent
std::string hashOf(Json d)
{
    if (d.is_object())
        d.erase("version");
    return md5Hex(d.dump(-1, ' ', false, Json::error_handler_t::replace));
}

std::string modifiedOf(const Json& d) { return d.is_object() ? jstr(d, "dateModified") : std::string(); }

std::string leftAside(int64_t lib) { return "unknown kinds " + std::to_string(lib); }
std::string lookAgain(int64_t lib) { return "look again " + std::to_string(lib); }

std::string shortened(std::string s)
{
    for (auto& c : s)
        if (c == '\n' || c == '\r' || c == '\t')
            c = ' ';
    if (s.size() > 120) {
        size_t cut = 117;
        while (cut > 0 && (s[cut] & 0xC0) == 0x80)  // not inside a UTF-8 sequence
            --cut;
        s = s.substr(0, cut) + "...";
    }
    return s;
}

} // namespace

std::string SyncReport::summary() const
{
    std::string s = "pulled " + std::to_string(pulled) + ", pushed " + std::to_string(pushed);
    if (deletedLocally)
        s += ", removed " + std::to_string(deletedLocally);
    if (librariesRemoved)
        s += ", " + std::to_string(librariesRemoved) + " empty librar" + (librariesRemoved == 1 ? "y" : "ies") +
             " removed";
    if (uploaded || downloaded)
        s += ", files up " + std::to_string(uploaded) + " / down " + std::to_string(downloaded);
    if (conflicts)
        s += ", " + std::to_string(conflicts) + " conflict(s) resolved";
    if (!errors.empty())
        s += ", " + std::to_string(errors.size()) + " error(s)";
    if (cancelled)
        s += " (cancelled)";
    return s;
}

SyncEngine::SyncEngine(Library& library, Transport& transport, std::string targetId, SyncOptions options)
    : library_(library), transport_(transport), targetId_(std::move(targetId)), options_(std::move(options))
{
}

void SyncEngine::log(const std::string& msg) const
{
    if (options_.log)
        options_.log(msg);
}

void SyncEngine::progress(const std::string& stage, int done, int total) const
{
    if (options_.progress)
        options_.progress(stage, done, total);
}

SyncReport SyncEngine::syncAll()
{
    SyncReport report;
    auto remote = transport_.libraries();
    std::map<std::string, RemoteLibrary> remoteByUid;
    for (auto& r : remote)
        remoteByUid[r.uid] = r;
    bool targetHasOwnLibrary =
        std::any_of(remote.begin(), remote.end(), [](auto& r) { return r.type == "user" && r.role == "owner"; });

    for (auto& lib : library_.libraries()) {
        bool known = remoteByUid.count(lib.uid) > 0;
        if (!known && library_.libraryContents(lib.id).empty()) {
            // sync_target is only set once the target has had the library
            std::string why;
            if (lib.syncTarget == targetId_)
                why = "it is no longer on the sync target";
            else if (lib.syncTarget.empty() && lib.type == "user" && targetHasOwnLibrary)
                why = "the sync target has your library already";  // made at first start
            if (!why.empty()) {
                log("Removing the empty library \"" + lib.name + "\": " + why);
                library_.deleteLibrary(lib.id);
                ++report.librariesRemoved;
                continue;
            }
        }
        if (!known) {
            try {
                remoteByUid[lib.uid] = transport_.ensureLibrary(lib.uid, lib.name, lib.type);
            } catch (const SyncError& e) {
                if (e.status != 403)
                    throw;
                report.errors.push_back(lib.name + ": " + e.what());  // no longer shared with us
                continue;
            }
            library_.setSyncName(lib.id, lib.name);
            if (lib.syncTarget == targetId_) {
                // deleted there while it had entries here: upload them all again
                log("Uploading \"" + lib.name + "\" again: it was no longer on the sync target");
                library_.resetSyncState(lib.id, targetId_);
            }
        }
        if (lib.syncTarget != targetId_) {
            log("First sync of \"" + lib.name + "\" with this target");
            library_.resetSyncState(lib.id, targetId_);
        }
    }
    for (auto& [uid, r] : remoteByUid) {
        auto local = library_.libraryByUid(uid);
        int64_t id = local ? local->id : library_.createLibrary(r.name, r.type, uid);
        if (!local) {
            log("Adding library \"" + r.name + "\" from sync target");
            library_.setSyncState(id, targetId_, 0);
            library_.setSyncName(id, r.name);
        } else if (local->name != r.name) {
            syncName(*local, r);
        } else if (local->syncName != r.name) {
            library_.setSyncName(id, r.name);
        }
        library_.setLibraryEditable(id, r.role != "read");
    }

    for (auto& lib : library_.libraries()) {
        if (!remoteByUid.count(lib.uid))
            continue;  // could not be uploaded
        if (cancelled()) {
            report.cancelled = true;
            break;
        }
        try {
            syncLibrary(lib.id, report);
            ++report.libraries;
        } catch (const std::exception& e) {
            report.errors.push_back(lib.name + ": " + e.what());
            log("Error syncing \"" + lib.name + "\": " + e.what());
            if (auto* se = dynamic_cast<const SyncError*>(&e); se && (se->status == 401 || se->status == 0))
                break;  // authentication or connection problem: other libraries will fail too
        }
    }
    library_.notifyRefresh();
    return report;
}

// The side whose name changed since the two last agreed wins; when both did, the
// target's. Before they first agree (versions before 0.1.3 did not sync names), a
// local name other than the default one is kept.
void SyncEngine::syncName(const LibraryInfo& local, RemoteLibrary& remote)
{
    const auto& base = local.syncName;
    bool localChanged = base.empty() ? local.name != Library::kDefaultName : local.name != base;
    bool remoteChanged = !base.empty() && remote.name != base;
    if (remote.role == "owner" && localChanged && !remoteChanged) {
        log("Renaming \"" + remote.name + "\" to \"" + local.name + "\" on the sync target");
        remote = transport_.ensureLibrary(remote.uid, local.name, remote.type);
    } else {
        log("Renaming \"" + local.name + "\" to \"" + remote.name + "\" as on the sync target");
        library_.renameLibrary(local.id, remote.name);
    }
    library_.setSyncName(local.id, remote.name);
}

void SyncEngine::deleteRemoteLibrary(const std::string& uid)
{
    try {
        transport_.deleteLibrary(uid);
    } catch (const SyncError& e) {
        if (e.status != 404 && e.status != 405)
            throw;
        // not there, or a server without this call
        auto remote = transport_.libraries();
        if (std::any_of(remote.begin(), remote.end(), [&](auto& r) { return r.uid == uid; }))
            throw SyncError("the sync server cannot delete libraries; update it to OurNotes 0.1.3 or later", 501);
    }
}

void SyncEngine::syncLibrary(int64_t libraryId, SyncReport& report)
{
    auto lib = library_.library(libraryId);
    if (!lib)
        throw Error("no such library");
    if (lib->syncTarget != targetId_) {
        library_.resetSyncState(lib->id, targetId_);
        lib = library_.library(libraryId);
    }
    log("Syncing \"" + lib->name + "\"");
    kept_.clear();
    revived_.clear();
    kindsSaid_.clear();
    startAgain(*lib);  // (what an older version left aside, or a sync broken off)
    struct Compacted {  // its changes recorded again taken out, when done or given up
        SyncEngine* engine;
        SyncReport& report;
        ~Compacted() { engine->compact(report); }
    } compacted{this, report};
    const auto had = report.pulled + report.deletedLocally + report.conflicts;
    pull(*lib, report);
    if (options_.pulled && report.pulled + report.deletedLocally + report.conflicts != had)
        options_.pulled();
    bool refused = options_.syncFiles && !cancelled() && syncFiles(*lib, report);
    auto exchange = [&] {
        for (int round = 0; round < kMaxRounds && !cancelled(); ++round) {
            if (!push(*lib, report))
                break;
            pull(*lib, report);
        }
    };
    exchange();
    // (deleted once more, by another computer, while this went on: said only if it goes on so)
    constexpr int kFileRounds = 3;
    for (int round = 1; refused && round <= kFileRounds && !cancelled(); ++round) {
        pull(*lib, report);
        if (round > 1)
            exchange();
        refused = syncFiles(*lib, report, round == kFileRounds);
    }
    if (cancelled())
        report.cancelled = true;
}

// --- pull ---------------------------------------------------------------------------------

bool SyncEngine::startAgain(LibraryInfo& lib)
{
    // Left aside by an older version, of a kind it did not know and this one does; or a
    // deletion here taken back, for what another computer put below it (applyRemote())
    auto kinds = split(library_.note(leftAside(lib.id)), ',');
    const bool known = std::any_of(kinds.begin(), kinds.end(), [](auto& k) { return schema::isValidType(k); });
    if (!known && library_.note(lookAgain(lib.id)).empty())
        return false;
    sql::Transaction tx(library_.db());
    if (known)
        library_.setNote(leftAside(lib.id), "");
    library_.setNote(lookAgain(lib.id), "");
    library_.setSyncState(lib.id, targetId_, 0);
    tx.commit();
    lib.syncVersion = 0;
    return true;
}

void SyncEngine::pull(LibraryInfo& lib, SyncReport& report)
{
    do
        pullOnce(lib, report);
    while (!cancelled() && startAgain(lib));  // (once for each level of what was deleted here)
    if (!cancelled())
        settle(lib.id, report);
}

// All is fetched: is what they were kept for still not on the target? What was only not
// known to have arrived there has come back by now, or its own deletion has.
void SyncEngine::settle(int64_t lib, SyncReport& report)
{
    if (kept_.empty())
        return;
    Library::BatchGuard batch(library_);
    sql::Transaction tx(library_.db());
    for (bool gone = true; gone;) {  // (a PDF's mark, then the PDF, then its paper)
        gone = false;
        for (auto k = kept_.begin(); k != kept_.end();) {
            auto now = library_.getObject(lib, "item", k->key);
            if (now && !now->synced && (now->rev != k->rev || library_.unsyncedBelow(lib, k->key))) {
                ++k;
                continue;
            }
            if (now && !now->synced) {
                library_.deleteRemoteObject(lib, "item", k->key);
                ++report.deletedLocally;
                record(report, lib, "item", k->key, k->data, "deleted", true);
                gone = true;
            }
            k = kept_.erase(k);
        }
    }
    for (auto& k : kept_) {
        library_.recordConflict(lib, "item", k.key, k.data, nullptr, "local");
        ++report.conflicts;
    }
    kept_.clear();
    tx.commit();
}

void SyncEngine::pullOnce(LibraryInfo& lib, SyncReport& report)
{
    int64_t since = lib.syncVersion;
    std::string cursor;
    int64_t newVersion = -1;
    int seen = 0;
    // From the start again after a first sync broken off: what came then and has been deleted
    // on the target since is not among what it has, and has to go by not being there.
    std::vector<Tombstone> had;
    std::set<std::pair<std::string, std::string>> there;
    if (since == 0)
        had = library_.syncedObjects(lib.id);
    do {
        auto page = transport_.changes(lib.uid, since, cursor, kPageSize);
        if (newVersion < 0) {
            if (page.version < since ||
                std::any_of(had.begin(), had.end(), [&](auto& o) { return o.version > page.version; })) {
                // The remote library is older than our state (restored backup or
                // recreated): start over and re-upload everything it is missing.
                log("Remote library \"" + lib.name + "\" was reset; resynchronising");
                library_.resetSyncState(lib.id, targetId_);
                since = 0;
                lib.syncVersion = 0;
                had.clear();
                page = transport_.changes(lib.uid, since, cursor, kPageSize);  // (no cursor yet: a continue would end the loop)
            }
            newVersion = page.version;
        }
        {
            Library::BatchGuard batch(library_);
            sql::Transaction tx(library_.db());
            for (auto& o : page.objects) {
                applyRemote(lib.id, o, report);
                if (!had.empty())
                    there.insert({o.type, o.key});
            }
            // In the order of their versions: broken off from here on, the next sync goes on where
            // this one was. (Not past the version at the start: from 0, what is deleted
            // meanwhile is not among them; nor with things to compare.)
            if (!page.next.empty() && !page.objects.empty() && had.empty())
                if (auto done = std::min(page.objects.back().version - 1, newVersion); done > since)
                    library_.setSyncState(lib.id, targetId_, done);
            tx.commit();
        }
        seen += (int)page.objects.size();
        progress("Downloading changes", seen, seen);
        cursor = page.next;
        if (cancelled()) {
            report.cancelled = true;
            return;  // the next sync fetches the rest
        }
    } while (!cursor.empty());
    if (!had.empty()) {
        Library::BatchGuard batch(library_);
        sql::Transaction tx(library_.db());
        for (auto& o : had)
            if (!there.count({o.type, o.key}))
                applyRemote(lib.id, {o.type, o.key, newVersion, true, nullptr}, report);
        tx.commit();
    }
    if (newVersion >= 0) {
        lib.syncVersion = std::max(since, newVersion);
        library_.setSyncState(lib.id, targetId_, lib.syncVersion);
    }
    library_.clearSent(lib.id);  // (what is not among them never got there)
}

// The file goes by its item's name: with a new one the file here is renamed too, else the one
// of the new name was fetched, and this one, with what may have been changed in it here, was
// left behind unseen.
void SyncEngine::renameFile(int64_t lib, const Json& before, const Json& now)
{
    if (jstr(before, "itemType") != "attachment" || jstr(before, "filename") == jstr(now, "filename") ||
        !schema::isStoredLinkMode(jstr(before, "linkMode")) || !schema::isStoredLinkMode(jstr(now, "linkMode")))
        return;
    auto from = library_.attachmentFile(lib, before), to = library_.attachmentFile(lib, now);
    std::error_code ec;
    if (!from.empty() && !to.empty() && fs::is_regular_file(from, ec) && !fs::exists(to, ec))
        fs::rename(from, to, ec);  // (not renamed: fetched, as when it is not here)
}

void SyncEngine::record(SyncReport& report, int64_t lib, const std::string& type, const std::string& key,
                        const Json& data, const std::string& action, bool incoming, const std::string& by)
{
    SyncChange c;
    c.libraryId = lib;
    c.type = type;
    c.key = key;
    c.action = action;
    c.incoming = incoming;
    c.by = by;
    c.kind = type;
    if (data.is_object()) {
        if (type == "item" || type == "file") {
            auto itemType = jstr(data, "itemType");
            if (type == "item")
                c.kind = itemType;
            if (itemType == "note")
                c.title = noteTitle(jstr(data, "note"));
            else if (itemType == "annotation")
                c.title = jstr(data, "annotationText").empty() ? jstr(data, "annotationComment")
                                                               : jstr(data, "annotationText");
            else
                c.title = jstr(data, "title").empty() ? jstr(data, "filename") : jstr(data, "title");
            c.parentKey = jstr(data, "parentItem");
        } else {
            c.title = jstr(data, "name");
        }
    }
    if (type == "setting") {
        c.title = key;
        if (auto of = library_.item(lib, readingPlaceOf(key))) {  // (the note's, or the paper's)
            auto paper = library_.item(lib, jstr(*of, "parentItem"));
            c.title = jstr(*of, "itemType") == "note" ? noteTitle(jstr(*of, "note")) : jstr(paper ? *paper : *of, "title");
        }
    }
    c.title = shortened(c.title);
    if (indexed_ != &report || indexedSize_ != report.changes.size()) {  // another report, or changed elsewhere
        compact(report);
        changeIndex_.clear();
        for (size_t i = 0; i < report.changes.size(); ++i) {
            auto& o = report.changes[i];
            changeIndex_[{o.libraryId, o.type, o.key}] = i;
        }
        superseded_.assign(report.changes.size(), false);
        indexed_ = &report;
    }
    auto found = changeIndex_.find({lib, type, key});
    if (found != changeIndex_.end()) {
        auto& earlier = report.changes[found->second];
        // the last change wins, but an object that came or went in this sync stays added
        if (earlier.action == "added" && action == "changed")
            c.action = "added";
        if (c.title.empty())
            c.title = earlier.title;
        if (c.by.empty() && !incoming && !earlier.incoming)
            c.by = earlier.by;
        superseded_[found->second] = true;  // (taken out by compact())
    }
    if (auto info = library_.library(lib))
        c.library = info->name;
    changeIndex_[{lib, type, key}] = report.changes.size();
    report.changes.push_back(std::move(c));
    superseded_.push_back(false);
    indexedSize_ = report.changes.size();
}

void SyncEngine::compact(SyncReport& report)
{
    if (indexed_ != &report || superseded_.size() != report.changes.size())
        return;  // (nothing marked in it)
    size_t kept = 0;
    for (size_t i = 0; i < report.changes.size(); ++i)
        if (!superseded_[i]) {
            if (kept != i)
                report.changes[kept] = std::move(report.changes[i]);
            ++kept;
        }
    report.changes.resize(kept);
    indexed_ = nullptr;  // (made again at the next record())
    changeIndex_.clear();
    superseded_.clear();
}

void SyncEngine::applyRemote(int64_t lib, const RemoteObject& o, SyncReport& report)
{
    if (!isObjectType(o.type) || !isValidKey(o.key))
        return;
    if (o.type == "item" && !o.deleted && !schema::isValidType(jstr(o.data, "itemType"))) {
        auto kind = jstr(o.data, "itemType");
        if (kindsSaid_.insert(kind).second)
            report.errors.push_back("An entry of a kind this version does not know (" + kind +
                                    ") was left aside; update OurNotes to have it here");
        auto kinds = split(library_.note(leftAside(lib)), ',');
        if (std::find(kinds.begin(), kinds.end(), kind) == kinds.end())
            library_.setNote(leftAside(lib), library_.note(leftAside(lib)) + kind + ",");
        return;
    }
    // Our own, sent before the connection was lost: not a change made elsewhere
    const auto sent = library_.sent(lib, o.type, o.key);
    const bool ours = !o.deleted && !sent.empty() && sent == hashOf(o.data);
    auto local = library_.getObject(lib, o.type, o.key);

    if (o.deleted) {
        if (!local) {
            library_.clearTombstone(lib, o.type, o.key);
            return;
        }
        if (!local->synced && local->version >= o.version)
            return;  // the edit was kept already (below), by a sync broken off before it was sent
        // (New here, sent, and the answer lost: it did arrive, as it has been deleted there since)
        const bool synced = local->synced || (local->version == 0 && !sent.empty() && sent == hashOf(local->data));
        // With a note or a mark here that the target has not had yet: they are kept, and so is
        // what they are of (without it they were nowhere to be seen). Looked at once more when
        // all has been fetched: settle().
        const bool below = o.type == "item" && library_.unsyncedBelow(lib, o.key);
        if (synced && below) {
            library_.markUnsynced(lib, o.type, o.key, o.version);
            if (auto now = library_.getObject(lib, o.type, o.key))
                kept_.push_back({o.key, now->rev, local->data});
            return;
        }
        if (synced) {
            library_.deleteRemoteObject(lib, o.type, o.key);
            ++report.deletedLocally;
            record(report, lib, o.type, o.key, local->data, "deleted", true);
            return;
        }
        // An attachment whose file is not on this computer: with it gone from the target too,
        // there is nothing to keep.
        const bool noFile = o.type == "item" && !below && library_.fileElsewhere(lib, local->data);
        if (noFile) {
            library_.recordConflict(lib, o.type, o.key, local->data, nullptr, "remote");
            library_.deleteRemoteObject(lib, o.type, o.key);
            ++report.conflicts;
            ++report.deletedLocally;
            record(report, lib, o.type, o.key, local->data, "deleted", true);
            return;
        }
        // Edited here but deleted remotely: keep the edit (it will be re-created remotely).
        library_.recordConflict(lib, o.type, o.key, local->data, nullptr, "local");
        library_.setObjectVersion(lib, o.type, o.key, o.version);
        ++report.conflicts;
        return;
    }

    // Put below something deleted here: that deletion, not sent yet, would leave it nowhere to be
    // seen. It is taken back, and what was deleted fetched again.
    auto keepParent = [&] {
        auto parent = o.type == "item" ? jstr(o.data, "parentItem") : std::string();
        if (parent.empty() || library_.hasObject(lib, "item", parent) || !library_.tombstone(lib, "item", parent))
            return;
        library_.clearTombstone(lib, "item", parent);
        library_.setNote(lookAgain(lib), "1");
        revived_.insert(parent);
    };

    if (!local) {
        auto tomb = library_.tombstone(lib, o.type, o.key);
        if (tomb && o.version <= tomb->version)
            return;  // our deletion is newer; it will be pushed
        if (ours) {
            library_.setTombstone(lib, o.type, o.key, o.version);  // deleted here since it was sent
            return;
        }
        if (tomb || !sent.empty() || revived_.count(o.key)) {
            // Deleted here but changed remotely: restore the remote version rather than lose it.
            library_.recordConflict(lib, o.type, o.key, nullptr, o.data, "remote");
            ++report.conflicts;
        }
        library_.putRemoteObject(lib, o.type, o.key, o.data, o.version);
        ++report.pulled;
        record(report, lib, o.type, o.key, o.data, "added", true);
        keepParent();
        return;
    }

    if (local->synced) {
        if (local->version >= o.version)
            return;  // already have it (typically our own push coming back)
        renameFile(lib, local->data, o.data);
        library_.putRemoteObject(lib, o.type, o.key, o.data, o.version);
        ++report.pulled;
        record(report, lib, o.type, o.key, o.data, "changed", true);
        keepParent();
        return;
    }

    // Local object has unsynced changes.
    if (withoutVolatile(local->data) == withoutVolatile(o.data)) {
        if (modifiedOf(local->data) == modifiedOf(o.data))
            library_.markPushed(lib, o.type, o.key, o.version, local->rev);
        else  // the same change made on both: with one time on it
            library_.putRemoteObject(lib, o.type, o.key, o.data, o.version);
        return;
    }
    if (local->version >= o.version)
        return;  // remote unchanged since our last sync: our edit simply wins
    if (ours) {  // changed here since it was sent
        library_.setObjectVersion(lib, o.type, o.key, o.version);
        return;
    }
    // Read on in two places: where one was last, and nothing that was lost
    const bool place = o.type == "setting" && !readingPlaceOf(o.key).empty();
    if (modifiedOf(o.data) > modifiedOf(local->data)) {
        if (!place)
            library_.recordConflict(lib, o.type, o.key, local->data, o.data, "remote");
        renameFile(lib, local->data, o.data);
        library_.putRemoteObject(lib, o.type, o.key, o.data, o.version);
        record(report, lib, o.type, o.key, o.data, "changed", true);
        keepParent();
    } else {
        if (!place)
            library_.recordConflict(lib, o.type, o.key, local->data, o.data, "local");
        library_.setObjectVersion(lib, o.type, o.key, o.version);
    }
    if (!place)
        ++report.conflicts;
}

// --- push ---------------------------------------------------------------------------------

bool SyncEngine::push(LibraryInfo& lib, SyncReport& report)
{
    if (!lib.editable && lib.syncVersion > 0)
        return false;
    auto dirty = library_.dirtyObjects(lib.id);
    auto tombs = library_.tombstones(lib.id);
    if (dirty.empty() && tombs.empty())
        return false;

    struct Pending {
        PushObject obj;
        int64_t rev;
    };
    std::vector<Pending> pending;
    for (auto& d : dirty)  // (moved: a first sync has every object here)
        pending.push_back({{d.type, d.key, d.version, false, std::move(d.data)}, d.rev});
    for (auto& t : tombs)
        pending.push_back({{t.type, t.key, t.version, true, nullptr}, 0});

    bool needPull = false;
    int done = 0;
    for (size_t start = 0; start < pending.size() && !cancelled(); start += kPushBatch) {
        size_t end = std::min(pending.size(), start + kPushBatch);
        std::vector<PushObject> batch;
        std::vector<size_t> at;  // (in pending)
        {
            sql::Transaction tx(library_.db());
            for (size_t i = start; i < end; ++i) {
                auto& o = pending[i].obj;
                // Deleted since they were gathered, or a deletion undone: not sent as they were
                if (o.deleted ? !library_.tombstone(lib.id, o.type, o.key) : !library_.hasObject(lib.id, o.type, o.key)) {
                    needPull = true;  // (and another round, for what they are now)
                    continue;
                }
                if (!o.deleted)
                    library_.setSent(lib.id, o.type, o.key, hashOf(o.data));
                batch.push_back(o);
                at.push_back(i);
            }
            tx.commit();
        }
        done += int(end - start);
        if (batch.empty())
            continue;
        auto result = transport_.push(lib.uid, batch);
        bool batchConflict = false;
        bool wroteCurrentVersion = false;
        {
            Library::BatchGuard guard(library_);
            sql::Transaction tx(library_.db());
            for (size_t i = 0; i < result.results.size() && i < batch.size(); ++i) {
                auto& e = result.results[i];
                auto& p = pending[at[i]];
                if (!p.obj.deleted)
                    library_.clearSent(lib.id, p.obj.type, p.obj.key);
                if (e.status == "ok") {
                    wroteCurrentVersion = wroteCurrentVersion || e.version == result.version;
                    auto by = library_.changedBy(lib.id, p.obj.type, p.obj.key);
                    if (p.obj.deleted) {
                        library_.clearTombstone(lib.id, p.obj.type, p.obj.key);
                        if (library_.hasObject(lib.id, p.obj.type, p.obj.key)) {  // back here meanwhile
                            library_.markUnsynced(lib.id, p.obj.type, p.obj.key, e.version);
                            needPull = true;
                        }
                    } else if (!library_.markPushed(lib.id, p.obj.type, p.obj.key, e.version, p.rev) &&
                               library_.library(lib.id)) {
                        library_.setTombstone(lib.id, p.obj.type, p.obj.key, e.version);  // deleted here meanwhile
                        needPull = true;
                    }
                    ++report.pushed;
                    record(report, lib.id, p.obj.type, p.obj.key, p.obj.data,
                           p.obj.deleted ? "deleted" : p.obj.baseVersion == 0 ? "added" : "changed", false, by);
                } else if (e.status == "conflict") {
                    // (one of a kind this version does not know: no other round will settle it)
                    const bool unknown = e.current && !e.current->deleted && e.current->type == "item" &&
                                         !schema::isValidType(jstr(e.current->data, "itemType"));
                    batchConflict = batchConflict || !unknown;
                    if (e.current)
                        applyRemote(lib.id, *e.current, report);
                } else {
                    report.errors.push_back(p.obj.type + " " + p.obj.key + ": " + e.message);
                }
            }
            tx.commit();
        }
        // If our batch produced the only change since the last pull, skip re-pulling it.
        // (An "ok" for a no-op, e.g. re-deleting a tombstone, does not create a version.)
        if (!batchConflict && wroteCurrentVersion && result.version == lib.syncVersion + 1) {
            lib.syncVersion = result.version;
            library_.setSyncState(lib.id, targetId_, lib.syncVersion);
        } else if (result.version != lib.syncVersion) {
            needPull = true;
        }
        needPull = needPull || batchConflict;
        progress("Uploading changes", done, (int)pending.size());
    }
    // After a conflict resolved in our favour the object is still dirty: the next round pushes it.
    return needPull;
}

// --- files --------------------------------------------------------------------------------

bool SyncEngine::syncFiles(LibraryInfo& lib, SyncReport& report, bool again)
{
    bool refused = false;
    std::map<std::string, FileInfo> remote;
    for (auto& f : transport_.files(lib.uid))
        remote[f.key] = f;

    // only the attachments are read (every sync), not the whole library
    std::deque<Json> attachments;  // (one put at its end leaves the others where they are)
    {
        auto st = library_.db().query("SELECT data FROM items WHERE library_id=? AND item_type='attachment'", lib.id);
        while (st.step()) {
            auto d = Json::parse(st.str(0));
            if (schema::isStoredLinkMode(jstr(d, "linkMode")) && !jstr(d, "filename").empty())
                attachments.push_back(std::move(d));
        }
    }

    int done = 0;
    int errors = 0;  // (the first of them told of one by one)
    int failed = 0;  // fetched in vain, one after the other
    constexpr int kSaidErrors = 20;
    for (size_t n = 0; n < attachments.size(); ++n) {
        auto& att = attachments[n];
        if (cancelled())
            return refused;
        progress("Syncing files", ++done, (int)attachments.size());
        auto key = jstr(att, "key");
        // (as it is now: the others' files may have taken an hour)
        if (auto now = library_.item(lib.id, key); now && !jstr(*now, "filename").empty())
            att = std::move(*now);
        else
            continue;
        auto path = library_.attachmentFile(lib.id, att);
        std::error_code ec;
        bool exists = fs::is_regular_file(path, ec);
        auto it = remote.find(key);
        auto state = library_.fileState(lib.id, key);
        std::string synced = state ? state->syncedMd5 : std::string();

        std::string localMd5;
        bool fetching = false;
        auto upload = [&](const std::string& md5) {
            if (!lib.editable)
                return;
            // In the place of another: is it still the one that was looked at? (The others' files
            // may have taken an hour, and another computer have sent its own.)
            if (it != remote.end()) {
                auto there = transport_.files(lib.uid);
                auto now = std::find_if(there.begin(), there.end(), [&](const FileInfo& f) { return f.key == key; });
                if (now != there.end() && now->md5 != it->second.md5) {
                    if (again)
                        throw SyncError("replaced on another computer at this moment; it is looked at with the next sync",
                                        SyncError::kFile);
                    refused = true;
                    return;
                }
            }
            FileInfo meta;
            meta.key = key;
            meta.md5 = md5;
            meta.filename = jstr(att, "filename");
            meta.contentType = jstr(att, "contentType");
            meta.mtime = jint(att, "mtime");
            library_.setSent(lib.id, "file", key, md5);
            transport_.upload(lib.uid, key, path, meta);
            library_.clearSent(lib.id, "file", key);
            if (!library_.hasObject(lib.id, "item", key)) {  // deleted here meanwhile: there as well, with the file
                if (!library_.tombstone(lib.id, "item", key))
                    library_.setTombstone(lib.id, "item", key, 0);
                return;
            }
            library_.setSyncedMd5(lib.id, key, md5);
            ++report.uploaded;
            // made by whoever made its attachment (still to be pushed: files go first)
            record(report, lib.id, "file", key, att, it == remote.end() ? "added" : "changed", false,
                   library_.changedBy(lib.id, "item", key));
        };
        auto download = [&](const FileInfo& info) {
            if (!options_.downloadFiles) {
                library_.setFileChecksum(lib.id, key, info.md5, info.mtime);
                return;
            }
            // Beside it first: what is in its place may be changed while this comes
            struct Folder {
                fs::path path;
                ~Folder()
                {
                    std::error_code ec;
                    fs::remove_all(path, ec);
                }
            } beside{path.parent_path().parent_path() / (key + ".incoming")};
            fetching = true;
            fs::create_directories(beside.path);
            const auto whole = beside.path / path.filename();
            auto got = transport_.download(lib.uid, key, whole);
            auto now = library_.item(lib.id, key);
            if (!now)
                return;  // deleted here meanwhile
            path = library_.attachmentFile(lib.id, *now);
            std::error_code ec;
            // (or not there before, opened meanwhile, which fetched it, and changed)
            if (fs::is_regular_file(path, ec))
                if (auto there = md5File(path); there != localMd5 && there != got.md5) {
                    refused = true;  // (both changed now: looked at once more)
                    return;
                }
            fs::create_directories(path.parent_path(), ec);
            fs::rename(whole, path, ec);
            if (ec)
                throw SyncError("cannot write " + pathString(path) + ": " + ec.message(), SyncError::kFile);
            library_.fileMd5(lib.id, key, path, true);
            const auto& md5 = got.md5.empty() ? info.md5 : got.md5;
            library_.setSyncedMd5(lib.id, key, md5);
            library_.clearSent(lib.id, "file", key);
            library_.setFileChecksum(lib.id, key, md5, got.mtime > 0 ? got.mtime : info.mtime);
            failed = 0;
            ++report.downloaded;
            record(report, lib.id, "file", key, att, exists ? "changed" : "added", true);
        };

        try {
            if (!exists) {
                if (it != remote.end())
                    download(it->second);
                continue;
            }
            localMd5 = library_.fileMd5(lib.id, key, path);
            // Only a locally changed file may update the item's checksum; a stale
            // file that is about to be replaced must not.
            auto adoptLocal = [&] {
                if (jstr(att, "md5") != localMd5 && library_.refreshAttachmentFile(lib.id, key))
                    if (auto now = library_.item(lib.id, key))
                        att = std::move(*now);
            };
            if (it == remote.end()) {
                adoptLocal();
                upload(localMd5);
            } else if (it->second.md5 == localMd5) {
                library_.setFileChecksum(lib.id, key, localMd5, it->second.mtime);
                if (synced != localMd5)
                    library_.setSyncedMd5(lib.id, key, localMd5);
                library_.clearSent(lib.id, "file", key);
            } else if (localMd5 == synced) {
                download(it->second);
                if (!options_.downloadFiles)  // on demand: replaced elsewhere, the new one fetched when opened
                    fs::remove(path, ec);
            } else if (it->second.md5 == synced || it->second.md5 == library_.sent(lib.id, "file", key)) {
                adoptLocal();  // (there as it was, or as last sent from here, the answer lost)
                upload(localMd5);
            } else {
                // Both sides changed: keep the local file as a separate attachment, take the remote one.
                log("File conflict for " + jstr(att, "filename") + "; keeping both copies");
                auto copy = path.parent_path().parent_path() / (key + ".conflict");
                fs::create_directories(copy);
                auto copyFile = copy / path.filename();
                fs::copy_file(path, copyFile, fs::copy_options::overwrite_existing);
                attachments.push_back(  // (sent in its turn, not with the next sync)
                    library_.importAttachment(lib.id, copyFile, jstr(att, "parentItem"), false,
                                              jstr(att, "title") + " (conflicted copy " + nowIso().substr(0, 10) + ")"));
                // kept: not a conflict again if the download fails
                library_.setSyncedMd5(lib.id, key, localMd5);
                fs::remove_all(copy, ec);
                download(it->second);
                if (!options_.downloadFiles)  // on demand: the remote one fetched when opened (this one is in its copy)
                    fs::remove(path, ec);
                ++report.conflicts;
            }
        } catch (const std::exception& e) {
            auto* se = dynamic_cast<const SyncError*>(&e);
            // deleted there: with an edit of it to send first, or a moment ago by another computer
            if (se && (se->status == 409 || se->status == 404) && !again) {
                refused = true;
                continue;
            }
            // replaced or deleted here while it was sent: it is another now
            auto another = [&] {
                auto now = library_.item(lib.id, key);
                if (!now || library_.attachmentFile(lib.id, *now) != path || !fs::is_regular_file(path, ec))
                    return true;
                try {
                    return !localMd5.empty() && md5File(path) != localMd5;
                } catch (const std::exception&) {
                    return false;  // (cannot be read: that is what is said)
                }
            };
            if (se && se->status != 0 && !again && another()) {
                refused = true;
                continue;
            }
            if (++errors <= kSaidErrors)
                report.errors.push_back(jstr(att, "filename") + ": " + e.what());
            if (se && se->status == 0)
                throw;  // not reached: nor is anything after it
            // Fetched and not to be written, one after the other: a full disk, say
            constexpr int kFailed = 20;
            if (fetching && (!se || se->status == SyncError::kFile) && ++failed == kFailed) {
                report.errors.push_back("The other files wait for the next sync");
                break;
            }
        }
    }
    if (errors > kSaidErrors)
        report.errors.push_back(std::to_string(errors - kSaidErrors) + " more files could not be synced");
    return refused;
}

bool SyncEngine::downloadAttachment(int64_t libraryId, const std::string& key)
{
    auto lib = library_.library(libraryId);
    auto att = library_.item(libraryId, key);
    if (!lib || !att)
        return false;
    auto path = library_.attachmentFile(libraryId, *att);
    if (path.empty())
        return false;
    fs::create_directories(path.parent_path());
    auto info = transport_.download(lib->uid, key, path);
    library_.fileMd5(libraryId, key, path, true);
    library_.setSyncedMd5(libraryId, key, info.md5);
    return true;
}

std::map<std::string, std::string> SyncEngine::downloadAttachments(int64_t libraryId,
                                                                   const std::vector<std::string>& keys)
{
    std::map<std::string, std::string> failed;
    auto lib = library_.library(libraryId);
    if (!lib || lib->syncTarget != targetId_ || keys.empty())
        return failed;
    auto remote = transport_.libraries();
    if (std::none_of(remote.begin(), remote.end(), [&](const RemoteLibrary& r) { return r.uid == lib->uid; })) {
        for (auto& key : keys)
            failed[key] = "the sync target does not have this library";
        return failed;
    }
    for (auto& key : keys) {
        try {
            downloadAttachment(libraryId, key);
        } catch (const SyncError& e) {
            if (e.status != 404)  // (the library there, not the file: nothing to wait for)
                failed[key] = e.what();
        } catch (const std::exception& e) {
            failed[key] = e.what();
        }
    }
    return failed;
}

} // namespace on::sync
