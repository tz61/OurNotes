#include <doctest.h>

#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#include <httplib.h>

#ifndef _WIN32
#include <arpa/inet.h>
#include <csignal>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

#ifdef ON_TESTS_FORMATS
#include "formats/metadata.h"
#endif
#include "ournotes/version.h"
#include "core/config.h"
#include "core/sqlite.h"
#include "sync/change_watcher.h"
#include "sync/http_transport.h"
#include "sync/server_api.h"
#include "sync/google_access.h"
#include "sync/google_service.h"
#include "sync_test_util.h"

using namespace on;
using namespace on::sync;
using namespace on::test;

namespace {

#ifdef CPPHTTPLIB_SSL_ENABLED
// Self-signed, valid until 2126, for CN=localhost / IP 127.0.0.1.
const char kTestCert[] = R"(-----BEGIN CERTIFICATE-----
MIIBmjCCAUGgAwIBAgIUbQ+EqKIXNAMIpPTnAyrYd4rtXfMwCgYIKoZIzj0EAwIw
FDESMBAGA1UEAwwJbG9jYWxob3N0MCAXDTI2MTAxOTAwNDEzOFoYDzIxMjYwOTI1
MDA0MTM4WjAUMRIwEAYDVQQDDAlsb2NhbGhvc3QwWTATBgcqhkjOPQIBBggqhkjO
PQMBBwNCAAS/hr/bpWXc1tJhB4dhdkcBLqmYZ21Kgey4IF6SR3z8EdAe6Zw4MPot
u9UpTgqr63yhNM+ktDhsADiSxkuyaIZGo28wbTAdBgNVHQ4EFgQU5AWCSWfjmY0z
ttLUSdf560kDb1swHwYDVR0jBBgwFoAU5AWCSWfjmY0zttLUSdf560kDb1swDwYD
VR0TAQH/BAUwAwEB/zAaBgNVHREEEzARhwR/AAABgglsb2NhbGhvc3QwCgYIKoZI
zj0EAwIDRwAwRAIgKS3svwAuh/OvSQeSbedKHWHyJz8Nc4faiKviMh3LRSQCIEWp
Jh2ZbMaWPivOY0OWH7EhK8bC87irWWrWR0EYcT3Y
-----END CERTIFICATE-----
)";
const char kTestKey[] = R"(-----BEGIN PRIVATE KEY-----
MIGHAgEAMBMGByqGSM49AgEGCCqGSM49AwEHBG0wawIBAQQgm1HVpTJUnYoEuwv4
a1BzNZ8inZwo5MfhNI2KA7Qby2mhRANCAAS/hr/bpWXc1tJhB4dhdkcBLqmYZ21K
gey4IF6SR3z8EdAe6Zw4MPotu9UpTgqr63yhNM+ktDhsADiSxkuyaIZG
-----END PRIVATE KEY-----
)";
#endif

std::unique_ptr<httplib::Server> makeServer(bool tls)
{
#ifdef CPPHTTPLIB_SSL_ENABLED
    if (tls) {
        httplib::SSLServer::PemMemory pem{kTestCert, sizeof kTestCert - 1, kTestKey, sizeof kTestKey - 1,
                                          nullptr,   0,                    nullptr};
        return std::make_unique<httplib::SSLServer>(pem);
    }
#endif
    (void)tls;
    return std::make_unique<httplib::Server>();
}

// An in-process ournotesd on 127.0.0.1 with a random port.
struct TestServer {
    TempDir dir;
    Store store;
    std::unique_ptr<httplib::Server> http;
    ApiServer api;
    std::thread thread;
    std::string url;

    explicit TestServer(ServerOptions opts = {}, bool tls = false)
        : store(dir / "data"), http(makeServer(tls)), api(store, std::move(opts))
    {
        REQUIRE(http->is_valid());
        api.mount(*http);
        int port = http->bind_to_any_port("127.0.0.1");
        REQUIRE(port > 0);
        thread = std::thread([this] { http->listen_after_bind(); });
        http->wait_until_ready();
        url = std::string(tls ? "https" : "http") + "://127.0.0.1:" + std::to_string(port);
    }
    ~TestServer()
    {
        api.stop();
        http->stop();
        thread.join();
    }
};

// Polls cond for up to five seconds.
bool waitUntil(const std::function<bool()>& cond)
{
    for (int i = 0; i < 100; ++i) {
        if (cond())
            return true;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return cond();
}

Json parseBody(const httplib::Result& res)
{
    REQUIRE(res);
    return Json::parse(res->body, nullptr, false);
}

} // namespace

