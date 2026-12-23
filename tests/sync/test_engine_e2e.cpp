// End-to-end: real Library instances synchronising through the real HTTP API and
// through a local folder, using SyncEngine.

#include <doctest.h>
#include <httplib.h>

#include <fstream>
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
