#include <doctest.h>

#include <fstream>
#include <map>

#include "core/library.h"
#include "core/sync/engine.h"
#include "core/sync/history.h"
#include "test_helpers.h"

using namespace on;
using namespace on::sync;

namespace {

// In-memory server with the same versioning semantics as ournotesd's Store.
class FakeTransport : public Transport {
public:
    struct Lib {
        RemoteLibrary info;
        std::map<std::pair<std::string, std::string>, RemoteObject> objects;
        std::map<std::string, std::pair<FileInfo, std::string>> files;
    };
    std::map<std::string, Lib> libs;

    Json info() override { return Json{{"server", "fake"}}; }
    std::vector<RemoteLibrary> libraries() override
    {
        std::vector<RemoteLibrary> out;
        for (auto& [uid, l] : libs)
            out.push_back(l.info);
        return out;
    }
    RemoteLibrary ensureLibrary(const std::string& uid, const std::string& name, const std::string& type) override
    {
        auto& l = libs[uid];
        if (l.info.uid.empty())
            l.info = {uid, name, type, "owner", "me", 0};
        else if (l.info.role == "owner" && !name.empty())
            l.info.name = name;
        return l.info;
    }
    bool canDelete = true;  // false: like a server from before libraries could be deleted
    void deleteLibrary(const std::string& uid) override
    {
        auto it = libs.find(uid);
        if (!canDelete || it == libs.end())
            throw SyncError("not found", 404);
        for (auto& [k, o] : it->second.objects)
            if (!o.deleted && (o.type == "item" || o.type == "collection"))
                throw SyncError("not empty", 409);
        libs.erase(it);
    }
    int pagesLeft = 1000000;  // then the connection is lost, once
    ChangesPage changes(const std::string& uid, int64_t since, const std::string& cursor, int limit) override
    {
        if (pagesLeft-- == 0)
            throw SyncError("connection lost", 0);
        auto& l = libs.at(uid);
        std::vector<RemoteObject> all;
        for (auto& [k, o] : l.objects)
            if (o.version > since && !(since == 0 && o.deleted))
                all.push_back(o);
        std::sort(all.begin(), all.end(), [](auto& a, auto& b) {
            return std::tie(a.version, a.type, a.key) < std::tie(b.version, b.type, b.key);
        });
        size_t start = cursor.empty() ? 0 : std::stoul(cursor);
        ChangesPage p;
        p.version = l.info.version;
        for (size_t i = start; i < all.size() && (int)p.objects.size() < limit; ++i)
            p.objects.push_back(all[i]);
        if (start + p.objects.size() < all.size())
            p.next = std::to_string(start + p.objects.size());
        return p;
    }
    PushResult push(const std::string& uid, const std::vector<PushObject>& objects) override
    {
        auto& l = libs.at(uid);
        PushResult r;
        int64_t next = l.info.version + 1;
        bool wrote = false;
        for (auto& o : objects) {
            PushEntry e{o.type, o.key, "ok", next, std::nullopt, {}};
            auto it = l.objects.find({o.type, o.key});
            if (it != l.objects.end() && it->second.version > o.baseVersion) {
                e.status = "conflict";
                e.version = it->second.version;
                e.current = it->second;
            } else {
                l.objects[{o.type, o.key}] = RemoteObject{o.type, o.key, next, o.deleted, o.data};
                if (o.deleted && o.type == "item")
                    l.files.erase(o.key);
                wrote = true;
            }
            r.results.push_back(e);
        }
        if (wrote)
            l.info.version = next;
        r.version = l.info.version;
        return r;
    }
    std::vector<FileInfo> files(const std::string& uid) override
    {
        std::vector<FileInfo> out;
        for (auto& [k, f] : libs.at(uid).files)
            out.push_back(f.first);
        return out;
    }
    FileInfo download(const std::string& uid, const std::string& key, const fs::path& dest,
                      const ProgressFn&) override
    {
        auto& f = libs.at(uid).files.at(key);
        fs::create_directories(dest.parent_path());
        std::ofstream(dest, std::ios::binary) << f.second;
        return f.first;
    }
    FileInfo upload(const std::string& uid, const std::string& key, const fs::path& src, const FileInfo& meta,
                    const ProgressFn&) override
    {
        auto content = readFile(src);
        FileInfo info = meta;
        info.key = key;
        info.md5 = md5Hex(content);
        info.size = (int64_t)content.size();
        libs.at(uid).files[key] = {info, content};
        return info;
    }
};

SyncReport syncWith(Library& lib, Transport& t)
{
    SyncEngine engine(lib, t, "fake");
    auto r = engine.syncAll();
    for (auto& e : r.errors)
        MESSAGE("sync error: " << e);
    return r;
}

std::string titleOf(Library& lib, int64_t id, const std::string& key)
{
    auto d = lib.item(id, key);
    return d ? jstr(*d, "title") : "<missing>";
}

} // namespace

