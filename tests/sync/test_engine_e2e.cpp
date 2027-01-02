// End-to-end: real Library instances synchronising through the real HTTP API and
// through a local folder, using SyncEngine.

#include <doctest.h>
#include <httplib.h>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <random>
#include <set>
#include <sstream>
#include <thread>

#include "core/library.h"
#include "core/sync/engine.h"
#include "sync/http_transport.h"
#include "sync/local_transport.h"
#include "sync/server_api.h"
#include "sync/store.h"
#include "sync_test_util.h"

using namespace on;
using namespace on::sync;
using namespace on::test;

namespace {

struct Server {
    TempDir dir;
    Store store;
    httplib::Server http;
    ApiServer api;
    std::thread thread;
    std::string url;

    Server() : store(dir / "server"), api(store)
    {
        api.mount(http);
        int port = http.bind_to_any_port("127.0.0.1");
        REQUIRE(port > 0);
        thread = std::thread([this] { http.listen_after_bind(); });
        http.wait_until_ready();
        url = "http://127.0.0.1:" + std::to_string(port);
    }
    ~Server()
    {
        api.stop();
        http.stop();
        thread.join();
    }
};

SyncReport run(Library& lib, Transport& t, const std::string& target)
{
    SyncEngine engine(lib, t, target);
    auto r = engine.syncAll();
    for (auto& e : r.errors)
        MESSAGE("sync error: " << e);
    return r;
}

} // namespace

TEST_CASE("e2e: two clients through ournotesd over HTTP")
{
    Server srv;
    srv.store.createUser("alice", "secret");
    TempDir tmp;
    Library a(tmp / "a"), b(tmp / "b");

    auto la = a.defaultLibrary();
    auto item = a.createItem(la, Json{{"itemType", "journalArticle"}, {"title", "Shared paper"}});
    auto key = jstr(item, "key");
    auto pdf = tmp / "paper.pdf";
    writeBytes(pdf, "%PDF-1.4 " + pseudoRandom(300000, 7));
    auto att = a.importAttachment(la, pdf, key);
    a.createNote(la, "<p>Notes</p>", key);
    auto coll = a.createCollection(la, "Reading list");
    a.addToCollection(la, jstr(coll, "key"), {key});

    auto tokenA = HttpTransport::login(srv.url, "alice", "secret", "laptop");
    auto tokenB = HttpTransport::login(srv.url, "alice", "secret", "desktop");
    HttpTransport ta(srv.url, tokenA), tb(srv.url, tokenB);

    auto r1 = run(a, ta, "server");
    CHECK(r1.errors.empty());
    CHECK(r1.pushed == 4);  // item, attachment, note, collection
    CHECK(r1.uploaded == 1);

    auto r2 = run(b, tb, "server");
    CHECK(r2.errors.empty());
    CHECK(r2.downloaded == 1);
    auto lb = b.libraryByUid(a.library(la)->uid)->id;
    CHECK(jstr(*b.item(lb, key), "title") == "Shared paper");
    auto attB = b.item(lb, jstr(att, "key"));
    REQUIRE(attB);
    CHECK(readFile(b.attachmentFile(lb, *attB)) == readFile(pdf));
    CHECK(b.collectionItemKeys(lb, jstr(coll, "key")).count(key));

    // edits flow back; a second sync with nothing to do transfers nothing
    b.updateItem(lb, key, [](Json& d) { d["title"] = "Edited on desktop"; });
    run(b, tb, "server");
    auto r3 = run(a, ta, "server");
    CHECK(jstr(*a.item(la, key), "title") == "Edited on desktop");
    auto r4 = run(a, ta, "server");
    CHECK(r4.pulled == 0);
    CHECK(r4.pushed == 0);
    CHECK(r4.uploaded == 0);
    CHECK(r4.downloaded == 0);

    // erase propagates, including the file on the server
    a.eraseItems(la, {key});
    run(a, ta, "server");
    run(b, tb, "server");
    CHECK(!b.item(lb, key));
    CHECK(!b.item(lb, jstr(att, "key")));
    CHECK(srv.store.files(a.library(la)->uid).empty());
}

TEST_CASE("e2e: sync through a local folder")
{
    TempDir tmp;
    Library a(tmp / "a"), b(tmp / "b");
    auto la = a.defaultLibrary();
    auto key = jstr(a.createItem(la, Json{{"itemType", "book"}, {"title", "Folder sync"}}), "key");
    {
        LocalTransport t(tmp / "usb-drive" / "ournotes");
        CHECK(run(a, t, "usb").errors.empty());
    }
    {
        LocalTransport t(tmp / "usb-drive" / "ournotes");
        CHECK(run(b, t, "usb").errors.empty());
    }
    auto lb = b.libraries()[0].id;
    CHECK(jstr(*b.item(lb, key), "title") == "Folder sync");
}

TEST_CASE("e2e: switching targets re-uploads everything")
{
    Server srv;
    srv.store.createUser("u", "pw");
    TempDir tmp;
    Library a(tmp / "a");
    auto la = a.defaultLibrary();
    a.createItem(la, Json{{"itemType", "book"}, {"title", "One"}});
    {
        LocalTransport t(tmp / "folder");
        run(a, t, "folder");
    }
    HttpTransport http(srv.url, HttpTransport::login(srv.url, "u", "pw", "x"));
    auto r = run(a, http, "server");
    CHECK(r.errors.empty());
    CHECK(r.pushed == 1);
}