TEST_CASE("http: full round trip")
{
    TestServer srv;
    srv.store.createUser("alice", "alice-pw");
    srv.store.createUser("bob", "bob-pw");

    // Unauthenticated access.
    HttpTransport anon(srv.url, "");
    auto info = anon.info();
    CHECK(info["server"] == "ournotesd");
    CHECK(info["api"] == kApiVersion);
    CHECK(info["version"] == OURNOTES_VERSION);
    CHECK(statusOf([&] { anon.libraries(); }) == 401);
    CHECK(statusOf([&] { HttpTransport(srv.url, "bogus-token").libraries(); }) == 401);
    CHECK(statusOf([&] { HttpTransport::login(srv.url, "alice", "wrong", "test"); }) == 401);
    CHECK(statusOf([&] { HttpTransport::login(srv.url, "nobody", "x", "test"); }) == 401);

    // Login (a trailing slash in the base URL is fine).
    auto token = HttpTransport::login(srv.url + "/", "alice", "alice-pw", "laptop");
    CHECK(srv.store.userForToken(token) == "alice");
    CHECK(srv.store.tokens("alice").at(0)["device"] == "laptop");
    HttpTransport alice(srv.url, token);
    CHECK(alice.me()["username"] == "alice");
    CHECK(alice.libraries().empty());

    // Libraries.
    auto lib = alice.ensureLibrary("LIB1", "Main", "user");
    CHECK(lib.uid == "LIB1");
    CHECK(lib.role == "owner");
    CHECK(lib.owner == "alice");
    REQUIRE(alice.libraries().size() == 1);
    CHECK(statusOf([&] { alice.changes("NOSUCHLIB", 0, "", 0); }) == 404);

    // Push and changes.
    auto r = alice.push("LIB1", {put("item", "ITEM0001", 0, item("Paper")), put("item", "ATTACH01", 0, item("PDF")),
                                 put("collection", "COLL0001", 0, Json{{"name", "Reading"}})});
    CHECK(r.version == 1);
    REQUIRE(r.results.size() == 3);
    for (auto& e : r.results)
        CHECK(e.status == "ok");
    auto page = alice.changes("LIB1", 0, "", 0);
    CHECK(page.version == 1);
    CHECK(page.objects.size() == 3);
    CHECK(page.next.empty());

    std::set<std::string> keys;
    int pages = 0;
    std::string cursor;
    do {
        auto p = alice.changes("LIB1", 0, cursor, 2);
        for (auto& o : p.objects)
            keys.insert(o.key);
        cursor = p.next;
        ++pages;
    } while (!cursor.empty() && pages < 10);
    CHECK(keys.size() == 3);
    CHECK(pages == 2);

    r = alice.push("LIB1", {put("item", "ITEM0001", 1, item("Paper, edited"))});
    CHECK(r.results.at(0).status == "ok");
    CHECK(r.version == 2);
    r = alice.push("LIB1", {put("item", "ITEM0001", 1, item("Paper, stale edit"))});
    REQUIRE(r.results.at(0).status == "conflict");
    REQUIRE(r.results[0].current);
    CHECK(r.results[0].current->data["title"] == "Paper, edited");
    CHECK(r.results[0].current->version == 2);

    // File upload and download (multi-MB, non-ASCII name).
    auto content = pseudoRandom(5 * 1024 * 1024 + 123, 99);
    auto src = srv.dir / "R\xC3\xA9sum\xC3\xA9 draft #1.pdf";
    writeBytes(src, content);
    int64_t upDone = 0;
    auto up = alice.upload("LIB1", "ATTACH01", src, FileInfo{}, [&](int64_t done, int64_t) {
        upDone = done;
        return true;
    });
    CHECK(upDone == (int64_t)content.size());
    CHECK(up.md5 == md5Hex(content));
    CHECK(up.size == (int64_t)content.size());
    CHECK(up.filename == "R\xC3\xA9sum\xC3\xA9 draft #1.pdf");
    CHECK(up.contentType == "application/pdf");
    REQUIRE(alice.files("LIB1").size() == 1);

    auto dest = srv.dir / "downloads" / "copy.pdf";
    int64_t downDone = 0, downTotal = 0;
    auto down = alice.download("LIB1", "ATTACH01", dest, [&](int64_t done, int64_t total) {
        downDone = done;
        downTotal = total;
        return true;
    });
    CHECK(downDone == (int64_t)content.size());
    CHECK(downTotal == (int64_t)content.size());
    CHECK(down.md5 == up.md5);
    CHECK(down.size == up.size);
    CHECK(down.filename == up.filename);
    CHECK(down.contentType == "application/pdf");
    CHECK(md5File(dest) == md5Hex(content));
    CHECK(readFile(dest) == content);

    auto missing = srv.dir / "downloads" / "missing.pdf";
    CHECK(statusOf([&] { alice.download("LIB1", "NOFILE01", missing); }) == 404);
    CHECK_FALSE(fs::exists(missing));
    CHECK_FALSE(fs::exists(fs::path(missing).concat(".part")));
    CHECK(statusOf([&] { alice.download("LIB1", "ATTACH01", missing, [](int64_t, int64_t) { return false; }); }) == 0);
    CHECK_FALSE(fs::exists(missing));
    FileInfo wrongMd5;
    wrongMd5.md5 = md5Hex("not the content");
    CHECK(statusOf([&] { alice.upload("LIB1", "ATTACH02", src, wrongMd5); }) == 400);
    CHECK(alice.files("LIB1").size() == 1);

    // A read-only member can read but not write.
    srv.store.share("LIB1", "bob", "read");
    HttpTransport bob(srv.url, HttpTransport::login(srv.url, "bob", "bob-pw", "phone"));
    auto bobLibs = bob.libraries();
    REQUIRE(bobLibs.size() == 1);
    CHECK(bobLibs[0].role == "read");
    CHECK(bobLibs[0].owner == "alice");
    CHECK(bob.changes("LIB1", 0, "", 0).objects.size() == 3);
    CHECK(statusOf([&] { bob.push("LIB1", {put("item", "ITEM0002", 0, item("Bob's"))}); }) == 403);
    CHECK(statusOf([&] { bob.upload("LIB1", "ATTACH01", src, FileInfo{}); }) == 403);
    auto bobCopy = srv.dir / "bob.pdf";
    CHECK(bob.download("LIB1", "ATTACH01", bobCopy).md5 == up.md5);

    // Libraries without access look like missing ones; claiming them is refused.
    alice.ensureLibrary("PRIVATE1", "Alice only", "user");
    CHECK(statusOf([&] { bob.changes("PRIVATE1", 0, "", 0); }) == 404);
    CHECK(statusOf([&] { bob.files("PRIVATE1"); }) == 404);
    CHECK(statusOf([&] { bob.ensureLibrary("PRIVATE1", "Mine now", "user"); }) == 403);

    // Deleting the attachment item deletes its file.
    r = alice.push("LIB1", {del("item", "ATTACH01", 1)});
    CHECK(r.results.at(0).status == "ok");
    CHECK(alice.files("LIB1").empty());

    // Only the owner deletes a library, and only an empty one.
    CHECK(statusOf([&] { bob.deleteLibrary("LIB1"); }) == 403);
    CHECK(statusOf([&] { alice.deleteLibrary("LIB1"); }) == 409);
    CHECK(statusOf([&] { bob.deleteLibrary("PRIVATE1"); }) == 404);
    alice.deleteLibrary("PRIVATE1");
    CHECK(statusOf([&] { alice.deleteLibrary("PRIVATE1"); }) == 404);
    CHECK(statusOf([&] { alice.changes("PRIVATE1", 0, "", 0); }) == 404);

    // Logout revokes the token.
    alice.logout();
    CHECK(statusOf([&] { alice.libraries(); }) == 401);
    CHECK_FALSE(srv.store.userForToken(token));
}

TEST_CASE("http: raw API behaviour, limits and login throttling")
{
    ServerOptions opts;
    opts.maxUploadBytes = 1 << 20;
    TestServer srv(opts);
    srv.store.createUser("alice", "pw");

    httplib::Client cli(srv.url);
    auto res = cli.Get("/api/v1/libraries");
    REQUIRE(res);
    CHECK(res->status == 401);
    CHECK(res->get_header_value("Content-Type") == "application/json");
    CHECK(parseBody(res)["error"] == "authentication required");

    res = cli.Get("/api/v1/no/such/route");
    REQUIRE(res);
    CHECK(res->status == 404);
    CHECK(parseBody(res).contains("error"));

    res = cli.Post("/api/v1/login", "not json", "application/json");
    REQUIRE(res);
    CHECK(res->status == 400);

    auto token = HttpTransport::login(srv.url, "alice", "pw", "");
    CHECK(srv.store.tokens("alice").size() == 1);
    HttpTransport alice(srv.url, token);
    alice.ensureLibrary("LIB1", "Main", "user");

    // Base URLs: a full API URL is tolerated; other schemes and bare hosts are not.
    CHECK(HttpTransport(srv.url + "/api/v1/", "").info()["api"] == kApiVersion);
    CHECK(statusOf([&] { HttpTransport("ftp://127.0.0.1", ""); }) == 400);
    CHECK(statusOf([&] { HttpTransport("127.0.0.1:8642", ""); }) == 400);
    CHECK(statusOf([&] { HttpTransport("http://127.0.0.1:1/ournotes", "").info(); }) == 0);  // nothing listens

    httplib::Headers auth{{"Authorization", "Bearer " + token}};
    res = cli.Get("/api/v1/libraries/LIB1/changes?since=abc", auth);
    REQUIRE(res);
    CHECK(res->status == 400);
    res = cli.Get("/api/v1/libraries/LIB1", auth);
    REQUIRE(res);
    CHECK(res->status == 200);
    CHECK(parseBody(res)["role"] == "owner");
    res = cli.Post("/api/v1/libraries/LIB1/push", auth, R"({"objects": 5})", "application/json");
    REQUIRE(res);
    CHECK(res->status == 400);
    res = cli.Delete("/api/v1/libraries/LIB1/files/NOFILE01", auth);
    REQUIRE(res);
    CHECK(res->status == 200);
    CHECK(parseBody(res)["deleted"] == false);

    // A file name that is not valid UTF-8 does not break the file list.
    cli.set_path_encode(false);
    res = cli.Put("/api/v1/libraries/LIB1/files/BADNAME1?filename=%FF%FEx.pdf", auth, "data", "text/plain");
    REQUIRE(res);
    CHECK(res->status == 200);
    res = cli.Get("/api/v1/libraries/LIB1/files", auth);
    REQUIRE(res);
    CHECK(res->status == 200);
    CHECK(parseBody(res)["files"].size() == 1);
    CHECK(alice.files("LIB1").size() == 1);

    // Uploads above the limit are refused before the body is sent.
    auto big = srv.dir / "big.bin";
    writeBytes(big, pseudoRandom(2 << 20, 5));
    CHECK(statusOf([&] { alice.upload("LIB1", "BIGFILE1", big, FileInfo{}); }) == 413);
    auto small = srv.dir / "small.bin";
    writeBytes(small, pseudoRandom(1000, 6));
    CHECK(alice.upload("LIB1", "SMALLFI1", small, FileInfo{}).size == 1000);
    auto empty = srv.dir / "empty.txt";
    writeBytes(empty, "");
    CHECK(alice.upload("LIB1", "EMPTYFI1", empty, FileInfo{}).size == 0);
    auto emptyCopy = srv.dir / "empty-copy.txt";
    CHECK(alice.download("LIB1", "EMPTYFI1", emptyCopy).md5 == md5Hex(""));
    CHECK(fs::exists(emptyCopy));
    CHECK(fs::file_size(emptyCopy) == 0);

    // Repeated failed logins from one address are throttled, even with the right password.
    for (int i = 0; i < 10; ++i)
        CHECK(statusOf([&] { HttpTransport::login(srv.url, "alice", "wrong", ""); }) == 401);
    CHECK(statusOf([&] { HttpTransport::login(srv.url, "alice", "pw", ""); }) == 429);
    // Existing tokens keep working.
    CHECK(alice.libraries().size() == 1);
}

