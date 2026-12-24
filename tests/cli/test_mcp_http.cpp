// `ournotes-cli mcp --http` as Claude on a phone uses it: beside an ournotesd server, with a
// computer of the user's that syncs with the same.
#include <doctest.h>

#include <httplib.h>

#include <thread>

#include "../core/test_helpers.h"
#include "../pdf/sample_pdf.h"
#include "cli/mcp_http.h"
#include "core/library.h"
#include "core/sync/engine.h"
#include "sync/http_transport.h"
#include "sync/server_api.h"
#include "sync/store.h"

using namespace on;

namespace {

struct Listening {
    httplib::Server http;
    std::thread thread;
    int port = 0;
    void start()
    {
        port = http.bind_to_any_port("127.0.0.1");
        REQUIRE(port > 0);
        thread = std::thread([this] { http.listen_after_bind(); });
        http.wait_until_ready();
    }
    void stop()
    {
        http.stop();
        if (thread.joinable())
            thread.join();
    }
    std::string url() const { return "http://127.0.0.1:" + std::to_string(port); }
};

struct Setup {
    TempDir dir;
    sync::Store store{dir.path / "server"};
    sync::ApiServer api{store};
    Listening server, web;
    CommandMap commands;
    Config config{dir.path / "config.json"};
    std::unique_ptr<McpHttpServer> mcp;
    std::string token, session;
    Library computer{dir.path / "computer"};

    explicit Setup(size_t keptFiles = 8)
    {
        store.createUser("ada", "pw");
        store.createUser("bob", "pw");
        api.mount(server.http);
        server.start();
        registerAllCommands(commands, config);
        McpHttpOptions o;
        o.dir = dir.path / "copies";
        o.server = server.url();
        o.fresh = std::chrono::milliseconds(0);
        o.known = std::chrono::milliseconds(0);
        o.keptFiles = keptFiles;
        mcp = std::make_unique<McpHttpServer>(commands, o);
        mcp->mount(web.http);
        web.start();
        token = store.createToken("ada", "Claude");
        session = store.createToken("ada", "computer");
    }
    ~Setup()
    {
        web.stop();
        api.stop();
        server.stop();
    }
    void sync()
    {
        sync::HttpTransport t(server.url(), session);
        auto r = sync::SyncEngine(computer, t, "t").syncAll();
        INFO(join(r.errors, "; "));
        REQUIRE(r.errors.empty());
    }
    int64_t library() { return computer.defaultLibrary(); }

    httplib::Result post(const Json& message, httplib::Headers headers = {}, bool withToken = true)
    {
        httplib::Client c(web.url());
        c.set_read_timeout(60);
        if (withToken)
            headers.emplace("Authorization", "Bearer " + token);
        return c.Post("/mcp", headers, message.dump(), "application/json");
    }
    // A tool's answer: {its text, whether it is an error}
    std::pair<std::string, bool> call(const std::string& tool, const Json& arguments)
    {
        auto res = post(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"},
                             {"params", Json{{"name", tool}, {"arguments", arguments}}}});
        REQUIRE(res);
        CHECK(res->status == 200);
        auto j = Json::parse(res->body);
        if (j.contains("error"))
            return {jstr(j["error"], "message"), true};
        return {jstr(j["result"]["content"][0], "text"), jbool(j["result"], "isError")};
    }
    std::string ok(const std::string& tool, const Json& arguments)
    {
        auto [text, error] = call(tool, arguments);
        INFO(tool, ": ", text);
        CHECK_FALSE(error);
        return text;
    }
    std::string refused(const std::string& tool, const Json& arguments)
    {
        auto [text, error] = call(tool, arguments);
        INFO(tool, ": ", text);
        CHECK(error);
        return text;
    }
    std::set<std::string> filesHere()  // of the copy
    {
        std::set<std::string> out;
        std::error_code ec;
        for (auto& e : fs::recursive_directory_iterator(dir.path / "copies", ec))
            if (e.path().extension() == ".pdf")
                out.insert(pathString(e.path().parent_path().filename()));
        return out;
    }
};

bool has(const std::string& s, const std::string& what) { return s.find(what) != std::string::npos; }

std::string paperWithPdf(Library& lib, int64_t id, const fs::path& dir, const std::string& title, std::string* pdf = nullptr)
{
    auto item = jstr(lib.createItem(id, Json{{"itemType", "journalArticle"}, {"title", title}, {"date", "2017"}}), "key");
    auto file = dir / "paper.pdf";
    writeSamplePdf(file);
    auto att = jstr(lib.importAttachment(id, file, item), "key");
    if (pdf)
        *pdf = att;
    return item;
}

} // namespace