TEST_CASE("e2e: read on in two places at once: where one was last, and no conflict to be told of")
{
    TempDir tmp;
    auto folder = tmp / "shared";
    Library a(tmp / "a"), b(tmp / "b");
    LocalTransport ta(folder), tb(folder);
    auto la = a.defaultLibrary();
    auto paper = jstr(a.createItem(la, Json{{"itemType", "book"}, {"title", "The paper"}}), "key");
    auto pdf = jstr(a.createItem(la, Json{{"itemType", "attachment"}, {"linkMode", "imported_file"}, {"parentItem", paper}, {"title", "PDF"}}), "key");
    auto note = jstr(a.createNote(la, "<p>Of a note</p><p>more</p>", ""), "key");
    const auto page = kPagePlacePrefix + pdf, place = kNotePlacePrefix + note;
    CHECK(readingPlaceOf(page) == pdf);
    CHECK(readingPlaceOf(place) == note);
    CHECK(readingPlaceOf("tagColors").empty());
    run(a, ta, "folder");
    run(b, tb, "folder");
    auto lb = b.libraryByUid(a.library(la)->uid)->id;
    auto at = [](int block) { return Json{{"block", block}, {"words", "w" + std::to_string(block)}, {"letter", 0}}; };
    a.setSetting(la, page, 1);
    a.setSetting(la, place, at(1));
    auto sent = run(a, ta, "folder");
    REQUIRE(sent.changes.size() == 2);
    std::set<std::string> titles;
    for (auto& c : sent.changes)
        titles.insert(c.title);
    CHECK(titles == std::set<std::string>{"Of a note", "The paper"});
    run(b, tb, "folder");
    CHECK(b.setting(lb, place) == at(1));

    for (bool lastHere : {true, false}) {
        CAPTURE(lastHere);
        const int n = lastHere ? 10 : 20;
        auto read = [&](Library& lib, int64_t id, int k) {
            lib.setSetting(id, page, k);
            lib.setSetting(id, place, at(k));
            std::this_thread::sleep_for(std::chrono::milliseconds(1100));  // (their times are whole seconds)
        };
        if (lastHere) {
            read(b, lb, n + 1);
            read(a, la, n);
        } else {
            read(a, la, n + 1);
            read(b, lb, n);
        }
        CHECK(run(b, tb, "folder").conflicts == 0);
        CHECK(run(a, ta, "folder").conflicts == 0);
        run(b, tb, "folder");
        for (auto* lib : {&a, &b}) {
            const auto id = lib == &a ? la : lb;
            CHECK(lib->setting(id, page) == Json(n));
            CHECK(lib->setting(id, place) == at(n));
            CHECK(lib->conflicts(id).empty());
        }
    }
    // (another setting is told of as before)
    a.setSetting(la, "other", 1);
    b.setSetting(lb, "other", 2);
    run(b, tb, "folder");
    CHECK(run(a, ta, "folder").conflicts == 1);
}

TEST_CASE("e2e: a PDF replaced on one computer is replaced on the others, no conflict")
{
    TempDir tmp;
    auto folder = tmp / "shared";
    Library a(tmp / "a"), b(tmp / "b"), c(tmp / "c");
    LocalTransport ta(folder), tb(folder), tc(folder);
    auto la = a.defaultLibrary();
    writeBytes(tmp / "one.pdf", "%PDF first");
    writeBytes(tmp / "two.pdf", "%PDF the second");
    auto key = jstr(a.importAttachment(la, tmp / "one.pdf"), "key");
    run(a, ta, "folder");
    run(b, tb, "folder");
    auto onDemand = [&] {
        SyncOptions options;
        options.downloadFiles = false;
        SyncEngine engine(c, tc, "folder", options);
        return engine.syncAll();
    };
    onDemand();
    auto uid = a.library(la)->uid;
    auto lb = b.libraryByUid(uid)->id, lc = c.libraryByUid(uid)->id;
    auto fileOf = [&](Library& lib, int64_t id) { return lib.attachmentFile(id, *lib.item(id, key)); };
    CHECK(readFile(fileOf(b, lb)) == "%PDF first");
    SyncEngine(c, tc, "folder").downloadAttachment(lc, key);
    CHECK(readFile(fileOf(c, lc)) == "%PDF first");

    a.replaceAttachmentFile(la, key, tmp / "two.pdf");
    CHECK(run(a, ta, "folder").uploaded == 1);
    CHECK(run(b, tb, "folder").conflicts == 0);
    CHECK(jstr(*b.item(lb, key), "filename") == "two.pdf");
    CHECK(readFile(fileOf(b, lb)) == "%PDF the second");
    // under the same name
    fs::create_directories(tmp / "new");
    writeBytes(tmp / "new/two.pdf", "%PDF number three");
    a.replaceAttachmentFile(la, key, tmp / "new/two.pdf");
    CHECK(run(a, ta, "folder").uploaded == 1);
    CHECK(run(b, tb, "folder").conflicts == 0);
    CHECK(readFile(fileOf(b, lb)) == "%PDF number three");
    CHECK(b.allItems(lb).size() == 1);

    // on demand: an old copy does not stay for the new file
    SyncEngine(c, tc, "folder").downloadAttachment(lc, key);
    onDemand();
    writeBytes(tmp / "new/two.pdf", "%PDF number four, longer");
    a.replaceAttachmentFile(la, key, tmp / "new/two.pdf");
    run(a, ta, "folder");
    onDemand();
    CHECK(!c.attachmentFileExists(lc, *c.item(lc, key)));
    REQUIRE(SyncEngine(c, tc, "folder").downloadAttachment(lc, key));
    CHECK(readFile(fileOf(c, lc)) == "%PDF number four, longer");
}