TEST_CASE("translations by the server: with its owner's key, for those signed in, no more than a month's")
{
    TempDir dir;
    std::vector<std::string> asked;
    bool refuses = false;
    auto service = std::make_shared<GoogleService>(dir.path, [&](const std::string& key, const std::string& text, const std::string& target) {
        if (refuses)
            throw SyncError("Google does not translate for this server: no", 502);
        asked.push_back(key + "|" + target + "|" + text);
        return GoogleService::Answer{"<" + text + ">", "en"};
    });
    ServerOptions opts;
    opts.google = service;
    TestServer srv(opts);
    srv.store.createUser("alice", "pw");
    HttpTransport alice(srv.url, HttpTransport::login(srv.url, "alice", "pw", "phone"));
    // no key yet
    CHECK_FALSE(alice.translate("motion", "zh-CN"));
    CHECK((*alice.status())["translation"].is_null());
    service->setKey("the-key");
    service->setLimit(GoogleUse::Translate, 30);
    CHECK(service->configured());
#ifndef _WIN32
    CHECK((fs::status(dir / "translate.json").permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
#endif
    auto t = alice.translate("motion", "zh-CN");
    REQUIRE(t);
    CHECK(t->text == "<motion>");
    CHECK(t->source == "en");
    CHECK(asked == std::vector<std::string>{"the-key|zh-CN|motion"});
    CHECK((*alice.status())["translation"] == Json{{"used", 6}, {"limit", 30}});
    // for those signed in only, and never the key
    CHECK(statusOf([&] { HttpTransport(srv.url, "bogus").translate("motion", "zh-CN"); }) == 401);
    CHECK((*alice.status()).dump().find("the-key") == std::string::npos);
    // characters, not bytes; what came to nothing is not counted
    REQUIRE(alice.translate("\xe5\x85\x89\xe9\x80\x9f", "en"));
    CHECK(service->used(GoogleUse::Translate) == 8);
    refuses = true;
    CHECK(statusOf([&] { alice.translate("motion", "en"); }) == 502);
    CHECK(service->used(GoogleUse::Translate) == 8);
    refuses = false;
    // what will not do
    CHECK(statusOf([&] { alice.translate("  ", "en"); }) == 400);
    CHECK(statusOf([&] { alice.translate(std::string(5001, 'a'), "en"); }) == 400);
    CHECK(statusOf([&] { alice.translate("motion", "en&key=x"); }) == 400);
    CHECK(statusOf([&] { alice.translate("motion", ""); }) == 400);
    // the month's
    CHECK(statusOf([&] { alice.translate(std::string(23, 'a'), "en"); }) == 429);
    CHECK(alice.translate(std::string(22, 'a'), "en"));
    CHECK(statusOf([&] { alice.translate("a", "en"); }) == 429);
    CHECK(service->used(GoogleUse::Translate) == 30);
    writeBytes(dir / "translate-usage.json", R"({"month":"2001-01","characters":30})");  // another month's
    CHECK(service->used(GoogleUse::Translate) == 0);
    CHECK(alice.translate("a", "en"));
    // files that are damaged are as if there were none
    writeBytes(dir / "translate-usage.json", "?");
    CHECK(service->used(GoogleUse::Translate) == 0);
    service->setKey("");
    CHECK_FALSE(service->configured());
    CHECK_FALSE(alice.translate("motion", "zh-CN"));
    // a server from before
    TestServer old;
    old.store.createUser("alice", "pw");
    CHECK_FALSE(HttpTransport(old.url, HttpTransport::login(old.url, "alice", "pw", "phone")).translate("motion", "en"));
}

TEST_CASE("translations by the server: how Google is asked, and what it answers")
{
    httplib::Server google;
    std::string key, body, path;
    int status = 200;
    std::string answer = R"({"data":{"translations":[{"translatedText":"it's <b>","detectedSourceLanguage":"fr"}]}})";
    google.Post("/language/translate/v2", [&](const httplib::Request& req, httplib::Response& res) {
        key = req.get_header_value("X-goog-api-key");
        body = req.body;
        path = req.target;
        res.status = status;
        res.set_content(answer, "application/json");
    });
    int port = google.bind_to_any_port("127.0.0.1");
    std::thread thread([&] { google.listen_after_bind(); });
    google.wait_until_ready();
    auto base = "http://127.0.0.1:" + std::to_string(port);
    auto a = askGoogle(base, "secret-key", "c'est \"\xc3\xa9\"", "en");
    CHECK(a.text == "it's <b>");
    CHECK(a.source == "fr");
    CHECK(key == "secret-key");
    CHECK(path == "/language/translate/v2");  // (the key is not in the address)
    auto sent = Json::parse(body);
    CHECK(sent == Json{{"q", "c'est \"\xc3\xa9\""}, {"target", "en"}, {"format", "text"}});
    auto says = [&] {
        try {
            askGoogle(base, "secret-key", "a", "en");
        } catch (const SyncError& e) {
            CHECK(e.status == 502);
            return std::string(e.what());
        }
        return std::string();
    };
    status = 400;
    answer = R"({"error":{"code":400,"message":"API key secret-key is not valid."}})";
    CHECK(says().find("is not valid") != std::string::npos);
    CHECK(says().find("secret-key") == std::string::npos);
    status = 503;
    answer = "<html>busy</html>";
    CHECK(says().find("HTTP 503") != std::string::npos);
    status = 200;
    answer = "{}";
    CHECK(says().find("not a translation") != std::string::npos);
    google.stop();
    thread.join();
    CHECK(says().find("cannot be reached") != std::string::npos);
}

#ifdef CPPHTTPLIB_SSL_ENABLED
TEST_CASE("http: TLS")
{
    TestServer srv({}, true);
    srv.store.createUser("alice", "pw");

    // The self-signed certificate is rejected unless verification is turned off.
    CHECK(statusOf([&] { HttpTransport(srv.url, "").info(); }) == 0);
    CHECK(HttpTransport(srv.url, "", false).info()["server"] == "ournotesd");

    auto token = HttpTransport::login(srv.url, "alice", "pw", "tls test", false);
    HttpTransport alice(srv.url, token, false);
    alice.ensureLibrary("LIB1", "Main", "user");
    alice.push("LIB1", {put("item", "ATTACH01", 0, item("PDF"))});
    auto content = pseudoRandom(1500000, 3);
    auto src = srv.dir / "tls.bin";
    writeBytes(src, content);
    auto up = alice.upload("LIB1", "ATTACH01", src, FileInfo{});
    auto dest = srv.dir / "tls-copy.bin";
    CHECK(alice.download("LIB1", "ATTACH01", dest).md5 == up.md5);
    CHECK(readFile(dest) == content);
}

#ifndef _WIN32
// Passes on what goes between one client and a server of this computer, until it cuts the
// connection as a system does that takes it away: not closed, gone.
struct Between {
    int listener = -1, port = 0;
    std::atomic<bool> cut{false};
    std::thread thread;

    explicit Between(int to)
    {
        listener = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t n = sizeof at;
        REQUIRE(bind(listener, (sockaddr*)&at, sizeof at) == 0);
        REQUIRE(listen(listener, 1) == 0);
        REQUIRE(getsockname(listener, (sockaddr*)&at, &n) == 0);
        port = ntohs(at.sin_port);
        at.sin_port = htons((uint16_t)to);
        thread = std::thread([this, at] {
            int ends[2] = {accept(listener, nullptr, nullptr), socket(AF_INET, SOCK_STREAM, 0)};
            bool open = connect(ends[1], (const sockaddr*)&at, sizeof at) == 0;
            while (open && !cut) {
                pollfd both[2] = {{ends[0], POLLIN, 0}, {ends[1], POLLIN, 0}};
                poll(both, 2, 20);
                for (int i = 0; i < 2; ++i) {
                    char data[4096];
                    if (!both[i].revents)
                        continue;
                    auto got = recv(ends[i], data, sizeof data, 0);
                    open = open && got > 0 && send(ends[1 - i], data, (size_t)got, 0) == got;
                }
            }
            linger now{1, 0};
            setsockopt(ends[0], SOL_SOCKET, SO_LINGER, &now, sizeof now);
            close(ends[0]);
            close(ends[1]);
        });
    }
    ~Between()
    {
        cut = true;
        thread.join();
        close(listener);
    }
};

TEST_CASE("http: a connection taken away while a request waits is an error, not the end of the program")
{
    TestServer srv({}, true);
    srv.store.createUser("alice", "pw");
    auto token = HttpTransport::login(srv.url, "alice", "pw", "phone", false);
    Between between(std::stoi(srv.url.substr(srv.url.rfind(':') + 1)));
    // (as in a program that has no server of its own: that has the signal ignored already)
    std::signal(SIGPIPE, SIG_DFL);
    HttpTransport phone("https://127.0.0.1:" + std::to_string(between.port), token, false);
    auto now = phone.awaitLibraries({}, 0);
    REQUIRE(now);
    std::thread away([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(300));
        between.cut = true;
    });
    // (TLS says goodbye on the connection that is gone: SIGPIPE, unless that is seen to)
    CHECK(statusOf([&] { phone.awaitLibraries(now->state, 30); }) == 0);
    away.join();
}
#endif

#ifdef ON_TESTS_FORMATS
TEST_CASE("http: the online lookups take the authorities that the mobile app brings")
{
    TempDir dir;
    auto server = makeServer(true);
    server->Get("/paper", [](const httplib::Request&, httplib::Response& res) { res.set_content("a paper", "text/plain"); });
    int port = server->bind_to_any_port("127.0.0.1");
    std::thread thread([&] { server->listen_after_bind(); });
    server->wait_until_ready();
    auto url = "https://127.0.0.1:" + std::to_string(port) + "/paper";
    CHECK_THROWS_WITH(formats::downloadFile(url, dir / "a"), doctest::Contains("secure connection"));
    writeBytes(dir / "authorities.pem", kTestCert);
#ifdef _WIN32
    auto set = [](const std::string& value) { _putenv_s("OURNOTES_CA_FILE", value.c_str()); };
#else
    auto set = [](const std::string& value) { setenv("OURNOTES_CA_FILE", value.c_str(), 1); };
#endif
    set(pathString(dir / "authorities.pem"));
    CHECK_NOTHROW(formats::downloadFile(url, dir / "b"));
    CHECK(readFile(dir / "b") == "a paper");
    set("");
    server->stop();
    thread.join();
}
#endif
#else
TEST_CASE("http: https URLs need TLS support")
{
    CHECK_THROWS_WITH_AS(HttpTransport("https://example.org", ""), "HTTPS support is not compiled in", SyncError);
}
#endif

TEST_CASE("http: a library list held until another client pushes")
{
    using namespace std::chrono;
    TestServer srv;
    srv.store.createUser("alice", "alice-pw");
    auto token = HttpTransport::login(srv.url, "alice", "alice-pw", "laptop");
    HttpTransport mine(srv.url, token), other(srv.url, token);
    mine.ensureLibrary("LIB1", "Mine", "user");
    auto now = mine.awaitLibraries({}, 0);
    REQUIRE(now);
    REQUIRE(now->libraries.size() == 1);
    CHECK(now->libraries[0].uid == "LIB1");
    CHECK(mine.awaitLibraries({}, 0)->state == now->state);

    // unchanged: answered when the wait is over
    auto start = steady_clock::now();
    CHECK(mine.awaitLibraries(now->state, 1)->state == now->state);
    CHECK(steady_clock::now() - start >= milliseconds(900));

    // another client pushes, renames, adds a library: answered at once
    auto awaitWhile = [&](const std::function<void()>& change) {
        std::thread t([&] {
            std::this_thread::sleep_for(milliseconds(300));
            change();
        });
        auto start = steady_clock::now();
        auto next = mine.awaitLibraries(now->state, 30);
        t.join();
        CHECK(steady_clock::now() - start < seconds(5));
        REQUIRE(next);
        CHECK(next->state != now->state);
        now = next;
    };
    awaitWhile([&] { other.push("LIB1", {put("item", "ITEM2345", 0, item("New"))}); });
    CHECK(now->libraries[0].version == 1);
    awaitWhile([&] { other.ensureLibrary("LIB1", "Renamed", "user"); });
    CHECK(now->libraries[0].name == "Renamed");
    awaitWhile([&] { other.ensureLibrary("LIB2", "Second", "user"); });
    CHECK(now->libraries.size() == 2);

    // ended from another thread at once, and later calls fail
    std::thread aborter([&] {
        std::this_thread::sleep_for(milliseconds(300));
        mine.abort();
    });
    start = steady_clock::now();
    CHECK(statusOf([&] { mine.awaitLibraries(now->state, 30); }) == 0);
    aborter.join();
    CHECK(steady_clock::now() - start < seconds(5));
    CHECK(statusOf([&] { mine.awaitLibraries({}, 0); }) == 0);
}

TEST_CASE("http: a server stops at once with requests held")
{
    using namespace std::chrono;
    auto srv = std::make_unique<TestServer>();
    srv->store.createUser("alice", "alice-pw");
    auto token = HttpTransport::login(srv->url, "alice", "alice-pw", "laptop");
    HttpTransport t(srv->url, token);
    t.ensureLibrary("LIB1", "Mine", "user");
    auto state = t.awaitLibraries({}, 0)->state;
    std::thread waiting([&] {
        try {
            t.awaitLibraries(state, 60);
        } catch (const SyncError&) {
        }
    });
    std::this_thread::sleep_for(milliseconds(300));
    auto start = steady_clock::now();
    srv.reset();
    CHECK(steady_clock::now() - start < seconds(5));
    waiting.join();
}

TEST_CASE("http: a server before 0.1.10 cannot hold the list")
{
    httplib::Server old;  // its GET /libraries, without a state
    old.Get("/api/v1/libraries", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(R"({"libraries": []})", "application/json");
    });
    int port = old.bind_to_any_port("127.0.0.1");
    std::thread thread([&] { old.listen_after_bind(); });
    old.wait_until_ready();
    auto url = "http://127.0.0.1:" + std::to_string(port);
    CHECK(!HttpTransport(url, "token").awaitLibraries({}, 0));

    std::atomic<int> changed{0};
    {
        ChangeWatcher watcher({[&] { return std::make_unique<HttpTransport>(url, "token"); },
                               [] { return std::map<std::string, int64_t>(); }, [] { return uint64_t(0); },
                               [&] { ++changed; }});
        CHECK(waitUntil([&] { return watcher.unsupported(); }));
    }  // (and stops at once, though waiting a long time to ask again)
    CHECK(changed == 0);
    old.stop();
    thread.join();
}