TEST_CASE("two clients converge through a server")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    auto key = jstr(a.createItem(la, Json{{"itemType", "book"}, {"title", "Original"}}), "key");
    auto coll = jstr(a.createCollection(la, "Reading"), "key");
    a.addToCollection(la, coll, {key});
    a.setSetting(la, "tagColors", Json::array({Json{{"name", "x"}, {"color", "#ff6666"}}}));

    auto r1 = syncWith(a, server);
    CHECK(r1.errors.empty());
    CHECK(r1.pushed == 3);
    CHECK(a.dirtyObjects(la).empty());

    // b starts empty and receives the library
    auto r2 = syncWith(b, server);
    CHECK(r2.errors.empty());
    auto libsB = b.libraries();
    REQUIRE(libsB.size() == 1);
    auto lb = libsB[0].id;
    CHECK(titleOf(b, lb, key) == "Original");
    CHECK(b.collectionItemKeys(lb, coll).count(key));
    CHECK(b.tagColors(lb).at("x") == "#ff6666");
    CHECK(b.dirtyObjects(lb).empty());

    // edit on b, sync both ways
    b.updateItem(lb, key, [](Json& d) { d["title"] = "Edited on B"; });
    syncWith(b, server);
    syncWith(a, server);
    CHECK(titleOf(a, la, key) == "Edited on B");

    // deletion propagates
    b.eraseItems(lb, {key});
    syncWith(b, server);
    auto r3 = syncWith(a, server);
    CHECK(r3.deletedLocally == 1);
    CHECK(!a.item(la, key));
}

TEST_CASE("library names are synced: the side that renamed wins")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    a.createItem(la, Json{{"itemType", "book"}, {"title", "Book"}});
    syncWith(a, server);
    syncWith(b, server);
    auto lb = b.libraries().at(0).id;
    auto uid = a.library(la)->uid;
    auto nameOf = [](Library& l, int64_t id) { return l.library(id)->name; };

    a.renameLibrary(la, "Main");
    syncWith(a, server);
    CHECK(server.libs.at(uid).info.name == "Main");
    syncWith(b, server);
    CHECK(nameOf(b, lb) == "Main");
    syncWith(a, server);
    CHECK(nameOf(a, la) == "Main");

    // renamed on both: the one the target has already wins
    b.renameLibrary(lb, "Papers");
    syncWith(b, server);
    a.renameLibrary(la, "Reading");
    syncWith(a, server);
    CHECK(nameOf(a, la) == "Papers");
    CHECK(server.libs.at(uid).info.name == "Papers");

    // a library shared with us keeps its owner's name
    server.libs.at(uid).info.role = "write";
    b.renameLibrary(lb, "Mine");
    syncWith(b, server);
    CHECK(nameOf(b, lb) == "Papers");
}

TEST_CASE("library names before they were synced: a renamed library keeps its name")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    a.createItem(la, Json{{"itemType", "book"}, {"title", "Book"}});
    syncWith(a, server);
    syncWith(b, server);
    auto lb = b.libraries().at(0).id;
    auto uid = a.library(la)->uid;
    // as left by a version that did not sync names: A renamed it, B still has the default
    a.renameLibrary(la, "Main");
    a.setSyncName(la, "");
    b.setSyncName(lb, "");
    syncWith(b, server);
    CHECK(b.library(lb)->name == Library::kDefaultName);
    syncWith(a, server);
    CHECK(server.libs.at(uid).info.name == "Main");
    syncWith(b, server);
    CHECK(b.library(lb)->name == "Main");
}