TEST_CASE("e2e: a picture put on a page reaches the other computer, goes with its annotation, and comes back undone")
{
    // through a folder, and through ournotesd
    bool http = false;
    SUBCASE("folder") {}
    SUBCASE("server") { http = true; }
    TempDir tmp;
    Server server;
    std::string token;
    if (http) {
        server.store.createUser("alice", "secret");
        token = HttpTransport::login(server.url, "alice", "secret", "laptop");
    }
    Library a(tmp / "a"), b(tmp / "b");
    auto sync = [&](Library& lib) {
        std::unique_ptr<Transport> t;
        if (http)
            t = std::make_unique<HttpTransport>(server.url, token);
        else
            t = std::make_unique<LocalTransport>(tmp / "shared");
        CHECK(run(lib, *t, "target").errors.empty());
    };
    auto la = a.defaultLibrary();
    writeBytes(tmp / "one.pdf", "%PDF first");
    auto pdf = jstr(a.importAttachment(la, tmp / "one.pdf"), "key");
    auto picture = jstr(a.storeAnnotationPicture(la, pdf, "PNGBYTES", "picture.png"), "key");
    auto annotation = a.createItem(la, Json{{"itemType", "annotation"},
                                            {"annotationType", "image"},
                                            {"parentItem", pdf},
                                            {"annotationPicture", picture},
                                            {"annotationPosition", {{"pageIndex", 0}, {"rects", {{1, 1, 9, 9}}}}}});
    sync(a);
    sync(b);
    auto lb = b.libraryByUid(a.library(la)->uid)->id;
    auto shown = [&] {
        auto drawn = b.annotationsToDraw(lb, pdf);
        return drawn.size() == 1 ? readFile(u8path(jstr(drawn[0], "annotationPictureFile", "none"))) : std::string("none");
    };
    CHECK(shown() == "PNGBYTES");

    // deleted here, and synced: gone there, its file too
    a.eraseItems(la, {jstr(annotation, "key")});
    sync(a);
    sync(b);
    CHECK(b.annotations(lb, pdf).empty());
    CHECK(!b.item(lb, picture));
    CHECK(b.item(lb, pdf));

    // the deletion undone after that sync: the file is sent again
    a.storeAnnotationPicture(la, pdf, "PNGBYTES", "picture.png", picture);
    a.createItem(la, annotation);
    sync(a);
    sync(b);
    CHECK(shown() == "PNGBYTES");
}

namespace {

// Something happens between two requests of a sync
class Between : public Transport {
public:
    explicit Between(Transport& to) : to_(to) {}
    std::function<void()> beforePush, afterPush, afterUpload, beforeDownload;  // each once
    bool loseAnswer = false;  // the next push gets there, and its answer does not come back
    Json info() override { return to_.info(); }
    std::vector<RemoteLibrary> libraries() override { return to_.libraries(); }
    RemoteLibrary ensureLibrary(const std::string& uid, const std::string& name, const std::string& type) override
    {
        return to_.ensureLibrary(uid, name, type);
    }
    void deleteLibrary(const std::string& uid) override { to_.deleteLibrary(uid); }
    ChangesPage changes(const std::string& uid, int64_t since, const std::string& cursor, int limit) override
    {
        return to_.changes(uid, since, cursor, limit);
    }
    PushResult push(const std::string& uid, const std::vector<PushObject>& objects) override
    {
        once(beforePush);
        auto answer = to_.push(uid, objects);
        once(afterPush);
        if (std::exchange(loseAnswer, false))
            throw SyncError("connection lost", 0);
        return answer;
    }
    std::vector<FileInfo> files(const std::string& uid) override { return to_.files(uid); }
    FileInfo download(const std::string& uid, const std::string& key, const fs::path& dest,
                      const ProgressFn& progress) override
    {
        once(beforeDownload);
        return to_.download(uid, key, dest, progress);
    }
    FileInfo upload(const std::string& uid, const std::string& key, const fs::path& src, const FileInfo& meta,
                    const ProgressFn& progress) override
    {
        auto info = to_.upload(uid, key, src, meta, progress);
        once(afterUpload);
        return info;
    }

private:
    static void once(std::function<void()>& what)
    {
        if (auto now = std::exchange(what, {}))
            now();
    }
    Transport& to_;
};

// Two computers and the folder they sync with; each has the program's library and the sync's.
struct Pair {
    TempDir tmp;
    struct Computer {
        Library lib, under;
        LocalTransport folder;
        Between way;
        int64_t id = 0;
        Computer(const fs::path& dir, const fs::path& shared) : lib(dir), under(dir), folder(shared), way(folder) {}
        SyncReport sync()
        {
            SyncEngine engine(under, way, "folder");
            return engine.syncAll();
        }
        std::string text(const std::string& key)
        {
            auto i = lib.item(id, key);
            return !i ? "gone" : jstr(*i, "itemType") == "note" ? jstr(*i, "note") : jstr(*i, "title");
        }
        std::string file(const std::string& key)
        {
            auto i = lib.item(id, key);
            return i && lib.attachmentFileExists(id, *i) ? readFile(lib.attachmentFile(id, *i)) : "none";
        }
    };
    std::unique_ptr<Computer> a, b;
    std::string uid;
    Pair()
    {
        a = std::make_unique<Computer>(tmp / "a", tmp / "shared");
        a->id = a->lib.defaultLibrary();
        uid = a->lib.library(a->id)->uid;
        a->sync();
        b = std::make_unique<Computer>(tmp / "b", tmp / "shared");
        b->sync();
        b->id = b->lib.libraryByUid(uid)->id;
    }
    void settle()
    {
        for (int i = 0; i < 3; ++i) {
            CHECK(a->sync().errors.empty());
            CHECK(b->sync().errors.empty());
        }
    }
    std::string note(const std::string& text)
    {
        return jstr(a->lib.createItem(a->id, Json{{"itemType", "note"}, {"note", text}}), "key");
    }
    // A PDF both have
    std::string pdf()
    {
        writeBytes(tmp / "p.pdf", "%PDF first");
        auto key = jstr(a->lib.importAttachment(a->id, tmp / "p.pdf", "", false, "paper"), "key");
        settle();
        REQUIRE(b->file(key) == "%PDF first");
        return key;
    }
};

} // namespace