TEST_CASE("change watcher: another client's push is told at once, this one's own are not")
{
    using namespace std::chrono;
    TestServer srv;
    srv.store.createUser("alice", "alice-pw");
    auto token = HttpTransport::login(srv.url, "alice", "alice-pw", "laptop");
    HttpTransport other(srv.url, token), mine(srv.url, token);
    other.ensureLibrary("LIB1", "Mine", "user");
    std::mutex mutex;
    std::map<std::string, int64_t> pulled{{"LIB1", 0}};
    std::atomic<uint64_t> syncs{0};
    std::atomic<int> changed{0};
    auto pull = [&](int64_t version) {
        std::lock_guard lock(mutex);
        pulled["LIB1"] = version;
    };
    ChangeWatcher watcher({[&] { return std::make_unique<HttpTransport>(srv.url, token); },
                           [&] {
                               std::lock_guard lock(mutex);
                               return pulled;
                           },
                           [&] { return syncs.load(); }, [&] { ++changed; }});
    std::this_thread::sleep_for(milliseconds(500));
    CHECK(changed == 0);  // nothing new there

    // another computer pushes: told at once; this one syncs
    other.push("LIB1", {put("item", "ITEM2345", 0, item("There"))});
    CHECK(waitUntil([&] { return changed == 1; }));
    ++syncs;
    pull(1);
    ++syncs;

    // this one pushes, in its sync: not told
    ++syncs;
    pull(mine.push("LIB1", {put("item", "ITEM3456", 0, item("Here"))}).version);
    ++syncs;
    std::this_thread::sleep_for(seconds(1));
    CHECK(changed == 1);

    // another computer pushes while this one syncs (and does not pull it): told after
    ++syncs;
    other.push("LIB1", {put("item", "ITEM4567", 0, item("Meanwhile"))});
    std::this_thread::sleep_for(milliseconds(500));
    CHECK(changed == 1);
    ++syncs;
    CHECK(waitUntil([&] { return changed == 2; }));
    // that sync fails (pulls nothing): not asked for again until something else changes
    ++syncs;
    ++syncs;
    std::this_thread::sleep_for(seconds(1));
    CHECK(changed == 2);
    other.push("LIB1", {put("item", "ITEM5678", 0, item("Later"))});
    CHECK(waitUntil([&] { return changed == 3; }));
}