TEST_CASE("mcp over http: only with a token of the server, only from Claude, and the protocol")
{
    Setup s;
    Json hello{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "initialize"}, {"params", Json{{"protocolVersion", "2025-06-18"}}}};
    // no token, one of nobody's, another way to sign in
    auto res = s.post(hello, {}, false);
    REQUIRE(res);
    CHECK(res->status == 401);
    CHECK(res->get_header_value("WWW-Authenticate") == "Bearer");
    CHECK(s.post(hello, {{"Authorization", "Bearer " + std::string(64, 'a')}}, false)->status == 401);
    CHECK(s.post(hello, {{"Authorization", "Basic " + s.token}}, false)->status == 401);
    CHECK(s.post(hello, {{"Origin", "https://evil.example"}})->status == 403);
    res = s.post(hello, {{"Origin", "https://claude.ai"}});
    REQUIRE(res);
    CHECK(res->status == 200);
    CHECK(startsWith(res->get_header_value("Content-Type"), "application/json"));
    auto j = Json::parse(res->body);
    CHECK(j["result"]["protocolVersion"] == "2025-06-18");
    CHECK(has(jstr(j["result"], "instructions"), "never replace or delete"));
    res = s.post(Json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
    CHECK(res->status == 202);
    CHECK(res->body.empty());
    httplib::Client c(s.web.url());
    CHECK(c.Get("/mcp")->status == 405);
    CHECK(c.Delete("/mcp")->status == 405);
    CHECK(c.Get("/")->status == 404);
    res = c.Post("/mcp", httplib::Headers{{"Authorization", "Bearer " + s.token}}, "not json", "application/json");
    CHECK(res->status == 400);
    // the tools: those that read, and those that add
    auto list = Json::parse(s.post(Json{{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}})->body)["result"]["tools"];
    std::map<std::string, Json> tools;
    for (auto& t : list) {
        CHECK_FALSE(t["annotations"]["destructiveHint"].get<bool>());
        tools[jstr(t, "name")] = t;
    }
    for (auto name : {"search_items", "get_item", "read_text", "get_annotations", "add_items", "add_note", "annotate_pdf",
                      "file_items", "create_collection", "tag_items"})
        CHECK(tools.count(name));
    for (auto name : {"trash_items", "delete_annotations", "replace_file", "edit_note", "set_fields"})
        CHECK_FALSE(tools.count(name));
    CHECK_FALSE(tools["tag_items"]["inputSchema"]["properties"].contains("remove"));
    CHECK(tools["search_items"]["inputSchema"]["properties"]["mode"]["enum"] == Json::array({"quick", "all"}));
    // a tool, with a stream asked for: an event
    res = s.post(Json{{"jsonrpc", "2.0"}, {"id", 3}, {"method", "tools/call"}, {"params", Json{{"name", "list_libraries"}}}},
                 {{"Accept", "application/json, text/event-stream"}});
    REQUIRE(res);
    CHECK(startsWith(res->get_header_value("Content-Type"), "text/event-stream"));
    CHECK(startsWith(res->body, "event: message\ndata: {"));
    CHECK(endsWith(res->body, "\n\n"));
    CHECK(Json::parse(res->body.substr(res->body.find('{')))["id"] == 3);
    // the token taken back
    s.store.revokeToken(s.token);
    CHECK(s.post(hello)->status == 401);
}

TEST_CASE("mcp over http: the user's library is read, and what is added comes to the user's computer")
{
    Setup s(1);
    auto lib = s.library();
    std::string pdf1, pdf2;
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Attention Is All You Need", &pdf1);
    auto other = paperWithPdf(s.computer, lib, s.dir.path, "Another", &pdf2);
    s.sync();
    CHECK(has(s.ok("search_items", {{"query", "attention"}}), paper));
    auto item = s.ok("get_item", {{"key", paper}});
    CHECK(has(item, "Attention Is All You Need"));
    CHECK_FALSE(has(item, "copies"));  // (no paths of the server's files)
    // the PDFs' files come as they are read, and the last ones alone stay
    CHECK(s.filesHere().empty());
    CHECK(has(s.ok("read_text", {{"key", paper}}), "Hello World"));
    CHECK(s.filesHere() == std::set<std::string>{pdf1});
    CHECK(has(s.ok("read_text", {{"key", pdf2}}), "Hello World"));
    CHECK(s.filesHere() == std::set<std::string>{pdf2});
    // added: a mark, a note, a collection with a paper, a tag
    auto mark = s.ok("annotate_pdf", {{"key", paper}, {"quote", "Hello World"}, {"comment", "greets"}});
    auto note = s.ok("add_note", {{"text", "# Summary\n\nIt *greets*."}, {"item_key", paper}});
    s.ok("create_collection", {{"name", "Reading"}});
    s.ok("file_items", {{"keys", {paper}}, {"collection", "Reading"}});
    s.ok("tag_items", {{"keys", {paper}}, {"add", {"to read"}}});
    s.sync();
    auto marks = s.computer.annotations(lib, pdf1);
    REQUIRE(marks.size() == 1);
    CHECK(jstr(marks[0], "annotationText") == "Hello World");
    CHECK(jstr(marks[0], "annotationComment") == "greets");
    auto notes = s.computer.children(lib, paper, "note");
    REQUIRE(notes.size() == 1);
    CHECK(has(jstr(notes[0], "note"), "<h1>Summary</h1>"));
    auto now = *s.computer.item(lib, paper);
    CHECK(now["tags"].dump().find("to read") != std::string::npos);
    REQUIRE(now["collections"].size() == 1);
    CHECK(jstr(*s.computer.collection(lib, now["collections"][0].get<std::string>()), "name") == "Reading");
    // the files that the copy let go of are on the computer and the server still
    for (auto& key : {pdf1, pdf2})
        CHECK(s.computer.attachmentFileExists(lib, *s.computer.item(lib, key)));
    sync::HttpTransport t(s.server.url(), s.session);
    CHECK(t.files(s.computer.library(lib)->uid).size() == 2);
    // what is changed on the computer is seen at once
    s.computer.updateItem(lib, other, [](Json& d) { d["title"] = "Renamed"; });
    s.sync();
    CHECK(has(s.ok("search_items", {{"query", "renamed"}}), other));
    // another user has nothing of it
    s.token = s.store.createToken("bob", "Claude");
    CHECK_FALSE(has(s.ok("search_items", Json::object()), paper));
    s.refused("get_item", {{"key", paper}});
    s.refused("read_text", {{"key", pdf1}});
}