TEST_CASE("e2e: what is deleted while it is on its way, or after an answer was lost, stays deleted")
{
    for (bool edited : {false, true})
        for (bool lost : {false, true}) {
            CAPTURE(edited);
            CAPTURE(lost);
            Pair w;
            auto key = w.note("one");
            auto collection = jstr(w.a->lib.createCollection(w.a->id, "C"), "key");
            if (edited) {
                w.settle();
                w.a->lib.updateItem(w.a->id, key, [](Json& d) { d["note"] = "two"; });
                auto c = *w.a->lib.collection(w.a->id, collection);
                c["name"] = "D";
                w.a->lib.saveCollection(w.a->id, c);
            }
            auto erase = [&] {
                w.a->lib.eraseItems(w.a->id, {key});
                w.a->lib.deleteCollection(w.a->id, collection);
            };
            if (lost) {
                w.a->way.loseAnswer = true;
                w.a->sync();
                erase();
            } else {
                w.a->way.afterPush = erase;
            }
            w.settle();
            CHECK(w.a->text(key) == "gone");
            CHECK(w.b->text(key) == "gone");
            CHECK(w.a->lib.collections(w.a->id).empty());
            CHECK(w.b->lib.collections(w.b->id).empty());
            CHECK(w.a->lib.conflicts(w.a->id).empty());
            CHECK(w.a->lib.tombstones(w.a->id).empty());
        }
    // of many batches one of the last, while the first is sent
    Pair w;
    std::vector<std::string> keys;
    {
        sql::Transaction tx(w.a->lib.db());
        for (int i = 0; i < 600; ++i)
            keys.push_back(jstr(w.a->lib.createItem(w.a->id, Json{{"itemType", "note"}, {"note", "n" + std::to_string(i)}}), "key"));
        tx.commit();
    }
    std::sort(keys.begin(), keys.end());
    w.a->way.beforePush = [&] { w.a->lib.eraseItems(w.a->id, {keys.front(), keys.back()}); };
    w.settle();
    for (auto* c : {w.a.get(), w.b.get()}) {
        CHECK(c->text(keys.front()) == "gone");
        CHECK(c->text(keys.back()) == "gone");
        CHECK(c->lib.allItems(c->id).size() == 598);
    }
}

TEST_CASE("e2e: files replaced, renamed and changed on two computers at once: none is lost")
{
    SUBCASE("both replace the PDF, by files of other names")
    {
        Pair w;
        auto key = w.pdf();
        writeBytes(w.tmp / "mine.pdf", "%PDF mine");
        writeBytes(w.tmp / "theirs.pdf", "%PDF theirs");
        w.a->lib.replaceAttachmentFile(w.a->id, key, w.tmp / "mine.pdf");
        w.b->lib.replaceAttachmentFile(w.b->id, key, w.tmp / "theirs.pdf");
        w.b->sync();
        w.settle();
        for (auto* c : {w.a.get(), w.b.get()}) {
            std::set<std::string> files;
            for (auto& i : c->lib.allItems(c->id, true))
                files.insert(c->file(jstr(i, "key")));
            CHECK(files == std::set<std::string>{"%PDF mine", "%PDF theirs"});
        }
    }
    SUBCASE("changed by another program here, renamed there")
    {
        Pair w;
        auto key = w.pdf();
        writeBytes(w.a->lib.attachmentFile(w.a->id, *w.a->lib.item(w.a->id, key)), "%PDF first, with marks");
        auto file = w.b->lib.attachmentFile(w.b->id, *w.b->lib.item(w.b->id, key));
        fs::rename(file, file.parent_path() / "Author - 2020.pdf");
        w.b->lib.updateItem(w.b->id, key, [](Json& d) { d["filename"] = "Author - 2020.pdf"; });
        w.b->sync();
        w.settle();
        for (auto* c : {w.a.get(), w.b.get()}) {
            CHECK(c->file(key) == "%PDF first, with marks");
            CHECK(jstr(*c->lib.item(c->id, key), "filename") == "Author - 2020.pdf");
        }
    }
    SUBCASE("changed here while the newer one is fetched")
    {
        Pair w;
        auto key = w.pdf();
        auto path = [&](Pair::Computer& c) { return c.lib.attachmentFile(c.id, *c.lib.item(c.id, key)); };
        writeBytes(path(*w.b), "%PDF of b");
        w.b->sync();
        w.a->way.beforeDownload = [&] { writeBytes(path(*w.a), "%PDF of a, by another program"); };
        w.a->sync();
        w.settle();
        std::set<std::string> files;
        for (auto& i : w.b->lib.allItems(w.b->id, true))
            files.insert(w.b->file(jstr(i, "key")));
        CHECK(files == std::set<std::string>{"%PDF of a, by another program", "%PDF of b"});
        // (nothing half fetched is left beside them)
        for (auto& e : fs::directory_iterator(path(*w.a).parent_path()))
            CHECK(e.path().extension() != ".incoming");
    }
    SUBCASE("sent before its item: the others take the bytes, and the item as it comes")
    {
        Pair w;
        auto key = w.pdf();
        writeBytes(w.tmp / "v2.pdf", "%PDF second");
        w.a->lib.replaceAttachmentFile(w.a->id, key, w.tmp / "v2.pdf", "paper, second version");
        w.a->way.beforePush = [&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(1100));  // (a time later by its second)
            w.b->sync();
            w.b->sync();
        };
        w.a->sync();
        w.settle();
        for (auto* c : {w.a.get(), w.b.get()}) {
            CHECK(c->file(key) == "%PDF second");
            CHECK(c->text(key) == "paper, second version");
            CHECK(jstr(*c->lib.item(c->id, key), "md5") == md5Hex("%PDF second"));
        }
        CHECK(w.a->lib.conflicts(w.a->id).empty());
    }
    SUBCASE("deleted while its file is sent: the file does not stay on the server")
    {
        Pair w;
        writeBytes(w.tmp / "p.pdf", "%PDF first");
        auto key = jstr(w.a->lib.importAttachment(w.a->id, w.tmp / "p.pdf", "", false, "paper"), "key");
        w.a->way.afterUpload = [&] { w.a->lib.eraseItems(w.a->id, {key}); };
        w.settle();
        CHECK(w.a->folder.files(w.uid).empty());
        CHECK(w.b->text(key) == "gone");
    }
}

TEST_CASE("e2e: a mark on a PDF that was deleted elsewhere meanwhile is kept, with the PDF")
{
    Pair w;
    auto key = w.pdf();
    auto mark = jstr(w.b->lib.createItem(w.b->id, Json{{"itemType", "annotation"}, {"annotationType", "highlight"},
                                                        {"parentItem", key}, {"annotationComment", "a thought"}}), "key");
    w.a->lib.eraseItems(w.a->id, {key});
    w.a->sync();
    w.settle();
    for (auto* c : {w.a.get(), w.b.get()}) {
        CHECK(c->file(key) == "%PDF first");
        REQUIRE(c->lib.item(c->id, mark));
        CHECK(jstr(*c->lib.item(c->id, mark), "annotationComment") == "a thought");
    }
}