TEST_CASE("deleting a library: only empty ones, on the target and then on every device")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    a.createItem(la, Json{{"itemType", "book"}, {"title", "Book"}});
    auto extraA = a.createLibrary("Extra", "group");
    auto keepA = a.createLibrary("Keep", "group");
    syncWith(a, server);
    syncWith(b, server);
    REQUIRE(b.libraries().size() == 3);
    auto uidOf = [](Library& l, int64_t id) { return l.library(id)->uid; };
    auto extraUid = uidOf(a, extraA);
    auto keepUid = uidOf(a, keepA);
    CHECK(a.libraryContents(extraA).empty());
    CHECK(!a.libraryContents(la).empty());
    CHECK(a.libraryContents(la).items == 1);

    // the target refuses a library with entries
    SyncEngine engineA(a, server, "fake");
    CHECK_THROWS_AS(engineA.deleteRemoteLibrary(uidOf(a, la)), SyncError);
    CHECK(server.libs.count(uidOf(a, la)));

    engineA.deleteRemoteLibrary(extraUid);
    a.deleteLibrary(extraA);
    CHECK(!server.libs.count(extraUid));
    engineA.deleteRemoteLibrary(extraUid);  // gone already: done
    auto ra = syncWith(a, server);
    CHECK(ra.errors.empty());
    CHECK(!server.libs.count(extraUid));  // not uploaded again

    // B drops its empty copy; one that got entries here meanwhile is uploaded again
    auto keepB = b.libraryByUid(keepUid)->id;
    b.createItem(keepB, Json{{"itemType", "book"}, {"title", "Written offline"}});
    engineA.deleteRemoteLibrary(keepUid);
    a.deleteLibrary(keepA);
    auto rb = syncWith(b, server);
    CHECK(rb.librariesRemoved == 1);
    CHECK(!b.libraryByUid(extraUid));
    REQUIRE(b.libraryByUid(keepUid));
    REQUIRE(server.libs.count(keepUid));
    syncWith(a, server);
    REQUIRE(a.libraryByUid(keepUid));
    CHECK(a.allItems(a.libraryByUid(keepUid)->id).size() == 1);

    // a server that cannot delete libraries says so
    server.canDelete = false;
    CHECK_THROWS_AS(engineA.deleteRemoteLibrary(uidOf(a, la)), SyncError);
}

TEST_CASE("a fresh install's empty default library is not uploaded next to the user's own")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    a.createItem(la, Json{{"itemType", "book"}, {"title", "Book"}});
    syncWith(a, server);

    b.defaultLibrary();  // "don't import" at first start
    auto group = b.createLibrary("Empty group", "group");
    auto rb = syncWith(b, server);
    CHECK(rb.librariesRemoved == 1);
    auto libs = b.libraries();
    REQUIRE(libs.size() == 2);
    CHECK(b.libraryByUid(a.library(la)->uid));
    CHECK(b.library(group));  // made on purpose: uploaded
    CHECK(server.libs.size() == 2);

    // with nothing on the target, it is the user's library and goes up
    FakeTransport empty;
    Library c(tmp.path / "c");
    c.defaultLibrary();
    syncWith(c, empty);
    CHECK(c.libraries().size() == 1);
    CHECK(empty.libs.size() == 1);
}

TEST_CASE("a sync reports what it brought in and sent out, once per object")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    auto paper = jstr(a.createItem(la, Json{{"itemType", "book"}, {"title", "A Book"}}), "key");
    auto note = jstr(a.createNote(la, "<p>Draft</p>", paper), "key");
    for (const char* text : {"<p>a</p>", "<p>ab</p>", "<p>abc</p>"})  // typed in three goes
        a.updateItem(la, note, [&](Json& d) { d["note"] = text; });
    auto ra = syncWith(a, server);
    auto find = [](const SyncReport& r, const std::string& key) {
        int n = 0;
        const SyncChange* found = nullptr;
        for (auto& c : r.changes)
            if (c.key == key) {
                ++n;
                found = &c;
            }
        REQUIRE(n == 1);
        return *found;
    };
    auto sent = find(ra, note);
    CHECK(sent.action == "added");
    CHECK(!sent.incoming);
    CHECK(sent.kind == "note");
    CHECK(sent.title == "abc");
    CHECK(sent.parentKey == paper);
    CHECK(sent.library == Library::kDefaultName);
    CHECK(find(ra, paper).title == "A Book");

    auto rb = syncWith(b, server);
    auto got = find(rb, note);
    CHECK(got.incoming);
    CHECK(got.action == "added");
    CHECK(got.title == "abc");

    a.updateItem(la, note, [](Json& d) { d["note"] = "<p>abcd</p>"; });
    syncWith(a, server);
    auto changed = find(syncWith(b, server), note);
    CHECK(changed.action == "changed");
    CHECK(changed.title == "abcd");

    a.eraseItems(la, {note});
    CHECK(find(syncWith(a, server), note).action == "deleted");
    auto gone = find(syncWith(b, server), note);
    CHECK(gone.action == "deleted");
    CHECK(gone.incoming);
    CHECK(gone.title == "abcd");  // from the copy that was removed
    CHECK(syncWith(b, server).changes.empty());
}