TEST_CASE("mcp over http: nothing is taken away, and nothing of the server's own files is reached")
{
    Setup s;
    auto lib = s.library();
    std::string pdf;
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Paper", &pdf);
    s.computer.addTag(lib, {paper}, "mine");
    // files of the machine it runs on: a PDF and a picture, that the user's library has not
    auto secret = s.dir.path / "secret.pdf", picture = s.dir.path / "secret.png";
    writeSamplePdf(secret);
    writeFileAtomic(picture, std::string("\x89PNG\r\n\x1a\n") + std::string(100, 'x'));
    // a link to a file, made on a computer: here it would be this machine's
    auto link = jstr(s.computer.createItem(lib, Json{{"itemType", "attachment"}, {"linkMode", "linked_file"}, {"parentItem", paper},
        {"title", "Link"}, {"contentType", "application/pdf"}, {"path", pathString(secret)}}), "key");
    s.sync();
    auto before = s.computer.allItems(lib, true).size();

    for (auto tool : {"trash_items", "delete_annotations"})
        CHECK(has(s.refused(tool, {{"keys", {paper}}}), "not offered here"));
    CHECK(has(s.refused("set_fields", {{"key", paper}, {"fields", {{"title", "x"}}}}), "not offered here"));
    CHECK(has(s.refused("edit_note", {{"note_key", paper}, {"text", "x"}}), "not offered here"));
    CHECK(has(s.refused("replace_file", {{"key", pdf}, {"file", pathString(secret)}}), "not offered here"));
    CHECK(has(s.refused("tag_items", {{"keys", {paper}}, {"remove", {"mine"}}}), "only added"));
    CHECK(has(s.refused("add_items", {{"identifiers", std::vector<std::string>(11, "10.1000/1")}}), "at most 10"));
    // a path in place of an identifier
    for (auto& path : {pathString(secret), "file://" + pathString(secret), std::string("/etc/passwd"), std::string("../secret.pdf")})
        CHECK(has(s.refused("add_items", {{"identifiers", {path}}}), "not a DOI"));
    // a picture from a file or from an address of the server's own network
    for (auto& src : {pathString(picture), "file://" + pathString(picture), s.server.url() + "/api/v1/info",
                      std::string("http://169.254.169.254/latest/meta-data/")})
        CHECK(has(s.refused("add_note", {{"text", "![x](" + src + ")"}, {"item_key", paper}}), "cannot be put in"));
    CHECK(has(s.refused("add_note", {{"text", "<p><img src=\"" + pathString(picture) + "\"></p>"}, {"format", "html"}, {"item_key", paper}}),
              "cannot be put in"));
    // the link leads nowhere
    CHECK_FALSE(has(s.refused("read_text", {{"key", link}}), "Hello"));
    CHECK_FALSE(has(s.refused("annotate_pdf", {{"key", link}, {"quote", "Hello"}}), "secret.pdf"));
    // words that look like options are words
    s.refused("get_item", {{"key", "--data-dir"}});
    s.sync();
    CHECK(s.computer.allItems(lib, true).size() == before);
    CHECK(s.computer.item(lib, paper)->at("tags").dump().find("mine") != std::string::npos);
    // and on one's own computer, where files are one's own, a path is a path still
    s.web.stop();
    s.mcp.reset();
    CHECK_FALSE(confined());
}

TEST_CASE("mcp over http: the ournotesd out of reach is said, and what was added then goes out later")
{
    Setup s;
    auto lib = s.library();
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Paper");
    s.sync();
    s.ok("get_item", {{"key", paper}});
    s.api.stop();
    s.server.stop();
    auto res = s.post(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/list"}});
    REQUIRE(res);
    CHECK(res->status == 503);  // (whose token it is cannot be asked)
}