TEST_CASE("e2e: one file that cannot be read does not keep the rest from being synced")
{
    Pair w;
    auto key = w.pdf();
    auto file = w.a->lib.attachmentFile(w.a->id, *w.a->lib.item(w.a->id, key));
    writeBytes(file, "%PDF changed");
    std::error_code ec;
    fs::permissions(file, fs::perms::none, ec);
    if (std::ifstream(file).good())  // (root, or a system without such rights)
        return;
    auto note = w.note("goes there all the same");
    auto r = w.a->sync();
    CHECK(r.errors.size() == 1);
    w.b->sync();
    CHECK(w.b->text(note) == "goes there all the same");
    fs::permissions(file, fs::perms::owner_all, ec);
    w.settle();
    CHECK(w.b->file(key) == "%PDF changed");
}

TEST_CASE("e2e: an entry of a kind this version does not know is left aside, and comes once it is known")
{
    Pair w;
    auto note = w.note("known");
    w.a->sync();
    w.a->folder.push(w.uid, {put("item", "ABCD2345", 0, Json{{"key", "ABCD2345"}, {"itemType", "holotape"}, {"title", "x"}})});
    auto r = w.b->sync();
    REQUIRE(r.errors.size() == 1);
    CHECK(r.errors[0].find("holotape") != std::string::npos);
    CHECK(w.b->text(note) == "known");
    CHECK_FALSE(w.b->lib.item(w.b->id, "ABCD2345"));
    CHECK(w.b->sync().errors.empty());  // (said once)
    // it is there still, and comes when the version that knows it asks for all again
    auto aside = "unknown kinds " + std::to_string(w.b->id);
    CHECK(w.b->lib.note(aside) == "holotape,");
    w.b->lib.setNote(aside, "book,");
    r = w.b->sync();
    CHECK(r.errors.size() == 1);
    CHECK(w.b->lib.note(aside) == "holotape,");
}

namespace {

// A target on a bad connection: now and then a request fails, before it got there or, worse,
// after (its answer lost).
class Shaky : public Transport {
public:
    Shaky(Transport& to, std::function<int()> roll) : to_(to), roll_(std::move(roll)) {}
    bool bad = false;
    std::function<void()> meanwhile;  // another computer's sync, between two requests of this one
    Json info() override { return to_.info(); }
    std::vector<RemoteLibrary> libraries() override { return over([&] { return to_.libraries(); }); }
    RemoteLibrary ensureLibrary(const std::string& uid, const std::string& name, const std::string& type) override
    {
        return over([&] { return to_.ensureLibrary(uid, name, type); });
    }
    void deleteLibrary(const std::string& uid) override { to_.deleteLibrary(uid); }
    ChangesPage changes(const std::string& uid, int64_t since, const std::string& cursor, int) override
    {
        return over([&] { return to_.changes(uid, since, cursor, 7); });  // (many small pages)
    }
    PushResult push(const std::string& uid, const std::vector<PushObject>& objects) override
    {
        return over([&] { return to_.push(uid, objects); });
    }
    std::vector<FileInfo> files(const std::string& uid) override { return over([&] { return to_.files(uid); }); }
    FileInfo download(const std::string& uid, const std::string& key, const fs::path& dest,
                      const ProgressFn& progress) override
    {
        return over([&] { return to_.download(uid, key, dest, progress); });
    }
    FileInfo upload(const std::string& uid, const std::string& key, const fs::path& src, const FileInfo& meta,
                    const ProgressFn& progress) override
    {
        return over([&] { return to_.upload(uid, key, src, meta, progress); });
    }

private:
    template <typename F>
    auto over(F ask) -> decltype(ask())
    {
        if (meanwhile)
            meanwhile();
        int fate = bad ? roll_() : 99;
        if (fate < 8)
            throw SyncError("no connection", 0);
        auto answer = ask();
        if (fate < 16)
            throw SyncError("connection lost", 0);
        return answer;
    }

    Transport& to_;
    std::function<int()> roll_;
};

} // namespace