TEST_CASE("changes ournotes-cli made are told apart in the sync report and the history")
{
    TempDir tmp;
    FakeTransport server;
    Library app(tmp.path / "data");
    Library cli(tmp.path / "data");  // another program on the same library
    cli.setOrigin("ournotes-cli");
    auto lib = app.defaultLibrary();
    auto old = jstr(app.createNote(lib, "<p>Old</p>"), "key");
    syncWith(app, server);

    auto byCli = jstr(cli.createItem(lib, Json{{"itemType", "book"}, {"title", "By the agent"}}), "key");
    auto both = jstr(cli.createItem(lib, Json{{"itemType", "book"}, {"title", "Both"}}), "key");
    app.updateItem(lib, both, [](Json& d) { d["title"] = "Both, then the app"; });
    auto appFirst = jstr(app.createItem(lib, Json{{"itemType", "book"}, {"title", "App first"}}), "key");
    cli.updateItem(lib, appFirst, [](Json& d) { d["title"] = "App first, then the agent"; });
    auto byApp = jstr(app.createItem(lib, Json{{"itemType", "book"}, {"title", "By the app"}}), "key");
    cli.eraseItems(lib, {old});
    CHECK(app.changedBy(lib, "item", byCli) == "ournotes-cli");
    CHECK(app.changedBy(lib, "item", byApp).empty());

    auto report = syncWith(app, server);
    std::map<std::string, std::string> by;
    for (auto& c : report.changes)
        if (!c.incoming)
            by[c.key] = c.by;
    REQUIRE(by.size() == 5);
    CHECK(by[byCli] == "ournotes-cli");
    CHECK(by[both] == "ournotes-cli, OurNotes");
    CHECK(by[appFirst] == "OurNotes, ournotes-cli");
    CHECK(by[byApp].empty());
    CHECK(by[old] == "ournotes-cli");  // a deletion
    // synced: forgotten, so the app's next change of it is the app's alone
    CHECK(app.changedBy(lib, "item", byCli).empty());
    app.updateItem(lib, byCli, [](Json& d) { d["title"] = "Renamed in the app"; });
    for (auto& c : syncWith(app, server).changes)
        CHECK(c.by.empty());

    // ournotes-cli syncing itself: in the same history file, which the app reads again
    auto file = tmp.path / "data" / "sync-history.json";
    sync::SyncHistory appHistory(file);
    appHistory.add("server", report, true, "pushed 5");
    sync::SyncHistory cliHistory(file, "ournotes-cli");
    CHECK(cliHistory.runs().size() == 1);
    cli.updateItem(lib, byApp, [](Json& d) { d["title"] = "Renamed by the agent"; });
    cliHistory.add("server", syncWith(cli, server), true, "pushed 1");
    CHECK(appHistory.reload());
    CHECK(!appHistory.reload());
    REQUIRE(appHistory.runs().size() == 2);
    CHECK(appHistory.runs()[0]["by"] == "ournotes-cli");
    CHECK(appHistory.runs()[0]["changes"][0]["by"] == "ournotes-cli");
    CHECK(!appHistory.runs()[1].contains("by"));
    CHECK(appHistory.runs()[1]["changes"].size() == 4);  // the one the agent renamed since is under its sync
    appHistory.addFailure("server", "cannot reach the server");
    CHECK(sync::SyncHistory(file).runs().size() == 3);  // nothing of the other's lost
}