TEST_CASE("change watcher: a target failing at once is asked later and later, one that held the request a while soon again")
{
    using namespace std::chrono;
    // Each tells its libraries' state at once, and fails a request held for a change: one at
    // once (as a broken proxy might), one after holding it (a proxy's timeout, a laptop asleep).
    struct Target {
        httplib::Server http;
        std::thread thread;
        std::string url;
        std::mutex mutex;
        std::vector<steady_clock::time_point> tries;  // when each try's first request came
        explicit Target(milliseconds held)
        {
            http.Get("/api/v1/libraries", [this, held](const httplib::Request& req, httplib::Response& res) {
                if (!req.has_param("state")) {
                    std::lock_guard lock(mutex);
                    tries.push_back(steady_clock::now());
                    res.set_content(R"({"libraries": [], "state": "s1"})", "application/json");
                    return;
                }
                std::this_thread::sleep_for(held);
                res.status = 502;
            });
            int port = http.bind_to_any_port("127.0.0.1");
            thread = std::thread([this] { http.listen_after_bind(); });
            http.wait_until_ready();
            url = "http://127.0.0.1:" + std::to_string(port);
        }
        ~Target()
        {
            http.stop();
            thread.join();
        }
        size_t count()
        {
            std::lock_guard lock(mutex);
            return tries.size();
        }
        double secondsBefore(size_t n)  // between try n - 1 and try n
        {
            std::lock_guard lock(mutex);
            return duration<double>(tries[n] - tries[n - 1]).count();
        }
    };
    Target atOnce(milliseconds(0)), held(milliseconds(1200));
    ChangeWatcher::Timing timing;
    timing.waitSeconds = 2;  // so a request held over a second was held a while
    timing.retrySeconds = 1;
    timing.maxRetrySeconds = 4;
    auto hooks = [](Target& target) {
        return ChangeWatcher::Hooks{[&target] { return std::make_unique<HttpTransport>(target.url, "token"); },
                                    [] { return std::map<std::string, int64_t>(); }, [] { return uint64_t(0); },
                                    [] {}};
    };
    ChangeWatcher watchingAtOnce(hooks(atOnce), timing), watchingHeld(hooks(held), timing);
    for (int i = 0; i < 200 && (atOnce.count() < 3 || held.count() < 3); ++i)
        std::this_thread::sleep_for(milliseconds(50));
    REQUIRE(atOnce.count() >= 3);
    REQUIRE(held.count() >= 3);
    // a second, then two
    CHECK(atOnce.secondsBefore(1) < 1.9);
    CHECK(atOnce.secondsBefore(2) >= 1.9);
    // held 1.2 s, then a second again (not two)
    CHECK(held.secondsBefore(2) < 2.9);
}