// Three computers at random: things made, changed, moved, put in the trash and deleted on
// each, synced now and then, over a bad connection or given up half way for every other seed. At the end all have the same, and what was written anywhere is
// there, was replaced or deleted by someone who saw it, or is among the conflicts kept.
// OURNOTES_SYNC_SEEDS=from-to for others than the few of every run.
TEST_CASE("e2e: three computers at random end with the same, nothing lost unseen")
{
    int from = 1, to = 6, steps = 260;
    if (auto* seeds = std::getenv("OURNOTES_SYNC_SEEDS"))
        std::sscanf(seeds, "%d-%d", &from, &to);
    for (int seed = from; seed <= to; ++seed) {
        CAPTURE(seed);
        std::mt19937 rng((unsigned)seed);
        auto dice = [&](int n) { return (int)(rng() % (unsigned)n); };
        TempDir tmp;
        struct Device {
            std::unique_ptr<Library> lib;
            std::unique_ptr<Library> under;  // the sync's own, as in the app
            std::unique_ptr<LocalTransport> transport;
            std::unique_ptr<Shaky> shaky;
            int64_t id = 0;
            bool onDemand = false;
        };
        std::vector<Device> devices(3);
        std::string uid;
        std::ostringstream story;
        std::vector<std::string> errors;
        std::vector<size_t> syncing;
        std::function<SyncReport(size_t)> sync = [&](size_t n) {
            syncing.push_back(n);
            auto& d = devices[n];
            SyncOptions options;
            options.downloadFiles = !d.onDemand;
            int asked = 0, patience = d.shaky->bad && dice(3) == 0 ? dice(12) : 1000000;
            options.cancelled = [&] { return ++asked > patience; };
            SyncEngine engine(*d.under, *d.shaky, "folder", options);
            SyncReport r;
            try {
                r = engine.syncAll();
            } catch (const SyncError& e) {
                r.errors.push_back(e.what());
            }
            if (d.shaky->bad)
                r.errors.clear();
            for (auto& e : r.errors)
                errors.push_back(std::to_string(n) + ": " + e);
            syncing.pop_back();
            story << n << (syncing.empty() ? "" : " meanwhile") << " sync: " << r.summary() << "\n";
            for (auto& i : d.lib->allItems(d.lib->defaultLibrary(), true))
                if (jstr(i, "itemType") == "attachment")
                    story << "    file " << jstr(i, "key") << (d.lib->attachmentFileExists(d.id, i) ? " here" : " not here")
                          << "\n";
            for (auto& f : d.transport->files(uid))
                story << "    file " << f.key << " there\n";
            for (auto& c : r.changes)
                story << "    " << (c.incoming ? "< " : "> ") << c.action << " " << c.type << " " << c.key << " " << c.title << "\n";
            return r;
        };
        for (size_t n = 0; n < devices.size(); ++n) {
            devices[n].lib = std::make_unique<Library>(tmp / std::to_string(n));
            devices[n].under = std::make_unique<Library>(tmp / std::to_string(n));
            devices[n].transport = std::make_unique<LocalTransport>(tmp / "shared");
            devices[n].shaky = std::make_unique<Shaky>(*devices[n].transport, [&] { return dice(100); });
            devices[n].onDemand = n == 2;
            if (n == 0) {
                devices[0].id = devices[0].lib->defaultLibrary();
                uid = devices[0].lib->library(devices[0].id)->uid;
            }
            sync(n);
            devices[n].id = devices[n].lib->libraryByUid(uid)->id;
        }
        // what was written: each text is written once, by one, and gone when someone who had it
        // wrote another over it or deleted it
        std::set<std::string> seenOff, erased;
        // who changed a thing (or one under it), and who deleted it: what only they had touched
        // who deleted it does not come back
        std::map<std::string, std::set<size_t>> changedBy, erasedBy;
        int written = 0;
        auto fresh = [&] { return "text" + std::to_string(++written) + "."; };
        auto textOf = [](const Json& d) {
            auto t = jstr(d, "itemType");
            return t == "note" ? jstr(d, "note") : t == "annotation" ? jstr(d, "annotationComment") : jstr(d, "title");
        };
        auto pick = [&](Device& d, const std::function<bool(const Json&)>& want) {
            std::vector<Json> all;
            for (auto& i : d.lib->allItems(d.id, true))
                if (want(i))
                    all.push_back(i);
            return all.empty() ? Json() : all[(size_t)dice((int)all.size())];
        };
        auto regular = [](const Json& d) {
            auto t = jstr(d, "itemType");
            return t != "note" && t != "attachment" && t != "annotation";
        };
        auto touched = [&](size_t n, std::string key) {
            for (int up = 0; up < 5 && !key.empty(); ++up) {
                changedBy[key].insert(n);
                auto i = devices[n].lib->item(devices[n].id, key);
                key = i ? jstr(*i, "parentItem") : std::string();
            }
        };
        auto gone = [&](size_t n, Device& d, const std::string& key) {  // and all under it
            std::function<void(const std::string&)> walk = [&](const std::string& k) {
                erased.insert(k);
                erasedBy[k].insert(n);
                if (auto i = d.lib->item(d.id, k))
                    seenOff.insert(textOf(*i));
                for (auto& c : d.lib->children(d.id, k))
                    walk(jstr(c, "key"));
            };
            walk(key);
        };
        // (what each step does, for when it fails)
        size_t now = 0;
        for (size_t n = 0; n < devices.size(); ++n)
            devices[n].lib->subscribe([&, n](const ChangeEvent& e) {
                if (n == now)
                    for (auto& k : e.keys)
                        story << "    " << n << " " << e.action << " " << e.type << " " << k << "\n";
            });
        int step = 0;
        auto act = [&](size_t n, int what) {
            auto& d = devices[n];
            auto& lib = *d.lib;
            auto any = [&](const std::function<bool(const Json&)>& want) { return pick(d, want); };
            now = what < 18 ? n : devices.size();
            story << step << " " << n << " " << what << (syncing.empty() ? "" : " in a sync") << "\n";
            if (what < 2) {
                touched(n, jstr(lib.createItem(d.id, Json{{"itemType", dice(2) ? "book" : "journalArticle"}, {"title", fresh()}}), "key"));
            } else if (what < 4) {
                auto parent = any(regular);
                touched(n, jstr(lib.createNote(d.id, fresh(), parent.is_null() || dice(4) == 0 ? "" : jstr(parent, "key")), "key"));
            } else if (what == 4) {
                writeBytes(tmp / "new.pdf", "%PDF new " + std::to_string(step));
                auto parent = any(regular);
                touched(n, jstr(lib.importAttachment(d.id, tmp / "new.pdf", parent.is_null() ? "" : jstr(parent, "key"), false, fresh()), "key"));
            } else if (what == 5) {
                auto pdf = any([](const Json& i) { return jstr(i, "itemType") == "attachment"; });
                if (!pdf.is_null())
                    touched(n, jstr(lib.createItem(d.id, Json{{"itemType", "annotation"}, {"annotationType", "highlight"},
                                              {"parentItem", jstr(pdf, "key")}, {"annotationComment", fresh()}}), "key"));
            } else if (what < 10) {
                auto item = any([](const Json&) { return true; });
                if (!item.is_null()) {
                    seenOff.insert(textOf(item));
                    touched(n, jstr(item, "key"));
                    auto text = fresh();
                    lib.updateItem(d.id, jstr(item, "key"), [&](Json& i) {
                        auto t = jstr(i, "itemType");
                        i[t == "note" ? "note" : t == "annotation" ? "annotationComment" : "title"] = text;
                    });
                }
            } else if (what == 10) {
                auto item = any([](const Json&) { return true; });
                if (!item.is_null()) {
                    gone(n, d, jstr(item, "key"));
                    lib.eraseItems(d.id, {jstr(item, "key")});
                }
            } else if (what == 11) {
                auto item = any([](const Json& i) { return jstr(i, "itemType") != "annotation"; });
                if (!item.is_null())
                    touched(n, jstr(item, "key")), lib.trashItems(d.id, {jstr(item, "key")}, dice(3) > 0);
            } else if (what == 12) {
                auto colls = lib.collections(d.id);
                lib.createCollection(d.id, "c" + std::to_string(step),
                                     colls.empty() || dice(2) ? "" : jstr(colls[(size_t)dice((int)colls.size())], "key"));
            } else if (what == 13) {
                auto colls = lib.collections(d.id);
                auto item = any(regular);
                if (!colls.empty() && !item.is_null()) {
                    touched(n, jstr(item, "key"));
                    auto key = jstr(colls[(size_t)dice((int)colls.size())], "key");
                    if (dice(3))
                        lib.addToCollection(d.id, key, {jstr(item, "key")});
                    else
                        lib.removeFromCollection(d.id, key, {jstr(item, "key")});
                }
            } else if (what == 14) {
                auto colls = lib.collections(d.id);
                if (!colls.empty() && dice(2)) {
                    auto key = jstr(colls[(size_t)dice((int)colls.size())], "key");
                    for (auto& i : lib.collectionItemKeys(d.id, key, true))
                        touched(n, i);  // (taken out of it, or of one in it: changed)
                    lib.deleteCollection(d.id, key);
                }
            } else if (what == 15) {
                auto item = any([](const Json& i) { return jstr(i, "itemType") != "annotation"; });
                if (!item.is_null())
                    touched(n, jstr(item, "key")), lib.addTag(d.id, {jstr(item, "key")}, "tag" + std::to_string(dice(4)));
                lib.setTagColor(d.id, "tag" + std::to_string(dice(4)), dice(3) ? "#ff0000" : "");
            } else if (what == 16) {
                auto child = any([](const Json& i) { return jstr(i, "itemType") == "note"; });
                auto parent = any(regular);
                if (!child.is_null()) {
                    lib.moveToParent(d.id, {jstr(child, "key")}, parent.is_null() || !dice(3) ? "" : jstr(parent, "key"));
                    touched(n, jstr(child, "key"));
                }
            } else if (what == 17) {
                auto pdf = any([](const Json& i) { return jstr(i, "itemType") == "attachment"; });
                if (!pdf.is_null() && lib.attachmentFileExists(d.id, pdf)) {
                    // (of the same name now and then, else of another)
                    auto file = tmp / ("other" + std::to_string(dice(4)) + ".pdf");
                    writeBytes(file, "%PDF other " + std::to_string(++written));
                    seenOff.insert("text" + std::to_string(written) + ".");
                    touched(n, jstr(pdf, "key"));
                    lib.replaceAttachmentFile(d.id, jstr(pdf, "key"), file);
                }
            } else if (syncing.empty()) {
                sync(n);
            }
        };
        for (auto& d : devices)
            d.shaky->bad = seed % 2 == 0;
        for (size_t n = 0; n < devices.size(); ++n)
            if (seed % 3 == 0 || seed % 5 < 2)
                devices[n].shaky->meanwhile = [&, n] {
                    size_t other = (n + 1 + (size_t)dice(2)) % 3;
                    if (seed % 3 == 0 && dice(12) == 0 && std::find(syncing.begin(), syncing.end(), other) == syncing.end())
                        sync(other);
                    if (seed % 5 < 2 && dice(5) == 0)  // the one whose computer it is goes on working
                        act(n, dice(18));
                };
        for (; step < steps; ++step)
            act((size_t)dice(3), dice(20));
        // each once more, until there is nothing left to tell
        now = devices.size();
        for (auto& d : devices)
            d.shaky->bad = false, d.shaky->meanwhile = {};
        for (int round = 0; round < 4; ++round)
            for (size_t n = 0; n < devices.size(); ++n)
                sync(n);
        INFO(story.str());
        for (size_t n = 0; n < devices.size(); ++n) {
            auto r = sync(n);
            CHECK(r.pulled + r.pushed + r.uploaded + r.downloaded + r.deletedLocally + r.conflicts == 0);
            CHECK(devices[n].lib->dirtyObjects(devices[n].id).empty());
            for (auto& t : devices[n].lib->tombstones(devices[n].id)) {
                INFO(t.type << " " << t.key << " " << t.version);
                CHECK(t.key.empty());
            }
        }
        CHECK(errors == std::vector<std::string>{});
        auto contents = [&](Device& d) {
            std::map<std::string, std::string> all;
            for (auto& i : d.lib->allItems(d.id, true))
                all["item " + jstr(i, "key")] = i.dump();
            for (auto& c : d.lib->collections(d.id))
                all["collection " + jstr(c, "key")] = c.dump();
            all["colours"] = Json(d.lib->tagColors(d.id)).dump();
            return all;
        };
        auto first = contents(devices[0]);
        CHECK(first == contents(devices[1]));
        CHECK(first == contents(devices[2]));
        std::string kept;
        std::set<std::string> keys;
        for (auto& [key, data] : first)
            kept += data;
        for (auto& d : devices)
            for (auto& c : d.lib->conflicts(d.id))
                kept += c.local.dump() + c.remote.dump();
        for (int i = 1; i <= written; ++i) {
            auto text = "text" + std::to_string(i) + ".";
            INFO(text << " of seed " << seed << " is nowhere");
            CHECK((kept.find(text) != std::string::npos || seenOff.count(text)));
        }
        for (auto& [key, who] : erasedBy) {
            if (!devices[0].lib->item(devices[0].id, key))
                continue;
            auto changed = changedBy[key];
            std::function<void(const std::string&)> below = [&](const std::string& k) {
                for (auto& c : devices[0].lib->children(devices[0].id, k)) {
                    changed.insert(changedBy[jstr(c, "key")].begin(), changedBy[jstr(c, "key")].end());
                    below(jstr(c, "key"));
                }
            };
            below(key);
            bool byAnother = false;
            for (auto n : who)
                byAnother = byAnother || changed.size() > changed.count(n);
            INFO(key << " of seed " << seed << " was deleted, and is back");
            CHECK(byAnother);
        }
        // the files: the same bytes everywhere they are
        for (auto& i : devices[0].lib->allItems(devices[0].id, true))
            if (jstr(i, "itemType") == "attachment") {
                auto file = [&](Device& d) { return readFile(d.lib->attachmentFile(d.id, i)); };
                CAPTURE(i.dump());
                // (one deleted here and changed there may stay without its file, nowhere by then)
                if (erased.count(jstr(i, "key")) && !devices[0].lib->attachmentFileExists(devices[0].id, i) &&
                    !devices[1].lib->attachmentFileExists(devices[1].id, i) &&
                    !devices[2].lib->attachmentFileExists(devices[2].id, i))
                    continue;
                REQUIRE(devices[0].lib->attachmentFileExists(devices[0].id, i));
                REQUIRE(devices[1].lib->attachmentFileExists(devices[1].id, i));
                CHECK(file(devices[0]) == file(devices[1]));
                if (devices[2].lib->attachmentFileExists(devices[2].id, i))
                    CHECK(file(devices[0]) == file(devices[2]));
            }
    }
}