TEST_CASE("concurrent edits: last writer wins and the loser is kept as a conflict")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    auto key = jstr(a.createItem(la, Json{{"itemType", "book"}, {"title", "Base"}}), "key");
    syncWith(a, server);
    syncWith(b, server);
    auto lb = b.libraries()[0].id;

    a.updateItem(la, key, [](Json& d) { d["title"] = "From A"; });
    // make B's edit strictly newer
    auto data = *b.item(lb, key);
    data["title"] = "From B";
    b.saveItem(lb, data);
    b.updateItem(lb, key, [](Json& d) { d["dateModified"] = "2999-01-01T00:00:00Z"; });
    {
        // updateItem re-stamps dateModified; force a far-future timestamp directly
        auto d = *b.item(lb, key);
        d["dateModified"] = "2999-01-01T00:00:00Z";
        b.importObject(lb, "item", d);
    }

    syncWith(a, server);
    auto rb = syncWith(b, server);
    CHECK(rb.conflicts == 1);
    CHECK(titleOf(b, lb, key) == "From B");
    syncWith(a, server);
    CHECK(titleOf(a, la, key) == "From B");
    CHECK(b.conflicts(lb).size() == 1);
    CHECK(a.dirtyObjects(la).empty());
    CHECK(b.dirtyObjects(lb).empty());
}

TEST_CASE("edit vs delete keeps the edit")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    auto key = jstr(a.createItem(la, Json{{"itemType", "book"}, {"title", "Base"}}), "key");
    syncWith(a, server);
    syncWith(b, server);
    auto lb = b.libraries()[0].id;

    a.eraseItems(la, {key});
    b.updateItem(lb, key, [](Json& d) { d["title"] = "Still needed"; });
    syncWith(a, server);
    syncWith(b, server);
    syncWith(a, server);
    CHECK(titleOf(a, la, key) == "Still needed");
    CHECK(titleOf(b, lb, key) == "Still needed");
}

TEST_CASE("attachment files are uploaded and downloaded")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    auto src = tmp.path / "doc.pdf";
    std::ofstream(src, std::ios::binary) << "%PDF-1.5 hello";
    auto att = a.importAttachment(la, src);
    auto key = jstr(att, "key");
    auto ra = syncWith(a, server);
    CHECK(ra.uploaded == 1);
    auto rb = syncWith(b, server);
    CHECK(rb.downloaded == 1);
    auto lb = b.libraries()[0].id;
    auto path = b.attachmentFile(lb, *b.item(lb, key));
    CHECK(readFile(path) == "%PDF-1.5 hello");

    // modify on b → uploaded → downloaded by a
    std::ofstream(path, std::ios::binary | std::ios::app) << " v2";
    auto rb2 = syncWith(b, server);
    CHECK(rb2.uploaded == 1);
    auto ra2 = syncWith(a, server);
    CHECK(ra2.downloaded == 1);
    CHECK(readFile(a.attachmentFile(la, *a.item(la, key))) == "%PDF-1.5 hello v2");
    CHECK(jstr(*a.item(la, key), "md5") == md5Hex("%PDF-1.5 hello v2"));
}

TEST_CASE("a file changed on two computers, files on demand: this one's kept as a copy, the other's fetched when opened")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    auto src = tmp.path / "doc.pdf";
    std::ofstream(src, std::ios::binary) << "%PDF-1.5 hello";
    auto key = jstr(a.importAttachment(la, src), "key");
    syncWith(a, server);
    syncWith(b, server);
    auto lb = b.libraries()[0].id;
    auto here = a.attachmentFile(la, *a.item(la, key));
    std::ofstream(b.attachmentFile(lb, *b.item(lb, key)), std::ios::binary | std::ios::app) << " from b";
    syncWith(b, server);
    std::ofstream(here, std::ios::binary | std::ios::app) << " from a";
    SyncOptions onDemand;
    onDemand.downloadFiles = false;
    auto copies = [&] {
        std::vector<Json> out;
        for (auto& d : a.allItems(la))
            if (jstr(d, "title").find("conflicted copy") != std::string::npos)
                out.push_back(d);
        return out;
    };
    auto r = SyncEngine(a, server, "fake", onDemand).syncAll();
    CHECK(r.conflicts == 1);
    REQUIRE(copies().size() == 1);
    CHECK(readFile(a.attachmentFile(la, copies()[0])) == "%PDF-1.5 hello from a");
    CHECK(server.libs.begin()->second.files.count(jstr(copies()[0], "key")) == 1);  // (sent with it)
    // the attachment itself: the other's, not here until opened
    CHECK(!fs::exists(here));
    CHECK(SyncEngine(a, server, "fake", onDemand).downloadAttachment(la, key));
    CHECK(readFile(here) == "%PDF-1.5 hello from b");
    // changed here after: sent, no conflict, no copy again
    std::ofstream(here, std::ios::binary | std::ios::app) << " and a";
    r = SyncEngine(a, server, "fake", onDemand).syncAll();
    CHECK(r.conflicts == 0);
    CHECK(r.uploaded >= 1);
    CHECK(copies().size() == 1);
}