TEST_CASE("http: the server's status, for the user's libraries")
{
    TestServer srv;
    srv.store.createUser("alice", "alice-pw");
    srv.store.createUser("bob", "bob-pw");
    auto token = HttpTransport::login(srv.url, "alice", "alice-pw", "laptop");
    auto bobToken = HttpTransport::login(srv.url, "bob", "bob-pw", "phone");
    HttpTransport alice(srv.url, token), bob(srv.url, bobToken);
    alice.ensureLibrary("LIB1", "Mine", "user");
    bob.ensureLibrary("LIB2", "Bob's", "user");
    alice.push("LIB1", {put("item", "ITEM2345", 0, item("A book")),
                        put("item", "NOTE2345", 0, Json{{"itemType", "note"}, {"note", "<p>n</p>"}}),
                        put("item", "ATTA2345", 0, Json{{"itemType", "attachment"}, {"linkMode", "imported_file"}})});
    TempDir tmp;
    writeBytes(tmp / "a.pdf", std::string(3000, 'p'));
    FileInfo meta;
    meta.filename = "a.pdf";
    alice.upload("LIB1", "ATTA2345", tmp / "a.pdf", meta);
    auto s = alice.status();
    REQUIRE(s);
    CAPTURE(s->dump(2));
    CHECK((*s)["server"] == "ournotesd");
    CHECK((*s)["version"] == OURNOTES_VERSION);
    CHECK((*s)["api"] == kApiVersion);
    CHECK((*s)["uptime"].get<int64_t>() >= 0);
    CHECK((*s)["disk"]["capacity"].get<int64_t>() > 0);
    CHECK((*s)["database"].get<int64_t>() > 0);
    CHECK((*s)["files"]["count"] == 1);
    REQUIRE((*s)["libraries"].size() == 1);  // hers only
    auto& l = (*s)["libraries"][0];
    CHECK(l["uid"] == "LIB1");
    CHECK(l["role"] == "owner");
    CHECK(l["items"] == 1);
    CHECK(l["notes"] == 1);
    CHECK(l["attachments"] == 1);
    CHECK(l["files"] == 1);
    CHECK(l["fileBytes"] == 3000);
    CHECK(statusOf([&] { HttpTransport(srv.url, "").status(); }) == 401);

    // asked again: as it is now (what is kept, kept for a library's version)
    auto version = alice.push("LIB1", {put("item", "NOTE3456", 0, Json{{"itemType", "note"}, {"note", "<p>m</p>"}})})
                       .version;
    CHECK((*alice.status())["libraries"][0]["notes"] == 2);
    alice.push("LIB1", {del("item", "ITEM2345", version - 1)});
    auto again = (*alice.status())["libraries"][0];
    CHECK(again["items"] == 0);
    CHECK(again["notes"] == 2);
    CHECK(again["attachments"] == 1);
}

TEST_CASE("http: a server before 0.1.11 does not tell its status")
{
    httplib::Server old;
    old.Get("/api/v1/info", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(R"({"server": "ournotesd", "version": "0.1.10", "api": 1})", "application/json");
    });
    int port = old.bind_to_any_port("127.0.0.1");
    std::thread thread([&] { old.listen_after_bind(); });
    old.wait_until_ready();
    HttpTransport t("http://127.0.0.1:" + std::to_string(port), "token");
    CHECK(!t.status());
    CHECK(t.info()["version"] == "0.1.10");
    old.stop();
    thread.join();
}

// --- signing in with a code ------------------------------------------------------------------

namespace {

// Puts every code's end into the past
void makeCodesOld(TestServer& srv)
{
    sql::Db db;
    db.open(srv.dir / "data" / "store.sqlite");
    db.run("UPDATE login_codes SET expires = ?", (int64_t)1000);
}

int64_t codesIn(TestServer& srv)
{
    sql::Db db;
    db.open(srv.dir / "data" / "store.sqlite");
    return db.scalarInt("SELECT COUNT(*) FROM login_codes").value_or(-1);
}

} // namespace

TEST_CASE("http: a code signs one more device in, once, with a token of its own")
{
    TestServer srv;
    srv.store.createUser("alice", "pw");
    srv.store.createUser("bob", "pw");
    CHECK(HttpTransport(srv.url, "").info()["features"].dump().find("login-code") != std::string::npos);
    const auto token = HttpTransport::login(srv.url, "alice", "pw", "laptop");
    HttpTransport laptop(srv.url, token);
    CHECK(statusOf([&] { HttpTransport(srv.url, "").loginCode(); }) == 401);
    CHECK(statusOf([&] { HttpTransport(srv.url, "bogus").loginCode(); }) == 401);

    auto code = laptop.loginCode();
    CHECK(code.username == "alice");
    CHECK(code.seconds == 600);
    CHECK(code.code.size() == 32);
    CHECK(code.code.find(token) == std::string::npos);
    // the code is no token, and the server does not keep it
    CHECK(statusOf([&] { HttpTransport(srv.url, code.code).me(); }) == 401);
    CHECK(readFile(srv.dir / "data" / "store.sqlite").find(code.code) == std::string::npos);

    auto phone = HttpTransport::loginWithCode(srv.url, code.code, "OurNotes on a phone");
    CHECK(phone.username == "alice");
    CHECK(phone.token != token);
    CHECK(HttpTransport(srv.url, phone.token).me()["username"] == "alice");
    auto devices = srv.store.tokens("alice");
    REQUIRE(devices.size() == 2);
    CHECK(jstr(devices[0], "device") != jstr(devices[1], "device"));
    // used up; the other device stays when this one is signed out
    CHECK(statusOf([&] { HttpTransport::loginWithCode(srv.url, code.code, "another"); }) == 401);
    HttpTransport(srv.url, phone.token).logout();
    CHECK(laptop.me()["username"] == "alice");
    CHECK(srv.store.tokens("alice").size() == 1);
    CHECK(srv.store.tokens("bob").empty());

    // too old
    code = laptop.loginCode();
    makeCodesOld(srv);
    CHECK(statusOf([&] { HttpTransport::loginWithCode(srv.url, code.code, "phone"); }) == 401);
    CHECK(codesIn(srv) == 0);
    CHECK(srv.store.tokens("alice").size() == 1);
    // the five last ones are good
    std::vector<std::string> codes;
    for (int i = 0; i < kMostLoginCodes + 2; ++i)
        codes.push_back(laptop.loginCode().code);
    CHECK(codesIn(srv) == kMostLoginCodes);
    CHECK(statusOf([&] { HttpTransport::loginWithCode(srv.url, codes[1], "phone"); }) == 401);
    CHECK(HttpTransport::loginWithCode(srv.url, codes[2], "phone").username == "alice");
    CHECK(HttpTransport::loginWithCode(srv.url, codes.back(), "phone").username == "alice");
    // of two that come with it at once, one gets in
    code = laptop.loginCode();
    std::atomic<int> in{0}, out{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 6; ++i)
        threads.emplace_back([&] {
            try {
                HttpTransport::loginWithCode(srv.url, code.code, "phone");
                ++in;
            } catch (const SyncError& e) {
                out += e.status == 401;
            }
        });
    for (auto& t : threads)
        t.join();
    CHECK(in == 1);
    CHECK(out == 5);
}