TEST_CASE("e2e: what is under something deleted, and answers that were lost")
{
    SUBCASE("a mark put on a PDF here deleted, the deletion not sent yet: the PDF is back for it")
    {
        Pair w;
        auto paper = jstr(w.a->lib.createItem(w.a->id, Json{{"itemType", "book"}, {"title", "paper"}}), "key");
        writeBytes(w.tmp / "p.pdf", "%PDF first");
        auto pdf = jstr(w.a->lib.importAttachment(w.a->id, w.tmp / "p.pdf", paper, false, "its PDF"), "key");
        w.settle();
        auto mark = jstr(w.b->lib.createItem(w.b->id, Json{{"itemType", "annotation"},
                                                          {"annotationType", "highlight"},
                                                          {"parentItem", pdf},
                                                          {"annotationComment", "worth it"}}),
                         "key");
        w.b->sync();
        w.a->lib.eraseItems(w.a->id, {paper});
        w.settle();
        for (auto* c : {w.a.get(), w.b.get()}) {
            CHECK(c->text(paper) == "paper");
            CHECK(c->text(pdf) == "its PDF");
            CHECK(c->file(pdf) == "%PDF first");
            REQUIRE(c->lib.item(c->id, mark));
        }
        CHECK(!w.a->lib.conflicts(w.a->id).empty());  // (told of)
    }
    SUBCASE("new here, its answer lost, deleted there: gone, not made again")
    {
        Pair w;
        w.note("<p>another</p>");  // (not the very first sync: with nothing fetched yet, no deletion is told of)
        w.settle();
        auto key = w.note("<p>short lived</p>");
        w.a->way.loseAnswer = true;
        w.a->sync();
        w.b->sync();
        REQUIRE(w.b->text(key) != "gone");
        w.b->lib.eraseItems(w.b->id, {key});
        w.b->sync();
        w.settle();
        CHECK(w.a->text(key) == "gone");
        CHECK(w.b->text(key) == "gone");
        CHECK(w.a->lib.conflicts(w.a->id).empty());
    }
    SUBCASE("with a note under it whose answer was lost too")
    {
        Pair w;
        auto book = jstr(w.a->lib.createItem(w.a->id, Json{{"itemType", "book"}, {"title", "book"}}), "key");
        w.settle();
        auto note = jstr(w.a->lib.createNote(w.a->id, "<p>under it</p>", book), "key");
        w.a->way.loseAnswer = true;
        w.a->sync();
        w.b->sync();
        w.b->lib.eraseItems(w.b->id, {book});
        w.b->sync();
        w.settle();
        for (auto* c : {w.a.get(), w.b.get()}) {
            CHECK(c->text(book) == "gone");
            CHECK(c->text(note) == "gone");
        }
        CHECK(w.a->lib.conflicts(w.a->id).empty());
    }
    SUBCASE("a file sent, the answer lost, and changed again: no conflict with oneself")
    {
        Pair w;
        auto key = w.pdf();
        auto path = w.a->lib.attachmentFile(w.a->id, *w.a->lib.item(w.a->id, key));
        writeBytes(path, "%PDF second");
        w.a->way.afterUpload = [] { throw SyncError("connection lost", 0); };
        w.a->sync();
        writeBytes(path, "%PDF third");
        w.settle();
        CHECK(w.a->file(key) == "%PDF third");
        CHECK(w.b->file(key) == "%PDF third");
        CHECK(w.a->lib.allItems(w.a->id, true).size() == 1);  // (no copy)
        CHECK(w.a->lib.conflicts(w.a->id).empty());
    }
    SUBCASE("opened, so fetched, and written in while the sync fetches it")
    {
        Pair w;
        writeBytes(w.tmp / "p.pdf", "%PDF first");
        auto key = jstr(w.a->lib.importAttachment(w.a->id, w.tmp / "p.pdf", "", false, "paper"), "key");
        w.a->sync();
        w.b->way.beforeDownload = [&] {
            auto path = w.b->lib.attachmentFile(w.b->id, *w.b->lib.item(w.b->id, key));
            fs::create_directories(path.parent_path());
            writeBytes(path, "%PDF first, and mine");
        };
        w.b->sync();
        w.settle();
        std::set<std::string> files;
        for (auto& i : w.a->lib.allItems(w.a->id, true))
            files.insert(w.a->file(jstr(i, "key")));
        CHECK(files.count("%PDF first, and mine") == 1);
    }
}

TEST_CASE("e2e: files that the server refuses do not hold up the others")
{
    class Refuses : public LocalTransport {
    public:
        using LocalTransport::LocalTransport;
        FileInfo upload(const std::string& uid, const std::string& key, const fs::path& src, const FileInfo& meta,
                        const ProgressFn& progress) override
        {
            if (fs::file_size(src) > 100)
                throw SyncError("Payload Too Large", 413);
            return LocalTransport::upload(uid, key, src, meta, progress);
        }
    };
    TempDir tmp;
    Library lib(tmp / "a");
    auto id = lib.defaultLibrary();
    for (int i = 0; i < 60; ++i) {
        bool large = i < 30;
        writeBytes(tmp / "p.pdf", "%PDF " + std::to_string(i) + (large ? std::string(200, 'x') : ""));
        lib.importAttachment(id, tmp / "p.pdf", "", false, (large ? "large " : "small ") + std::to_string(i));
    }
    Refuses folder(tmp / "shared");
    SyncEngine engine(lib, folder, "folder");
    auto report = engine.syncAll();
    CHECK(report.uploaded == 30);
    CHECK(report.errors.size() == 21);  // the first twenty by their names, then how many more
    CHECK(report.errors.back().find("10 more") != std::string::npos);
}