TEST_CASE("pagination and large pushes")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    {
        Library::BatchGuard batch(a);
        sql::Transaction tx(a.db());
        for (int i = 0; i < 2600; ++i)
            a.createItem(la, Json{{"itemType", "book"}, {"title", "Book " + std::to_string(i)}});
        tx.commit();
    }
    auto ra = syncWith(a, server);
    CHECK(ra.pushed == 2600);
    auto rb = syncWith(b, server);
    CHECK(rb.pulled == 2600);
    CHECK(b.itemRows(b.libraries()[0].id).size() == 2600);
}

TEST_CASE("a first sync broken off: the next goes on where it was, and what was deleted meanwhile goes")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    {
        Library::BatchGuard batch(a);
        sql::Transaction tx(a.db());
        for (int i = 0; i < 2600; ++i)
            a.createItem(la, Json{{"itemType", "book"}, {"title", "Book " + std::to_string(i)}});
        tx.commit();
    }
    syncWith(a, server);
    server.pagesLeft = 1;
    syncWith(b, server);
    auto lb = b.libraryByUid(a.library(la)->uid)->id;
    auto came = b.allItems(lb);
    CHECK(came.size() == 1000);
    bool fromStart = false;
    SUBCASE("as it is left now") {}
    SUBCASE("as versions before 0.3.2 left it: from the start again")
    {
        b.setSyncState(lb, "fake", 0);
        fromStart = true;
    }
    a.eraseItems(la, {jstr(came[0], "key"), jstr(came[999], "key")});
    syncWith(a, server);
    auto r = syncWith(b, server);
    CHECK(r.errors.empty());
    CHECK(r.deletedLocally == 2);
    CHECK(b.allItems(lb).size() == 2598);
    CHECK(titleOf(b, lb, jstr(came[0], "key")) == "<missing>");
    CHECK(syncWith(b, server).pulled == 0);
    if (fromStart) {  // what is here is not deleted for a target that lost its data
        b.setSyncState(lb, "fake", 0);
        for (auto& [uid, l] : server.libs) {
            l.objects.clear();
            l.info.version = 0;
        }
        syncWith(b, server);
        CHECK(b.allItems(lb).size() == 2598);
        CHECK(server.libs.begin()->second.objects.size() == 2598);
    }
}

TEST_CASE("an edit kept from a deletion elsewhere stays kept when that sync is broken off")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    auto key = jstr(a.createItem(la, Json{{"itemType", "book"}, {"title", "Base"}}), "key");
    syncWith(a, server);
    syncWith(b, server);
    auto lb = b.libraryByUid(a.library(la)->uid)->id;
    a.eraseItems(la, {key});
    syncWith(a, server);
    b.updateItem(lb, key, [](Json& d) { d["title"] = "Still needed"; });
    int asked = 0;
    SyncOptions givenUp;
    givenUp.cancelled = [&] { return ++asked > 1; };  // the deletion has come, the edit is not sent
    auto before = b.library(lb)->syncVersion;
    CHECK(SyncEngine(b, server, "fake", givenUp).syncAll().cancelled);
    b.setSyncState(lb, "fake", before);  // (as if broken off a moment earlier)
    CHECK(titleOf(b, lb, key) == "Still needed");
    syncWith(b, server);
    CHECK(titleOf(b, lb, key) == "Still needed");
    syncWith(a, server);
    CHECK(titleOf(a, la, key) == "Still needed");
}