TEST_CASE("http: sign-in codes end with the device that made them, and with the password")
{
    TestServer srv;
    srv.store.createUser("alice", "pw");
    auto sign = [&](const std::string& code) { return statusOf([&] { HttpTransport::loginWithCode(srv.url, code, "phone"); }); };
    // a device that is signed out leaves none behind it, whichever way it is
    auto token = HttpTransport::login(srv.url, "alice", "pw", "lost");
    HttpTransport lost(srv.url, token), kept(srv.url, HttpTransport::login(srv.url, "alice", "pw", "kept"));
    auto code = lost.loginCode().code, other = kept.loginCode().code;
    std::string id;
    for (auto& t : srv.store.tokens("alice"))
        if (jstr(t, "device") == "lost")
            id = jstr(t, "id");
    REQUIRE(srv.store.revokeTokenById("alice", id));
    CHECK(sign(code) == 401);
    CHECK(sign(other) == -1);
    HttpTransport again(srv.url, HttpTransport::login(srv.url, "alice", "pw", "again"));
    code = again.loginCode().code;
    again.logout();
    CHECK(sign(code) == 401);
    // another password, no such user any more
    code = kept.loginCode().code;
    srv.store.setPassword("alice", "new");
    CHECK(sign(code) == 401);
    code = srv.store.createLoginCode("alice");
    srv.store.deleteUser("alice");
    CHECK(sign(code) == 401);
    CHECK(statusOf([&] { srv.store.createLoginCode("alice"); }) == 404);
    CHECK_FALSE(srv.store.useLoginCode("", "phone"));
    CHECK_FALSE(srv.store.useLoginCode(std::string(4000, 'a'), "phone"));
}

TEST_CASE("http: trying sign-in codes is slowed down like trying passwords")
{
    TestServer srv;
    srv.store.createUser("alice", "pw");
    auto code = srv.store.createLoginCode("alice");
    for (int i = 0; i < 5; ++i)
        CHECK(statusOf([&] { HttpTransport::loginWithCode(srv.url, randomToken(16), "x"); }) == 401);
    for (int i = 0; i < 5; ++i)
        CHECK(statusOf([&] { HttpTransport::login(srv.url, "alice", "wrong", "x"); }) == 401);
    CHECK(statusOf([&] { HttpTransport::loginWithCode(srv.url, code, "x"); }) == 429);
    CHECK(statusOf([&] { HttpTransport::login(srv.url, "alice", "pw", "x"); }) == 429);
    CHECK(srv.store.tokens("alice").empty());
}

TEST_CASE("http: a server from before sign-in codes says so")
{
    httplib::Server old;
    old.Post("/api/v1/login", [](const httplib::Request&, httplib::Response& res) {
        res.status = 400;
        res.set_content(R"({"error":"username and password are required"})", "application/json");
    });
    int port = old.bind_to_any_port("127.0.0.1");
    std::thread thread([&] { old.listen_after_bind(); });
    old.wait_until_ready();
    HttpTransport client("http://127.0.0.1:" + std::to_string(port), "token");
    auto says = [](auto&& ask) {
        try {
            ask();
        } catch (const SyncError& e) {
            return std::string(e.what());
        }
        return std::string();
    };
    CHECK(says([&] { client.loginCode(); }).find("0.3.8 or later") != std::string::npos);
    CHECK(says([&] { client.setGoogleKey("a-key-for-it"); }).find("0.3.8 or later") != std::string::npos);
    CHECK_FALSE(client.googleKey());
    CHECK_FALSE(client.useGoogleKey("speech", 10));
    old.stop();
    thread.join();
}

// --- Google's key for every device -----------------------------------------------------------

TEST_CASE("http: a key for Google, given by one device, is used by all; the server counts for them")
{
    TempDir dir;
    std::string knows = "good-key-1";
    bool speaks = true;
    std::vector<std::string> tried;
    auto service = std::make_shared<GoogleService>(
        dir.path,
        [&](const std::string& key, const std::string& text, const std::string&) {
            tried.push_back(key);
            if (key.find("good") == std::string::npos)
                throw GoogleError("Google does not translate: API key not valid.", true, true);
            return GoogleService::Answer{"<" + text + ">", "en"};
        },
        [&](const std::string& key) {
            if (key.find("good") == std::string::npos)
                throw GoogleError("Google does not speak: API key not valid.", true, true);
            if (!speaks)
                throw GoogleError("Google does not speak: the API is not enabled.", true, false);
        });
    ServerOptions opts;
    opts.google = service;
    TestServer srv(opts);
    srv.store.createUser("alice", "pw");
    srv.store.createUser("bob", "pw");
    HttpTransport laptop(srv.url, HttpTransport::login(srv.url, "alice", "pw", "laptop")),
        phone(srv.url, HttpTransport::login(srv.url, "bob", "pw", "phone"));
    CHECK(laptop.info()["features"].dump().find("google-key") != std::string::npos);
    CHECK_FALSE(phone.googleKey());
    CHECK_FALSE(phone.useGoogleKey("speech", 5));
    CHECK((*phone.status())["speech"].is_null());
    CHECK((*phone.status())["googleKey"].is_null());

    auto answer = laptop.setGoogleKey("  good-key-1\n");
    CHECK(answer["translate"]["works"] == true);
    CHECK(answer["speech"]["works"] == true);
    CHECK(answer.dump().find("good-key") == std::string::npos);
    auto key = phone.googleKey();
    REQUIRE(key);
    CHECK(key->key == "good-key-1");
    auto status = *phone.status();
    CHECK(status["speech"] == Json{{"used", 0}, {"limit", 3200000}});
    CHECK(status["translation"] == Json{{"used", 12}, {"limit", 400000}});  // (it was tried)
    CHECK(startsWith(jstr(status["googleKey"], "since"), "20"));
    CHECK(status.dump().find("good-key") == std::string::npos);

    // for those signed in, and nobody else
    HttpTransport stranger(srv.url, "bogus");
    CHECK(statusOf([&] { stranger.googleKey(); }) == 401);
    CHECK(statusOf([&] { stranger.setGoogleKey("good-key-of-mine"); }) == 401);
    CHECK(statusOf([&] { stranger.removeGoogleKey(); }) == 401);
    CHECK(statusOf([&] { stranger.useGoogleKey("speech", 1); }) == 401);
    httplib::Client raw(srv.url);
    auto res = raw.Get("/api/v1/google-key", httplib::Headers{{"Authorization", "Bearer " + HttpTransport::login(srv.url, "bob", "pw", "raw")}});
    REQUIRE(res);
    CHECK(res->get_header_value("Cache-Control") == "no-store");

    // one that Google does not know leaves the one there is; one for speech alone, or not from here, is taken
    CHECK(statusOf([&] { phone.setGoogleKey("mistyped-key"); }) == 422);
    CHECK(statusOf([&] { phone.setGoogleKey("two words"); }) == 400);
    CHECK(statusOf([&] { phone.setGoogleKey(""); }) == 400);
    CHECK(service->key() == "good-key-1");
    speaks = false;
    answer = phone.setGoogleKey("good-key-2");
    CHECK(answer["speech"]["works"] == false);
    CHECK(jstr(answer["speech"], "why").find("not enabled") != std::string::npos);
    CHECK(laptop.googleKey()->key == "good-key-2");
    CHECK(laptop.googleKey()->id != key->id);

    // counted for each use by itself, for everyone together
    service->setLimit(GoogleUse::Speech, 100);
    CHECK((*laptop.useGoogleKey("speech", 60))["used"] == 60);
    auto counted = *phone.useGoogleKey("speech", 40);
    CHECK(counted == Json{{"key", laptop.googleKey()->id}, {"used", 100}, {"limit", 100}});
    CHECK(statusOf([&] { laptop.useGoogleKey("speech", 1); }) == 429);
    CHECK((*laptop.useGoogleKey("translate", 1))["limit"] == 400000);
    CHECK((*laptop.useGoogleKey("speech", -40))["used"] == 60);
    CHECK((*laptop.useGoogleKey("speech", -4000))["used"] == 0);
    CHECK(statusOf([&] { laptop.useGoogleKey("speech", 0); }) == 400);
    CHECK(statusOf([&] { laptop.useGoogleKey("speech", 20001); }) == 400);
    CHECK(statusOf([&] { laptop.useGoogleKey("video", 1); }) == 400);
    laptop.removeGoogleKey();
    CHECK_FALSE(phone.googleKey());
    CHECK(service->limit(GoogleUse::Speech) == 100);  // (the owner's, for the next key)
    CHECK(readFile(dir / "translate.json").find("good-key") == std::string::npos);
}

TEST_CASE("Google's key: what ournotesd before 0.3.8 kept goes on")
{
    TempDir dir;
    writeBytes(dir / "translate.json", "{\n  \"key\": \"old-key-of-before\",\n  \"monthlyLimit\": 1000\n}\n");
    writeBytes(dir / "translate-usage.json", Json{{"month", nowIso().substr(0, 7)}, {"characters", 700}}.dump());
    GoogleService service(dir.path, [](const std::string&, const std::string& text, const std::string&) { return GoogleService::Answer{text, "en"}; });
    CHECK(service.configured());
    CHECK(service.key() == "old-key-of-before");
    CHECK(service.since().empty());
    CHECK(service.limit(GoogleUse::Translate) == 1000);
    CHECK(service.limit(GoogleUse::Speech) == 3200000);
    CHECK(service.used(GoogleUse::Translate) == 700);
    CHECK(service.used(GoogleUse::Speech) == 0);
    service.count(GoogleUse::Speech, 2000);
    CHECK(service.translate("motion", "de").text == "motion");
    CHECK(service.used(GoogleUse::Translate) == 706);
    CHECK(service.used(GoogleUse::Speech) == 2000);
    service.setKey("another-one");  // the limit stays
    CHECK(service.limit(GoogleUse::Translate) == 1000);
    CHECK_FALSE(service.since().empty());
#ifndef _WIN32
    CHECK((fs::status(dir / "translate.json").permissions() & (fs::perms::group_all | fs::perms::others_all)) == fs::perms::none);
#endif
}

TEST_CASE("Google's key: what Google says of one")
{
    httplib::Server google;
    int status = 400;
    std::string answer, key, path;
    auto handler = [&](const httplib::Request& req, httplib::Response& res) {
        key = req.get_header_value("X-goog-api-key");
        path = req.target;
        res.status = status;
        res.set_content(answer, "application/json");
    };
    google.Post("/language/translate/v2", handler);
    google.Get("/v1/voices", handler);
    int port = google.bind_to_any_port("127.0.0.1");
    std::thread thread([&] { google.listen_after_bind(); });
    google.wait_until_ready();
    const auto base = "http://127.0.0.1:" + std::to_string(port);
    auto refusal = [&](bool speech) {
        try {
            speech ? askGoogleVoices(base, "secret-key") : (void)askGoogle(base, "secret-key", "a", "en");
        } catch (const GoogleError& e) {
            CHECK(std::string(e.what()).find("secret-key") == std::string::npos);
            return std::pair{e.aboutKey, e.unknownKey};
        }
        FAIL("nothing was refused");
        return std::pair{false, false};
    };
    auto says = [&](int code, const std::string& message, const std::string& reason) {
        status = code;
        answer = Json{{"error", {{"code", code}, {"message", message}, {"details", Json::array({Json{{"reason", reason}}})}}}}.dump();
    };
    for (bool speech : {false, true}) {
        says(400, "API key not valid. Please pass a valid API key: secret-key", "API_KEY_INVALID");
        CHECK(refusal(speech) == std::pair{true, true});
        says(400, "API key expired. Please renew the API key.", "");
        CHECK(refusal(speech) == std::pair{true, true});
        says(403, "The provided API key has an IP address restriction.", "API_KEY_IP_ADDRESS_BLOCKED");
        CHECK(refusal(speech) == std::pair{true, false});
        says(403, "Cloud Text-to-Speech API has not been used in project 1 before or it is disabled.", "SERVICE_DISABLED");
        CHECK(refusal(speech) == std::pair{true, false});
        says(400, "Invalid Value", "");
        CHECK(refusal(speech) == std::pair{false, false});
        says(503, "The service is currently unavailable.", "");
        CHECK(refusal(speech) == std::pair{false, false});
    }
    CHECK(key == "secret-key");
    CHECK(path == "/v1/voices?languageCode=en-US");  // (the key is not in the address)
    status = 200;
    answer = R"({"voices":[]})";
    CHECK_NOTHROW(askGoogleVoices(base, "secret-key"));
    google.stop();
    thread.join();
    CHECK(statusOf([&] { askGoogleVoices(base, "secret-key"); }) == 502);  // (out of reach)
}

TEST_CASE("Google asked by a client itself: the key is fetched once, and anew when the server has another")
{
    TempDir dir;
    ServerOptions opts;
    opts.google = std::make_shared<GoogleService>(dir.path, [](const std::string&, const std::string& t, const std::string&) { return GoogleService::Answer{t, "en"}; });
    TestServer srv(opts);
    srv.store.createUser("alice", "pw");
    SyncTarget target;
    target.kind = "remote";
    target.url = srv.url;
    target.username = "alice";
    target.token = HttpTransport::login(srv.url, "alice", "pw", "phone");
    GoogleAccess google(target);
    CHECK_FALSE(google.reserve(GoogleUse::Speech, 10));  // (no key)
    opts.google->setKey("the-first-key");
    CHECK(google.reserve(GoogleUse::Speech, 10) == "the-first-key");
    CHECK(google.usage().used == 10);
    CHECK(google.usage().limit == 3200000);
    CHECK(opts.google->used(GoogleUse::Speech) == 10);
    google.giveBack(GoogleUse::Speech, 4);
    CHECK(google.usage().used == 6);
    CHECK_FALSE(google.refused("the-first-key"));  // (there is no other)
    opts.google->setKey("the-second-key");
    CHECK(google.refused("the-first-key"));
    CHECK(google.reserve(GoogleUse::Speech, 1) == "the-second-key");
    opts.google->setKey("the-third-key");  // seen without Google's no
    CHECK(GoogleAccess(target).reserve(GoogleUse::Translate, 1) == "the-third-key");
    opts.google->setLimit(GoogleUse::Speech, 8);
    CHECK(statusOf([&] { google.reserve(GoogleUse::Speech, 5); }) == 429);
    // signed out: no longer
    HttpTransport(srv.url, target.token).logout();
    CHECK(statusOf([&] { google.reserve(GoogleUse::Speech, 1); }) == 401);
    CHECK_FALSE(google.refused("the-third-key"));
    CHECK_NOTHROW(google.giveBack(GoogleUse::Speech, 1));
}