TEST_CASE("an attachment deleted elsewhere whose file is not here goes, whatever was changed of it")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    Library b(tmp.path / "b");
    auto la = a.defaultLibrary();
    std::ofstream(tmp.path / "doc.pdf", std::ios::binary) << "%PDF-1.5 hello";
    auto key = jstr(a.importAttachment(la, tmp.path / "doc.pdf"), "key");
    syncWith(a, server);
    SyncOptions onDemand;
    onDemand.downloadFiles = false;
    SyncEngine(b, server, "fake", onDemand).syncAll();
    auto lb = b.libraryByUid(a.library(la)->uid)->id;
    bool opened = false;
    SUBCASE("not opened here") {}
    SUBCASE("opened here: it is sent again")
    {
        opened = true;
        REQUIRE(SyncEngine(b, server, "fake", onDemand).downloadAttachment(lb, key));
    }
    b.updateItem(lb, key, [](Json& d) { d["title"] = "Named here"; });
    a.eraseItems(la, {key});
    syncWith(a, server);
    SyncEngine(b, server, "fake", onDemand).syncAll();
    syncWith(a, server);
    CHECK(b.conflicts(lb).size() == 1);
    CHECK(titleOf(b, lb, key) == (opened ? "Named here" : "<missing>"));
    CHECK(titleOf(a, la, key) == (opened ? "Named here" : "<missing>"));
    if (opened)
        CHECK(readFile(a.attachmentFile(la, *a.item(la, key))) == "%PDF-1.5 hello");
}

TEST_CASE("a setting taken out and set again before a sync is a change of it, no deletion")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    auto la = a.defaultLibrary();
    a.setTagColor(la, "one", "#ff0000");
    syncWith(a, server);
    a.setTagColor(la, "one", "");
    a.setTagColor(la, "two", "#00ff00");
    CHECK(a.tombstones(la).empty());
    auto r = syncWith(a, server);
    CHECK(r.conflicts == 0);
    CHECK(r.pushed == 1);
    CHECK(a.tagColors(la) == std::map<std::string, std::string>{{"two", "#00ff00"}});
}

TEST_CASE("server reset triggers re-upload")
{
    TempDir tmp;
    FakeTransport server;
    Library a(tmp.path / "a");
    auto la = a.defaultLibrary();
    a.createItem(la, Json{{"itemType", "book"}, {"title", "X"}});
    syncWith(a, server);
    server.libs.clear();  // server lost its data
    auto r = syncWith(a, server);
    CHECK(r.errors.empty());
    CHECK(r.pushed == 1);
    CHECK(server.libs.begin()->second.objects.size() == 1);
}

TEST_CASE("objects recorded twice in a sync (sent, then brought back changed) are one change each in the report")
{
    TempDir tmp;
    // another computer changing what was just pushed, before this one pulls again
    struct EditingTransport : FakeTransport {
        PushResult push(const std::string& uid, const std::vector<PushObject>& objects) override
        {
            auto r = FakeTransport::push(uid, objects);
            auto& l = libs.at(uid);
            for (auto& o : objects)
                if (auto it = l.objects.find({o.type, o.key}); it != l.objects.end() && it->second.data.is_object()) {
                    it->second.data["title"] = "Changed elsewhere";
                    it->second.version = ++l.info.version;
                }
            return r;
        }
    } server;
    Library lib(tmp.path / "data");
    auto id = lib.defaultLibrary();
    std::set<std::string> made;
    for (int i = 0; i < 300; ++i)
        made.insert(jstr(lib.createItem(id, Json{{"itemType", "book"}, {"title", "Book " + std::to_string(i)}}), "key"));
    auto report = syncWith(lib, server);
    std::map<std::string, int> times;
    std::map<std::string, std::string> action;
    for (auto& c : report.changes)
        if (made.count(c.key)) {
            ++times[c.key];
            action[c.key] = c.action;
        }
    REQUIRE(times.size() == made.size());
    for (auto& [key, n] : times) {
        CHECK(n == 1);
        CHECK(action[key] == "added");  // (made here in this sync, then changed: added)
    }
    CHECK(jstr(*lib.item(id, *made.begin()), "title") == "Changed elsewhere");
}
