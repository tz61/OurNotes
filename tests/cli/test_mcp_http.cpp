// `ournotes-cli mcp --http` as Claude on a phone uses it: beside an ournotesd server, with a
// computer of the user's that syncs with the same.
#include <doctest.h>

#include <httplib.h>

#include <functional>
#include <iostream>
#include <sstream>
#include <thread>

#include "../core/test_helpers.h"
#include "../pdf/sample_pdf.h"
#include "cli/mcp_http.h"
#include "core/hash.h"
#include "core/login_link.h"
#include "core/fulltext.h"
#include "core/library.h"
#include "core/reading_log.h"
#include "core/sync/engine.h"
#include "sync/google_service.h"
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

    explicit Setup(size_t keptFiles = 8, const std::string& links = {}, bool readAhead = false, const std::string& address = {})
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
        o.links = links;
        o.readAhead = readAhead;
        o.settle = std::chrono::milliseconds(50);
        o.address = address;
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
    CHECK(has(jstr(j["result"], "instructions"), "undo_change puts it back"));
    res = s.post(Json{{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}});
    CHECK(res->status == 202);
    CHECK(res->body.empty());
    httplib::Client c(s.web.url());
    CHECK(c.Get("/mcp")->status == 405);
    CHECK(c.Delete("/mcp")->status == 405);
    CHECK(c.Get("/")->status == 404);
    res = c.Post("/mcp", httplib::Headers{{"Authorization", "Bearer " + s.token}}, "not json", "application/json");
    CHECK(res->status == 400);
    // the tools: those that read, those that add, and those whose doing can be put back
    auto list = Json::parse(s.post(Json{{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}})->body)["result"]["tools"];
    std::map<std::string, Json> tools;
    for (auto& t : list) {
        tools[jstr(t, "name")] = t;
    }
    for (auto name : {"search_items", "get_item", "read_text", "get_annotations", "add_items", "add_note", "annotate_pdf",
                      "file_items", "create_collection", "tag_items", "list_changes", "view_page", "reading_time",
                      "search_text", "get_outline", "add_related"}) {
        REQUIRE(tools.count(name));
        CHECK_FALSE(tools[name]["annotations"]["destructiveHint"].get<bool>());
    }
    for (auto name : {"edit_note", "set_fields", "edit_annotation", "delete_annotations", "undo_change"}) {
        REQUIRE(tools.count(name));
        CHECK(tools[name]["annotations"]["destructiveHint"].get<bool>());  // (Claude asks the user first)
        CHECK_FALSE(tools[name]["annotations"]["readOnlyHint"].get<bool>());
    }
    for (auto name : {"trash_items", "replace_file"})
        CHECK_FALSE(tools.count(name));
    CHECK_FALSE(tools["tag_items"]["inputSchema"]["properties"].contains("remove"));
    // (Gemini takes no object, however deep in a tool's arguments, that does not say what is in it)
    std::function<void(const std::string&, const Json&)> told = [&](const std::string& where, const Json& schema) {
        CAPTURE(where);
        if (jstr(schema, "type") == "object" && where.find('/') != std::string::npos)
            CHECK((schema.contains("properties") && !schema["properties"].empty()));
        if (jstr(schema, "type") == "array") {
            REQUIRE(schema.contains("items"));
            told(where + "/items", schema["items"]);
        }
        if (schema.contains("properties"))
            for (auto& [name, p] : schema["properties"].items()) {
                CHECK_FALSE(jstr(p, "description").empty());
                told(where + "/" + name, p);
            }
    };
    for (auto& [name, t] : tools)
        told(name, t["inputSchema"]);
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

    CHECK(has(s.refused("trash_items", {{"keys", {paper}}}), "not offered here"));
    // of what can be changed, nothing that is an item, a file or its name is lost by it
    for (auto& key : {paper, pdf})
        CHECK(has(s.refused("delete_annotations", {{"keys", {key}}}), "is not an annotation"));
    CHECK(has(s.refused("set_fields", {{"key", pdf}, {"fields", {{"title", "x"}}}}), "is a file"));
    for (auto field : {"deleted", "key", "parentItem", "itemType", "filename", "path", "linkMode"})
        CHECK(has(s.refused("set_fields", {{"key", paper}, {"fields", {{field, "1"}}}}), "has no field"));
    CHECK(has(s.refused("edit_note", {{"note_key", paper}, {"text", "x"}}), "is not a note"));
    CHECK(has(s.refused("edit_annotation", {{"key", pdf}, {"comment", "x"}}), "is no annotation"));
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

TEST_CASE("mcp over http: notes, fields and annotations are changed, and what was there is put back")
{
    Setup s;
    auto lib = s.library();
    std::string pdf;
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Atention Is All You Ned", &pdf);
    const std::string mine = "<div data-schema-version=\"9\"><p>My <span style=\"color: #ff6666\">red</span> words</p></div>";
    auto note = jstr(s.computer.createNote(lib, mine, paper), "key");
    s.sync();
    auto mark = trim(s.ok("annotate_pdf", {{"key", paper}, {"quote", "Hello World"}, {"comment", "greets"}, {"color", "red"}})).substr(0, 8);
    CHECK(Json::parse(s.ok("list_changes", Json::object())).size() == 1);  // (what is added is one)
    s.sync();
    auto had = *s.computer.item(lib, mark);
    auto number = [](const std::string& answer) {
        auto at = answer.find("(change ");
        REQUIRE(at != std::string::npos);
        return std::stoi(answer.substr(at + 8));
    };
    auto noteNow = [&] { s.sync(); return jstr(*s.computer.item(lib, note), "note"); };
    auto titleNow = [&] { s.sync(); return jstr(*s.computer.item(lib, paper), "title"); };

    // each comes to the user's computer, and back again
    auto c1 = number(s.ok("set_fields", {{"key", paper}, {"fields", {{"title", "Attention Is All You Need"}, {"date", "2017-06-12"}}}}));
    CHECK(titleNow() == "Attention Is All You Need");
    auto c2 = number(s.ok("edit_note", {{"note_key", note}, {"text", "All *new*"}}));
    CHECK(has(noteNow(), "<em>new</em>"));
    CHECK_FALSE(has(noteNow(), "red"));
    auto c3 = number(s.ok("edit_annotation", {{"key", mark}, {"comment", ""}, {"color", "blue"}}));
    s.sync();
    CHECK(jstr(*s.computer.item(lib, mark), "annotationComment").empty());
    CHECK(jstr(*s.computer.item(lib, mark), "annotationColor") != jstr(had, "annotationColor"));
    CHECK(jstr(*s.computer.item(lib, mark), "annotationText") == "Hello World");
    auto c4 = number(s.ok("delete_annotations", {{"keys", {mark}}}));
    s.sync();
    CHECK_FALSE(s.computer.item(lib, mark));
    CHECK(std::vector<int>{c1, c2, c3, c4} == std::vector<int>{2, 3, 4, 5});
    auto list = Json::parse(s.ok("list_changes", Json::object()));
    REQUIRE(list.size() == 5);
    CHECK(list[0]["change"] == 5);
    CHECK(list[0]["objects"][0]["deleted"] == true);
    CHECK(list[0]["objects"][0]["name"] == "Hello World");
    CHECK(list[2]["objects"][0]["fields"]["note"]["before"] == "My red words");
    CHECK(list[3]["objects"][0]["fields"]["title"]["before"] == "Atention Is All You Ned");
    CHECK(list[3]["objects"][0]["fields"].size() == 2);
    CHECK(Json::parse(s.ok("list_changes", {{"limit", 1}})).size() == 1);

    CHECK(number(s.ok("undo_change", {{"change", c4}})) == 6);
    s.ok("undo_change", {{"change", c3}});
    s.sync();
    REQUIRE(s.computer.item(lib, mark));  // the same annotation, as it was
    auto again = *s.computer.item(lib, mark);
    for (auto name : {"annotationType", "annotationText", "annotationComment", "annotationColor", "annotationSortIndex", "annotationPosition",
                      "parentItem", "dateAdded"})
        CHECK(again.value(name, Json()) == had.value(name, Json()));
    s.ok("undo_change", {{"change", c2}});
    CHECK(noteNow() == mine);
    s.ok("undo_change", {{"change", c1}});
    CHECK(titleNow() == "Atention Is All You Ned");
    CHECK(jstr(*s.computer.item(lib, paper), "date") == "2017");
    CHECK(has(s.refused("undo_change", {{"change", c1}}), "already"));
    CHECK(has(s.refused("undo_change", {{"change", 99}}), "no change 99"));
    s.refused("undo_change", Json::object());
    // an undo is undone too: of a deletion, the annotation is deleted again
    s.ok("undo_change", {{"change", 6}, {"anyway", true}});
    s.sync();
    CHECK_FALSE(s.computer.item(lib, mark));

    // what the user wrote since is not written over, unless that is what is wanted
    auto c = number(s.ok("edit_note", {{"note_key", note}, {"text", "Claude's"}}));
    s.sync();
    s.computer.updateItem(lib, note, [](Json& d) { d["note"] = "<p>Mine, later</p>"; });
    s.computer.addTag(lib, {note}, "kept");
    s.sync();
    CHECK(has(s.refused("undo_change", {{"change", c}}), "changed again since"));
    CHECK(noteNow() == "<p>Mine, later</p>");
    auto over = number(s.ok("undo_change", {{"change", c}, {"anyway", true}}));
    CHECK(noteNow() == mine);
    CHECK(has(s.computer.item(lib, note)->at("tags").dump(), "kept"));
    s.ok("undo_change", {{"change", over}});
    CHECK(noteNow() == "<p>Mine, later</p>");

    // nothing changed is no change; a mistake neither
    auto count = Json::parse(s.ok("list_changes", {{"limit", 200}})).size();
    CHECK_FALSE(has(s.ok("set_fields", {{"key", paper}, {"fields", {{"date", "2017"}}}}), "(change"));
    s.refused("edit_note", {{"note_key", "ZZZZZZZZ"}, {"text", "x"}});
    s.refused("edit_annotation", {{"key", mark}});
    CHECK(Json::parse(s.ok("list_changes", {{"limit", 200}})).size() == count);
    // a long note is read in parts, and not replaced by some of it, but added to
    s.computer.updateItem(lib, note, [](Json& d) { d["note"] = "<p>" + std::string(130000, 'x') + "</p>"; });
    s.sync();
    CHECK(has(s.ok("read_text", {{"key", note}}), "it goes on; next_offset: 60000"));
    CHECK(has(s.ok("read_text", {{"key", note}, {"offset", 120000}}), "(characters 120000-130000 of the note's 130000: its end)"));
    CHECK(has(s.refused("edit_note", {{"note_key", note}, {"text", "short"}}), "leaves out 1 of the note's 1 paragraphs (100% of its 130000 bytes)"));
    s.ok("edit_note", {{"note_key", note}, {"text", "the end"}, {"append", true}});
    CHECK(noteNow().size() > 130000);
    CHECK(has(noteNow(), "the end"));
    // the PDF was never touched
    CHECK(s.computer.attachmentFileExists(lib, *s.computer.item(lib, pdf)));
    // a text box's text, smaller, and the box with it
    auto box = jstr(s.computer.createItem(lib, Json{{"itemType", "annotation"}, {"parentItem", jstr(had, "parentItem")}, {"annotationType", "text"},
                                                    {"annotationComment", "In the margin"},
                                                    {"annotationPosition", Json{{"pageIndex", 0}, {"fontSize", 14}, {"rotation", 0},
                                                                                {"rects", Json::array({Json::array({100, 500, 240, 528})})}}}}), "key");
    s.sync();
    number(s.ok("edit_annotation", {{"key", box}, {"text_size", 7}}));
    CHECK(has(s.ok("get_annotations", {{"key", jstr(had, "parentItem")}}), "\"textSize\":7"));
    s.sync();
    CHECK((*s.computer.item(lib, box))["annotationPosition"]["rects"][0] == Json::array({100.0, 514.0, 170.0, 528.0}));
    s.refused("edit_annotation", {{"key", mark}, {"text_size", 7}});
    // another user sees none of these
    s.token = s.store.createToken("bob", "Claude");
    CHECK(s.ok("list_changes", Json::object()) == "[]\n");
    CHECK(has(s.refused("undo_change", {{"change", 1}}), "no change 1"));
}

TEST_CASE("mcp over http: a page is seen, a place on it marked, and put into a note as a picture")
{
    Setup s;
    auto lib = s.library();
    std::string pdf;
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Paper", &pdf);
    s.sync();
    auto look = [&](const Json& arguments) {
        auto res = s.post(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "tools/call"}, {"params", Json{{"name", "view_page"}, {"arguments", arguments}}}});
        REQUIRE(res);
        auto content = Json::parse(res->body)["result"]["content"];
        REQUIRE(content.size() == 2);
        CHECK(content[0]["type"] == "image");
        CHECK(content[0]["mimeType"] == "image/jpeg");
        CHECK(startsWith(jstr(content[0], "data"), "/9j/"));  // (a JPEG's first bytes)
        CHECK(jstr(content[0], "data").size() % 4 == 0);
        CHECK(jstr(content[0], "data").size() < 140000);
        CHECK_FALSE(has(jstr(content[1], "text"), "ournotes-page"));
        return jstr(content[1], "text");
    };
    auto whole = look({{"key", paper}});
    CHECK(has(whole, "Page 1 of 1, 612 by 792 points."));
    CHECK(has(whole, "x 0 to 612, y 0 to 792"));
    CHECK(has(look({{"key", pdf}, {"page", 1}, {"area", {60, 70, 400, 140}}}), "x 60 to 400, y 70 to 140"));
    CHECK(s.filesHere() == std::set<std::string>{pdf});
    CHECK(has(s.refused("view_page", {{"key", paper}, {"page", 2}}), "no page 2"));
    CHECK(has(s.refused("view_page", {{"key", paper}, {"area", {1, 2, 3}}}), "four numbers"));
    CHECK(has(s.refused("view_page", {{"key", paper}, {"area", {0, 0, 5000, 5000}}}), "off the page"));
    // an area marked is an annotation as the app's own, and is seen by its key
    auto area = trim(s.ok("annotate_pdf", {{"key", paper}, {"type", "area"}, {"page", 1}, {"area", {60, 70, 400, 140}}, {"comment", "the title"}})).substr(0, 8);
    CHECK(has(s.refused("annotate_pdf", {{"key", paper}, {"type", "area"}, {"page", 1}}), "area"));
    CHECK(has(s.refused("annotate_pdf", {{"key", paper}, {"type", "area"}, {"area", {60, 70, 400, 140}}}), "page"));
    CHECK(has(s.refused("annotate_pdf", {{"key", paper}}), "quote"));
    CHECK(has(look({{"key", area}}), "x 42 to 418"));
    s.sync();
    auto mark = *s.computer.item(lib, area);
    CHECK(jstr(mark, "annotationType") == "image");
    CHECK(jstr(mark, "annotationComment") == "the title");
    CHECK(mark["annotationPosition"]["rects"][0] == Json::array({60.0, 652.0, 400.0, 722.0}));
    // a place of the page in a note: the note's own picture, that comes to the computer with it
    auto note = trim(s.ok("add_note", {{"text", "# Figures\n\n![The *title*](pdf:" + paper + "?page=1&area=60,70,400,140)\n\nand all of it:\n\n![](pdf:" + pdf + "?page=1)"},
                                       {"item_key", paper}})).substr(0, 8);
    s.sync();
    auto html = jstr(*s.computer.item(lib, note), "note");
    INFO(html);
    CHECK_FALSE(has(html, "pdf:"));
    CHECK(has(html, "width=\"453\""));
    CHECK(has(html, "width=\"816\""));
    auto pictures = s.computer.children(lib, note, "attachment");
    REQUIRE(pictures.size() == 2);
    for (auto& p : pictures) {
        CHECK(jstr(p, "linkMode") == "embedded_image");
        CHECK(has(html, "data-attachment-key=\"" + jstr(p, "key") + "\""));
        REQUIRE(s.computer.attachmentFileExists(lib, p));
        CHECK(startsWith(readFile(s.computer.attachmentFile(lib, p)), "\x89PNG"));
    }
    s.ok("edit_note", {{"note_key", note}, {"text", "![again](pdf:" + pdf + "?page=1&area=60,70,400,140)"}, {"append", true}});
    s.sync();
    CHECK(s.computer.children(lib, note, "attachment").size() == 3);
    CHECK(jstr(*s.computer.item(lib, note), "note").size() > html.size());
    // what is none
    for (auto& bad : {pdf + "?page=9", pdf, pdf + "?page=1&area=1,2", pdf + "?page=1&file=/etc/passwd", std::string("ZZZZZZZZ?page=1"),
                      note + "?page=1", std::string("/etc/passwd?page=1")})
        s.refused("add_note", {{"text", "![x](pdf:" + bad + ")"}, {"item_key", paper}});
    s.sync();
    CHECK(s.computer.children(lib, paper, "note").size() == 1);
    // no picture is left behind where it runs
    std::error_code ec;
    int left = 0;
    for (auto& e : fs::directory_iterator(fs::temp_directory_path(), ec))
        left += startsWith(pathString(e.path().filename()), "ournotes-page-");
    CHECK(left == 0);
    // another user's PDF is none
    s.token = s.store.createToken("bob", "Claude");
    s.refused("view_page", {{"key", pdf}});
}

TEST_CASE("mcp over http: how long was read, by day and by paper, on all devices")
{
    Setup s;
    auto lib = s.library();
    auto uid = s.computer.library(lib)->uid;
    std::string pdf1, pdf2;
    auto one = paperWithPdf(s.computer, lib, s.dir.path, "First Paper", &pdf1), two = paperWithPdf(s.computer, lib, s.dir.path, "Second", &pdf2);
    auto at = [](const char* iso) { return isoToEpoch(iso); };
    // two on the computer; one on the phone at the same time as the second; one a day later
    recordReadingSession(s.computer, lib, "20261220", "pc", "desk", {at("2026-12-20T10:00:00Z"), at("2026-12-20T10:30:00Z"), uid, pdf1, one, "First Paper", {}});
    recordReadingSession(s.computer, lib, "20261220", "pc", "desk", {at("2026-12-20T11:00:00Z"), at("2026-12-20T11:20:00Z"), uid, pdf2, two, "Second", {}});
    recordReadingSession(s.computer, lib, "20261220", "ph", "phone", {at("2026-12-20T11:10:00Z"), at("2026-12-20T11:40:00Z"), uid, pdf1, one, "First Paper", {}});
    recordReadingSession(s.computer, lib, "20261221", "pc", "desk", {at("2026-12-21T09:00:00Z"), at("2026-12-21T09:05:00Z"), uid, pdf2, two, "Second", {}});
    s.computer.updateItem(lib, two, [](Json& d) { d["title"] = "Second Paper"; });
    s.sync();
    auto read = [&](const Json& arguments) { return Json::parse(s.ok("reading_time", arguments)); };
    auto all = read({{"from", "2026-12-20"}, {"to", "2026-12-21"}});
    CHECK(all["seconds"] == 4500);  // (what was read on two at once counts once)
    REQUIRE(all["papers"].size() == 2);
    CHECK(all["papers"][0]["key"] == one);
    CHECK(all["papers"][0]["seconds"] == 3600);
    CHECK(all["papers"][1]["seconds"] == 1500);
    CHECK(all["papers"][1]["title"] == "Second Paper");  // (as it is called now)
    REQUIRE(all["days"].size() == 2);
    CHECK(all["days"][0]["date"] == "2026-12-20");
    CHECK(all["days"][0]["seconds"] == 4200);
    CHECK(all["papers_total"] == 2);
    CHECK(all["days_total"] == 2);
    CHECK_FALSE(all.contains("next_offset"));
    CHECK(all["days"][0]["papers"][0] == Json{{"key", one}, {"seconds", 3600}, {"sessions", 2}});
    CHECK_FALSE(all["days"][0].contains("sessions"));  // (when each was: only asked for)
    auto when = read({{"from", "2026-12-20"}, {"to", "2026-12-21"}, {"sessions", true}});
    CHECK(when["days"][0]["sessions"][2]["device"] == "phone");
    CHECK(when["seconds"] == 4500);
    CHECK(read({{"from", "2026-12-21"}, {"to", "2026-12-21"}})["seconds"] == 300);
    CHECK(read({{"key", two}})["seconds"] == 1500);  // (one paper: whenever it was)
    CHECK(read({{"key", pdf1}})["seconds"] == 3600);
    CHECK(read({{"from", "2020-01-01"}, {"to", "2020-02-01"}})["days"].empty());
    CHECK(has(s.refused("reading_time", {{"from", "yesterday"}}), "YYYY-MM-DD"));
    // notes: a paper's with the paper; one under no item by itself, as it is called now
    auto child = jstr(s.computer.createNote(lib, "<p>On it</p>", two), "key"), plan = jstr(s.computer.createNote(lib, "<p>Plan, as it is now</p>"), "key");
    recordReadingSession(s.computer, lib, "20261222", "pc", "desk", {at("2026-12-22T09:00:00Z"), at("2026-12-22T09:10:00Z"), uid, pdf2, two, "Second", {}});
    recordReadingSession(s.computer, lib, "20261222", "pc", "desk", {at("2026-12-22T09:10:00Z"), at("2026-12-22T09:14:00Z"), uid, child, two, "On it", {}, true});
    recordReadingSession(s.computer, lib, "20261222", "ph", "phone", {at("2026-12-22T10:00:00Z"), at("2026-12-22T10:02:00Z"), uid, plan, plan, "Plan", {}, true});
    s.sync();
    auto notes = read({{"from", "2026-12-22"}, {"to", "2026-12-22"}});
    CHECK(notes["seconds"] == 960);
    REQUIRE(notes["papers"].size() == 2);
    CHECK(notes["papers"][0]["key"] == two);
    CHECK(notes["papers"][0]["seconds"] == 840);
    CHECK(notes["papers"][0]["note_seconds"] == 240);
    CHECK(notes["papers"][1]["key"] == plan);
    CHECK(notes["papers"][1]["title"] == "Plan, as it is now");
    CHECK_FALSE(all["papers"][0].contains("note_seconds"));
    // months of it, more than one answer holds: the papers, then the days, each once
    for (int d = 1; d <= 28; ++d) {
        auto day = std::string("202611") + (d < 10 ? "0" : "") + std::to_string(d);
        auto noon = at("2026-11-01T12:00:00Z") + (d - 1) * 86400;
        for (int i = 0; i < 60; ++i)
            recordReadingSession(s.computer, lib, day, "pc", "desk", {noon + i * 600, noon + i * 600 + 60, uid, i % 2 ? pdf1 : pdf2, i % 2 ? one : two, "First Paper", {}});
    }
    s.sync();
    Json ask{{"from", "2026-11-01"}, {"to", "2026-12-21"}, {"sessions", true}};
    std::vector<std::string> dates;
    size_t papers = 0, parts = 0;
    for (bool more = true; more && parts < 20; ++parts) {
        auto text = s.ok("reading_time", ask);
        CHECK(text.size() < 60500);
        auto j = Json::parse(text);
        CHECK(j["seconds"] == 28 * 60 * 60 + 4500);
        papers += j["papers"].size();
        for (auto& d : j["days"])
            dates.push_back(jstr(d, "date"));
        more = j.contains("next_offset");
        if (more)
            ask["offset"] = j["next_offset"];
    }
    CHECK(parts > 1);
    CHECK(papers == 2);
    CHECK(dates.size() == 30);
    CHECK(std::set<std::string>(dates.begin(), dates.end()).size() == 30);
    ask.erase("offset");
    ask.erase("sessions");
    CHECK(read(ask)["days"].size() == 30);  // (without when each was: all at once)
    s.token = s.store.createToken("bob", "Claude");  // another user's is none
    CHECK(read({{"from", "2026-12-20"}, {"to", "2026-12-21"}})["seconds"] == 0);
}

TEST_CASE("mcp over http: an annotation with a picture is not deleted, and one whose PDF is gone not put back")
{
    Setup s;
    auto lib = s.library();
    std::string pdf;
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Paper", &pdf);
    auto picture = jstr(s.computer.storeAnnotationPicture(lib, pdf, std::string("\x89PNG\r\n\x1a\n") + std::string(50, 'x'), "p.png"), "key");
    auto withPicture = jstr(s.computer.createItem(lib, Json{{"itemType", "annotation"}, {"annotationType", "image"}, {"parentItem", pdf},
        {"annotationPicture", picture}, {"annotationPageLabel", "1"}, {"annotationSortIndex", "00000|000000|00000"},
        {"annotationPosition", Json{{"pageIndex", 0}, {"rects", Json::array({Json::array({10, 10, 50, 50})})}}}}), "key");
    s.sync();
    auto mark = s.ok("annotate_pdf", {{"key", paper}, {"quote", "Hello World"}}).substr(0, 8);
    CHECK(has(s.refused("delete_annotations", {{"keys", {mark, withPicture}}, {"users_own", true}}), "has a picture"));
    s.sync();
    CHECK(s.computer.item(lib, mark));
    CHECK(s.computer.item(lib, withPicture));
    CHECK(s.computer.attachmentFileExists(lib, *s.computer.item(lib, picture)));
    s.ok("delete_annotations", {{"keys", {mark}}});
    s.sync();
    s.computer.eraseItems(lib, {paper});
    s.sync();
    CHECK(has(s.refused("undo_change", {{"change", 2}}), "cannot be put back"));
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

// --- ournotes-cli and the server it is signed in to ------------------------------------------

namespace {

struct Terminal {  // ournotes-cli with a configuration and a library of its own
    TempDir dir;
    Library lib{dir.path / "data"};
    Config config{dir.path / "config.json"};
    CommandMap commands;
    Terminal() { registerAllCommands(commands, config); }
    std::pair<int, std::string> run(std::vector<std::string> words, const std::string& input = {})
    {
        words.insert(words.begin(), "ournotes-cli");
        std::vector<char*> argv;
        for (auto& w : words)
            argv.push_back(w.data());
        Args args((int)argv.size(), argv.data());
        std::ostringstream out;
        std::istringstream in(input);
        auto *oldOut = std::cout.rdbuf(out.rdbuf()), *oldErr = std::cerr.rdbuf(out.rdbuf());
        auto* oldIn = std::cin.rdbuf(in.rdbuf());
        int code = 0;
        try {
            code = commands.at(args.command)(lib, args);
        } catch (const std::exception& e) {
            out << "error: " << e.what() << "\n";
            code = 1;
        }
        std::cout.rdbuf(oldOut);
        std::cerr.rdbuf(oldErr);
        std::cin.rdbuf(oldIn);
        return {code, out.str()};
    }
};

struct SyncServer {
    TempDir dir;
    sync::Store store{dir.path / "server"};
    std::shared_ptr<sync::GoogleService> google;
    Listening web;
    sync::ApiServer api;
    static sync::ServerOptions with(std::shared_ptr<sync::GoogleService> google)
    {
        sync::ServerOptions o;
        o.google = std::move(google);
        return o;
    }
    SyncServer()
        : google(std::make_shared<sync::GoogleService>(
              dir.path,
              [](const std::string& key, const std::string& text, const std::string&) {
                  if (key != "the-users-key")
                      throw sync::GoogleError("Google does not translate: API key not valid.", true, true);
                  return sync::GoogleTranslation{text, "en"};
              },
              [](const std::string& key) {
                  throw sync::GoogleError("Google does not speak: the API is not enabled.", true, key != "the-users-key");
              })),
          api(store, with(google))
    {
        store.createUser("ada", "pw");
        api.mount(web.http);
        web.start();
    }
    ~SyncServer()
    {
        api.stop();
        web.stop();
    }
};

} // namespace

TEST_CASE("cli: a device signed in signs another one in with a link")
{
    SyncServer server;
    Terminal laptop, desk;
    auto [none, noneOut] = laptop.run({"login-code"});
    CHECK(none == 1);
    CHECK(noneOut.find("add-server") != std::string::npos);
    REQUIRE(laptop.run({"add-server", server.web.url(), "--user", "ada", "--password", "pw"}).first == 0);

    auto [code, out] = laptop.run({"login-code"});
    INFO(out);
    CHECK(code == 0);
    CHECK(out.find("\xe2\x96\x88") != std::string::npos);  // (the QR code)
    CHECK(out.find("within 10 minutes") != std::string::npos);
    CHECK(out.find("this computer") != std::string::npos);  // (127.0.0.1)
    auto at = out.find("ournotes://login?");
    REQUIRE(at != std::string::npos);
    const auto link = out.substr(at, out.find('\n', at) - at);
    CHECK(out.find(laptop.config.activeTarget()->token) == std::string::npos);

    // it says where to and as whom, and asks
    std::tie(code, out) = desk.run({"add-server", link}, "n\n");
    CHECK(code == 1);
    CHECK(out.find(server.web.url() + " as ada") != std::string::npos);
    CHECK(out.find("not encrypted") != std::string::npos);
    CHECK(desk.config.targets().empty());
    std::tie(code, out) = desk.run({"add-server", link}, "y\n");
    INFO(out);
    CHECK(code == 0);
    auto t = desk.config.activeTarget();
    REQUIRE(t);
    CHECK(t->username == "ada");
    CHECK(t->url == server.web.url());
    CHECK(t->token != laptop.config.activeTarget()->token);
    CHECK(server.store.userForToken(t->token) == "ada");
    // once
    std::tie(code, out) = Terminal().run({"add-server", link, "--yes"});
    CHECK(code == 1);
    CHECK(out.find("ask for another one") != std::string::npos);
    CHECK(desk.run({"add-server", "ournotes://login?server=https://a.org"}).second.find("damaged") != std::string::npos);

    // for a script; a link with another's name in it is not taken
    std::tie(code, out) = laptop.run({"login-code", "--json"});
    auto made = Json::parse(out);
    CHECK(made["seconds"] == 600);
    CHECK(made["user"] == "ada");
    Terminal other;
    std::tie(code, out) = other.run({"add-server", replaceAll(jstr(made, "link"), "user=ada", "user=bob"), "--yes"});
    CHECK(code == 1);
    CHECK(out.find("not signed in") != std::string::npos);
    CHECK(other.config.targets().empty());
    CHECK(server.store.tokens("ada").size() == 2);  // (and leaves none behind)
}

TEST_CASE("cli: the key for Google that every device uses")
{
    SyncServer server;
    Terminal laptop;
    REQUIRE(laptop.run({"add-server", server.web.url(), "--user", "ada", "--password", "pw"}).first == 0);
    CHECK(laptop.run({"google-key", "--status"}).second.find("has no key") != std::string::npos);
    CHECK(laptop.run({"google-key", "the-users-key"}).first == 1);  // (seen by others there)
    CHECK(laptop.run({"google-key"}, "\n").first == 1);
    auto [code, out] = laptop.run({"google-key"}, "a-wrong-key\n");
    CHECK(code == 1);
    CHECK(out.find("does not know") != std::string::npos);
    std::tie(code, out) = laptop.run({"google-key"}, "the-users-key\n");
    INFO(out);
    CHECK(code == 0);
    CHECK(out.find("Translations:  it works") != std::string::npos);
    CHECK(out.find("not enabled") != std::string::npos);
    CHECK(out.find("the-users-key") == std::string::npos);
    CHECK(server.google->key() == "the-users-key");
    std::tie(code, out) = laptop.run({"google-key", "--status"});
    CHECK(out.find("has a key for Google, since 20") != std::string::npos);
    CHECK(out.find("12 of 400000") != std::string::npos);
    CHECK(out.find("0 of 3200000") != std::string::npos);
    CHECK(laptop.run({"google-key", "--remove"}).first == 0);
    CHECK_FALSE(server.google->configured());
    // not for a chat at another computer, whatever it finds to say
    setConfined(true);
    CHECK(laptop.run({"google-key", "--status"}).first == 1);
    CHECK(laptop.run({"login-code"}).first == 1);
    setConfined(false);
}

TEST_CASE("links are given out by way of a page that opens them in OurNotes, and are the library's own again in notes")
{
    Setup s(8, "https://example.org/some.where/o");
    const auto paper = jstr(s.computer.createItem(s.library(), Json{{"itemType", "journalArticle"}, {"title", "On links"}, {"date", "2020"}}), "key");
    s.sync();
    const auto [link, bad] = s.call("get_link", Json{{"key", paper}, {"quote", "as it is"}});
    CHECK_FALSE(bad);
    const auto uid = s.computer.library(s.library())->uid;
    const std::string way = "https://example.org/some.where/o/#" + urlEncode(uid) + "/" + paper;
    CHECK(link.find("](" + way + ")") != std::string::npos);
    CHECK(link.find("ournotes://") == std::string::npos);

    // in a note, and read again from there
    const auto [added, failed] = s.call("add_note", Json{{"text", "See " + link + "."}, {"item_key", paper}});
    CHECK_FALSE(failed);
    s.sync();
    const auto notes = s.computer.children(s.library(), paper, "note");
    REQUIRE(notes.size() == 1);
    const auto html = jstr(notes[0], "note");
    CHECK(html.find("ournotes://item/" + urlEncode(uid) + "/" + paper) != std::string::npos);
    CHECK(html.find("example.org") == std::string::npos);
    const auto [read, wrong] = s.call("get_item", Json{{"key", jstr(notes[0], "key")}});
    CHECK_FALSE(wrong);
    CHECK(read.find(way) != std::string::npos);

    // the page, for anybody: it has nothing of a library
    httplib::Client c(s.web.url());
    auto page = c.Get("/some.where/o/");
    REQUIRE(page);
    CHECK(page->status == 200);
    CHECK(page->get_header_value("Content-Type").find("text/html") == 0);
    CHECK(page->get_header_value("Content-Security-Policy").find("default-src 'none'") == 0);
    CHECK(page->body.find("ournotes://item/") != std::string::npos);
    for (const char* other : {"/some.where/o/x", "/someXwhere/o/", "/", "/o/"}) {
        CAPTURE(other);
        auto none = c.Get(other);
        REQUIRE(none);
        CHECK(none->status == 404);
    }
    // as it is given on the command line
    std::vector<std::string> words = {"ournotes-cli", "mcp", "--http", "8643", "--insecure", "--links", "https://example.org/o/", "--data-dir", "d"};
    std::vector<char*> argv;
    for (auto& w : words)
        argv.push_back(w.data());
    const Args args((int)argv.size(), argv.data());
    CHECK(args.option("--links") == "https://example.org/o/");
    CHECK(args.option("--data-dir") == "d");
    // without the option all is as before, and one that is no address is told
    Setup plain;
    httplib::Client d(plain.web.url());
    CHECK(d.Get("/some.where/o/")->status == 404);
    for (const char* none : {"example.org/o", "https:///o", "ftp://example.org/o", "https://example.org/o?x"}) {
        CAPTURE(none);
        McpHttpOptions o;
        o.dir = plain.dir.path / "copies";
        o.links = none;
        CHECK_THROWS_AS(McpHttpServer(plain.commands, o), Error);
    }
}

TEST_CASE("mcp over http: what was added is taken away again")
{
    Setup s;
    auto lib = s.library();
    std::string pdf;
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Paper", &pdf);
    auto other = paperWithPdf(s.computer, lib, s.dir.path, "Other");
    s.sync();
    auto number = [](const std::string& answer) {
        auto at = answer.find("(change ");
        REQUIRE(at != std::string::npos);
        return std::stoi(answer.substr(at + 8));
    };
    auto added = s.ok("add_note", {{"text", "Wrong"}, {"item_key", paper}});
    const auto note = added.substr(0, 8);
    auto marks = s.ok("annotate_pdf", {{"key", paper}, {"quote", "Hello World"}});
    auto tagged = s.ok("tag_items", {{"keys", {paper}}, {"add", {"x"}}});
    auto made = s.ok("create_collection", {{"name", "New"}});
    auto related = s.ok("add_related", {{"key", paper}, {"keys", {other}}});
    auto filed = s.ok("file_items", {{"keys", {paper}}, {"collection", "New"}});
    s.sync();
    CHECK(s.computer.annotations(lib, pdf).size() == 1);
    CHECK(s.computer.relatedKeys(lib, other).size() == 1);
    auto list = Json::parse(s.ok("list_changes", Json::object()));
    REQUIRE(list.size() == 6);
    CHECK(list[5]["objects"][0]["added"] == true);
    CHECK(list[5]["objects"][0]["key"] == note);
    CHECK(list[2]["objects"][0]["type"] == "collection");
    // a collection that is not empty stays
    CHECK(has(s.refused("undo_change", {{"change", number(made)}}), "not empty"));
    for (auto& c : {filed, made, related, tagged, marks, added})
        s.ok("undo_change", {{"change", number(c)}});
    s.sync();
    CHECK(s.computer.annotations(lib, pdf).empty());
    CHECK(s.computer.collections(lib).empty());
    CHECK(s.computer.relatedKeys(lib, other).empty());
    CHECK(s.computer.item(lib, paper)->at("tags").empty());
    REQUIRE(s.computer.item(lib, note));  // in the trash
    CHECK(jbool(*s.computer.item(lib, note), "deleted"));
    CHECK(has(s.refused("undo_change", {{"change", number(added)}}), "already"));
    // that undone: out of the trash
    auto undone = Json::parse(s.ok("list_changes", Json::object()))[0]["change"].get<int>();
    s.ok("undo_change", {{"change", undone}});
    s.sync();
    CHECK_FALSE(jbool(*s.computer.item(lib, note), "deleted"));
    // changed by the user since: only when that is wanted
    auto second = s.ok("add_note", {{"text", "Second"}, {"item_key", paper}});
    s.sync();
    s.computer.updateItem(lib, second.substr(0, 8), [](Json& d) { d["note"] = "<p>Mine now</p>"; });
    s.sync();
    CHECK(has(s.refused("undo_change", {{"change", number(second)}}), "changed again since"));
    s.ok("undo_change", {{"change", number(second)}, {"anyway", true}});
}

TEST_CASE("mcp over http: the PDFs are read ahead, and then answer without their files")
{
    Setup s(8, {}, true);
    auto lib = s.library();
    std::string pdf1, pdf2;
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "One", &pdf1);
    paperWithPdf(s.computer, lib, s.dir.path, "Two", &pdf2);
    s.sync();
    s.ok("list_libraries", Json::object());
    std::string found;
    for (int i = 0; i < 100 && !has(found, "2 of 2 PDFs"); ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        found = s.ok("search_text", {{"query", "hello world"}});
    }
    CHECK(has(found, "2 of 2 PDFs"));
    CHECK(has(found, paper + "  One (2017): 1 place"));
    for (int i = 0; i < 50 && !s.filesHere().empty(); ++i)
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    CHECK(s.filesHere().empty());  // (fetched for that, and not kept)
    CHECK(has(s.ok("read_text", {{"key", paper}}), "Hello World"));
    CHECK(has(s.ok("search_text", {{"query", "second line"}, {"key", pdf2}}), "[page 1]"));
    CHECK(has(s.ok("get_outline", {{"key", paper}}), "1 pages"));
    CHECK(s.filesHere().empty());
    // a paper added on the computer: read as soon as it is synced, before any chat asks
    std::string pdf3;
    auto third = paperWithPdf(s.computer, lib, s.dir.path, "Three", &pdf3);
    s.sync();
    bool read = false;
    for (int i = 0; i < 100 && !read; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        Library copy(s.dir.path / "copies" / "user-ada");
        for (auto& l : copy.libraries())
            read = read || copy.fulltext().keys(l.id).count(pdf3);
    }
    CHECK(read);
    CHECK(has(s.ok("search_text", {{"query", "hello world"}, {"key", third}}), "[page 1]"));
    // the token taken back: nothing more is looked at, until another one comes
    s.store.revokeToken(s.token);
    s.token = s.store.createToken("ada", "Claude");
    s.ok("list_libraries", Json::object());
    // a page as a picture needs the file
    s.ok("view_page", {{"key", paper}});
    CHECK(s.filesHere() == std::set<std::string>{pdf1});
    // another user's search finds nothing of it
    s.token = s.store.createToken("bob", "Claude");
    CHECK_FALSE(has(s.ok("search_text", {{"query", "hello world"}}), "One"));
}

namespace {

// A chat that signs its user in, as ChatGPT and Gemini do
struct Chat {
    Setup& s;
    std::string redirect, id, secret, access, refresh;
    const std::string verifier = std::string(50, 'v') + "-._~";
    static constexpr const char* issuer = "https://mcp.example.org";

    std::string challenge() const
    {
        Sha256 h;
        h.update(verifier.data(), verifier.size());
        static const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
        auto raw = h.digest();
        std::string out;
        uint32_t bits = 0;
        int have = 0;
        for (unsigned char c : raw) {
            bits = bits << 8 | c;
            for (have += 8; have >= 6; have -= 6)
                out += letters[bits >> (have - 6) & 63];
        }
        out += letters[bits << (6 - have) & 63];
        return out;
    }
    Json post(const std::string& path, const httplib::Params& params, int wanted)
    {
        httplib::Client c(s.web.url());
        c.set_read_timeout(30);
        auto res = c.Post(path, params);
        REQUIRE(res);
        INFO(res->body);
        CHECK(res->status == wanted);
        return Json::parse(res->body, nullptr, false);
    }
    void registerAs(const std::string& name, const std::string& to, const char* method = "none")
    {
        redirect = to;
        httplib::Client c(s.web.url());
        auto res = c.Post("/oauth/register", Json{{"client_name", name}, {"redirect_uris", Json::array({to})}, {"token_endpoint_auth_method", method}}.dump(), "application/json");
        REQUIRE(res);
        REQUIRE(res->status == 201);
        auto j = Json::parse(res->body);
        id = jstr(j, "client_id");
        secret = jstr(j, "client_secret");
        CHECK(j["redirect_uris"] == Json::array({to}));
        CHECK(secret.empty() == (std::string(method) == "none"));
    }
    httplib::Result page(httplib::Params more = {})
    {
        httplib::Params p{{"response_type", "code"}, {"client_id", id}, {"redirect_uri", redirect}, {"code_challenge", challenge()}, {"code_challenge_method", "S256"}, {"state", "a b&c"}, {"resource", std::string(issuer) + "/mcp"}};
        for (auto& [k, v] : more) {
            p.erase(k);
            if (!v.empty())
                p.emplace(k, v);
        }
        httplib::Client c(s.web.url());
        c.set_follow_location(false);
        return c.Get("/oauth/authorize", p, httplib::Headers{});
    }
    static std::string ticketOf(const std::string& html)
    {
        auto at = html.find("name=\"ticket\" value=\"");
        return at == std::string::npos ? std::string() : html.substr(at + 21, 48);
    }
    httplib::Result decide(const std::string& ticket, httplib::Params p, httplib::Headers headers = {})
    {
        p.emplace("ticket", ticket);
        if (!p.count("answer"))
            p.emplace("answer", "yes");
        httplib::Client c(s.web.url());
        c.set_follow_location(false);
        return c.Post("/oauth/authorize", headers, p);
    }
    static std::string paramOf(const std::string& url, const std::string& name)
    {
        auto at = url.find(name + "=");
        return at == std::string::npos ? std::string() : urlDecode(url.substr(at + name.size() + 1, url.find('&', at) - at - name.size() - 1));
    }
    std::string signIn(httplib::Params answer)
    {
        auto res = page();
        REQUIRE(res);
        REQUIRE(res->status == 200);
        res = decide(ticketOf(res->body), answer);
        REQUIRE(res);
        REQUIRE(res->status == 303);
        auto to = res->get_header_value("Location");
        CHECK(startsWith(to, redirect + "?"));
        CHECK(paramOf(to, "state") == "a b&c");
        CHECK(paramOf(to, "iss") == issuer);
        return paramOf(to, "code");
    }
    Json exchange(const std::string& code, int wanted = 200)
    {
        httplib::Params p{{"grant_type", "authorization_code"}, {"code", code}, {"redirect_uri", redirect}, {"client_id", id}, {"code_verifier", verifier}, {"resource", std::string(issuer) + "/mcp"}};
        if (!secret.empty())
            p.emplace("client_secret", secret);
        return take(post("/oauth/token", p, wanted));
    }
    Json renew(const std::string& with, int wanted = 200)
    {
        httplib::Params p{{"grant_type", "refresh_token"}, {"refresh_token", with}, {"client_id", id}};
        if (!secret.empty())
            p.emplace("client_secret", secret);
        return take(post("/oauth/token", p, wanted));
    }
    Json take(const Json& j)
    {
        if (j.contains("access_token")) {
            access = s.token = jstr(j, "access_token");
            refresh = jstr(j, "refresh_token");
            CHECK(j["token_type"] == "Bearer");
            CHECK(j["expires_in"] == 3600);
        }
        return j;
    }
};

} // namespace

TEST_CASE("mcp over http: a chat signs its user in with OAuth, and has what the user allowed")
{
    Setup s(8, {}, false, Chat::issuer);
    auto lib = s.library();
    std::string pdf;
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Attention Is All You Need", &pdf);
    s.sync();
    // where to sign in is told
    httplib::Client c(s.web.url());
    auto res = s.post(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ping"}}, {}, false);
    CHECK(res->status == 401);
    CHECK(has(res->get_header_value("WWW-Authenticate"), "Bearer resource_metadata=\"https://mcp.example.org/.well-known/oauth-protected-resource/mcp\""));
    for (auto path : {"/.well-known/oauth-protected-resource", "/.well-known/oauth-protected-resource/mcp"}) {
        auto j = Json::parse(c.Get(path)->body);
        CHECK(j["resource"] == "https://mcp.example.org/mcp");
        CHECK(j["authorization_servers"] == Json::array({"https://mcp.example.org"}));
    }
    auto meta = Json::parse(c.Get("/.well-known/oauth-authorization-server")->body);
    CHECK(meta["issuer"] == Chat::issuer);
    CHECK(meta["code_challenge_methods_supported"] == Json::array({"S256"}));
    CHECK(meta["response_types_supported"] == Json::array({"code"}));
    CHECK(meta["authorization_response_iss_parameter_supported"] == true);
    CHECK(meta["registration_endpoint"] == "https://mcp.example.org/oauth/register");

    Chat chat{s, {}, {}, {}, {}, {}};
    chat.registerAs("Whatever it says", "https://chatgpt.com/connector/oauth/abc");
    auto page = chat.page();
    REQUIRE(page->status == 200);
    CHECK(has(page->body, "Let ChatGPT use your OurNotes library?"));  // (by where the answer goes, not by what it calls itself)
    CHECK(has(page->body, "<b>chatgpt.com</b>"));
    CHECK_FALSE(has(page->body, "Whatever"));
    CHECK(has(page->get_header_value("Content-Security-Policy"), "frame-ancestors 'none'"));
    CHECK(page->get_header_value("Cache-Control") == "no-store");
    const auto ticket = Chat::ticketOf(page->body);
    // a wrong password, then the user says no
    auto again = chat.decide(ticket, {{"username", "ada"}, {"password", "wrong"}});
    CHECK(again->status == 200);
    CHECK(has(again->body, "The user name or the password is wrong."));
    CHECK_FALSE(has(again->body, "value=\"wrong\""));
    CHECK(chat.decide(ticket, {{"username", "ada"}, {"password", "pw"}}, {{"Origin", "https://evil.example"}})->status == 403);
    auto no = chat.decide(ticket, {{"answer", "no"}});
    CHECK(no->status == 303);
    CHECK(Chat::paramOf(no->get_header_value("Location"), "error") == "access_denied");
    // pressed twice, or the other button then: the first answer counts, and leads to the same place
    CHECK(chat.decide(ticket, {{"username", "ada"}, {"password", "pw"}})->get_header_value("Location") == no->get_header_value("Location"));
    CHECK(chat.decide(std::string(48, 'a'), {{"username", "ada"}, {"password", "pw"}})->status == 400);
    const auto twice = Chat::ticketOf(chat.page()->body);
    auto once = chat.decide(twice, {{"username", "ada"}, {"password", "pw"}});
    CHECK(has(once->get_header_value("Location"), "code=oac_"));
    CHECK(chat.decide(twice, {{"username", "ada"}, {"password", "pw"}})->get_header_value("Location") == once->get_header_value("Location"));
    // (Google sends the browser on to another address of its own: a browser asks form-action at every step)
    CHECK(has(page->get_header_value("Content-Security-Policy"), "form-action 'self' https:"));

    // yes, but only to read
    auto code = chat.signIn({{"username", "ada"}, {"password", "pw"}});
    auto given = chat.exchange(code);
    CHECK(given["scope"] == "library.read offline_access");
    CHECK(startsWith(chat.access, "oat_"));
    CHECK(has(s.ok("search_items", {{"query", "attention"}}), paper));
    CHECK(has(s.refused("add_note", {{"text", "x"}, {"item_key", paper}}), "add_note"));
    auto toolsNow = [&] {
        std::set<std::string> names;
        const auto list = Json::parse(s.post(Json{{"jsonrpc", "2.0"}, {"id", 2}, {"method", "tools/list"}})->body);
        for (auto& t : list["result"]["tools"])
            names.insert(jstr(t, "name"));
        CHECK(names.count("search_items"));
        return names;
    };
    CHECK_FALSE(toolsNow().count("add_note"));
    // what ChatGPT looks for: search and fetch, in its own form
    CHECK(toolsNow().count("search"));
    auto found = Json::parse(s.ok("search", {{"query", "attention"}}));
    REQUIRE(found["results"].size() == 1);
    CHECK(found["results"][0]["id"] == paper);
    CHECK(has(jstr(found["results"][0], "url"), paper));
    auto read = Json::parse(s.ok("fetch", {{"id", paper}}));
    CHECK(has(jstr(read, "text"), "Hello World"));
    // this token is good for the tools, not for the server that the library is on
    CHECK_THROWS(sync::HttpTransport(s.server.url(), chat.access).me());
    // nor is a token or a password in what is kept here
    auto kept = readFile(s.dir.path / "copies" / "oauth.json");
    for (auto& t : s.store.tokens("ada"))
        CHECK_FALSE(has(kept, "\"" + jstr(t, "id") + "\""));
    CHECK_FALSE(has(kept, chat.access.substr(4)));
    CHECK_FALSE(has(kept, chat.refresh.substr(4)));
    CHECK_FALSE(has(kept, "pw\""));

    // the code again: somebody else has it, and what came of it is taken back
    CHECK(chat.exchange(code, 400)["error"] == "invalid_grant");
    CHECK(s.post(Json{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ping"}})->status == 401);
}

TEST_CASE("mcp over http: tokens of a chat are changed, taken back, and nobody else's")
{
    Setup s(8, {}, false, Chat::issuer);
    auto lib = s.library();
    auto paper = paperWithPdf(s.computer, lib, s.dir.path, "Paper");
    s.sync();
    Json ping{{"jsonrpc", "2.0"}, {"id", 1}, {"method", "ping"}};
    Chat chat{s, {}, {}, {}, {}, {}};
    chat.registerAs("Gemini", "https://oauth-redirect.googleusercontent.com/r/user_bound_x", "client_secret_basic");
    // a sign-in link of the app in place of the password; and it may change things
    sync::HttpTransport device(s.server.url(), s.session);
    auto link = loginLinkUrl({s.server.url(), "ada", device.loginCode().code, false});
    chat.exchange(chat.signIn({{"link", link}, {"write", "1"}}));
    auto note = s.ok("add_note", {{"text", "Hi"}, {"item_key", paper}}).substr(0, 8);
    s.sync();
    CHECK(jstr(*s.computer.item(lib, note), "createdBy") == "Gemini");
    std::set<std::string> devices;
    for (auto& t : s.store.tokens("ada"))
        devices.insert(jstr(t, "device"));
    CHECK(devices.count("Gemini"));

    // renewed: Gemini keeps its refresh token, as Google wants it, however often
    const auto first = chat.refresh, oldAccess = chat.access;
    for (int i = 0; i < 3; ++i) {
        chat.renew(first);
        CHECK(chat.refresh == first);
        CHECK(chat.access != oldAccess);
        CHECK(s.post(ping)->status == 200);
    }
    s.token = oldAccess;
    CHECK(s.post(ping)->status == 200);  // (to its hour's end)
    // a chat without a secret gets another each time; the one before is good for a moment (its answer may have been lost)
    Chat open{s, {}, {}, {}, {}, {}};
    open.registerAs("ChatGPT", "https://chatgpt.com/connector_platform_oauth_redirect");
    open.exchange(open.signIn({{"username", "ada"}, {"password", "pw"}}));
    const auto before = open.refresh;
    open.renew(before);
    CHECK(open.refresh != before);
    open.renew(before);
    // of another client, or without its secret: no
    Chat other{s, {}, {}, {}, {}, {}};
    other.registerAs("Claude", "https://claude.ai/api/mcp/auth_callback");
    CHECK(other.renew(chat.refresh, 400)["error"] == "invalid_grant");
    auto kept = chat.secret;
    chat.secret = "ocs_wrong";
    CHECK(chat.renew(chat.refresh, 401)["error"] == "invalid_client");
    chat.secret = kept;
    // it survives a new start
    s.web.stop();
    s.mcp.reset();
    McpHttpOptions o;
    o.dir = s.dir.path / "copies";
    o.server = s.server.url();
    o.fresh = o.known = std::chrono::milliseconds(0);
    o.address = Chat::issuer;
    s.mcp = std::make_unique<McpHttpServer>(s.commands, o);
    Listening second;
    s.mcp->mount(second.http);
    second.start();
    auto at = [&](const std::string& token) {
        httplib::Client c(second.url());
        return c.Post("/mcp", {{"Authorization", "Bearer " + token}}, ping.dump(), "application/json")->status;
    };
    CHECK(at(chat.access) == 200);
    // taken back at the ournotesd: out here too
    for (auto& t : s.store.tokens("ada"))
        if (jstr(t, "device") == "Gemini")
            s.store.revokeTokenById("ada", jstr(t, "id"));
    CHECK(at(chat.access) == 401);
    CHECK(Json::parse(readFile(o.dir / "oauth.json"))["grants"].size() == 1);  // (the other chat's)
    second.stop();
}

TEST_CASE("mcp over http: OAuth leads nobody to a stranger")
{
    Setup s(8, {}, false, Chat::issuer);
    httplib::Client c(s.web.url());
    for (auto to : {"https://evil.example/x", "https://chatgpt.com.evil.example/x", "http://chatgpt.com/x", "https://chatgpt.com:8443/x", "https://evil@chatgpt.com/x", "javascript:alert(1)",
                    "https://chatgpt.com/x#y", "myapp://x", "", "http://127.0.0.1.evil.example/"}) {
        CAPTURE(to);
        auto res = c.Post("/oauth/register", Json{{"client_name", "ChatGPT"}, {"redirect_uris", Json::array({to})}}.dump(), "application/json");
        CHECK(res->status == 400);
    }
    // of several addresses the good ones are taken, as Gemini names three
    auto several = c.Post("/oauth/register", Json{{"redirect_uris", {"https://oauth-redirect.googleusercontent.com/r/a", "https://oauth-redirect-sandbox.googleusercontent.com/r/a", "https://evil.example/",
                                                                     "https://oauth-redirect-test.googleusercontent.com/a/b", "https://script.googleusercontent.com/r/a"}}}.dump(), "application/json");
    CHECK(several->status == 201);
    CHECK(Json::parse(several->body)["redirect_uris"].size() == 3);
    CHECK_FALSE(has(several->body, "evil"));
    CHECK_FALSE(has(several->body, "script."));
    CHECK(c.Post("/oauth/register", "[]", "application/json")->status == 400);
    CHECK(c.Post("/oauth/register", "{}", "application/json")->status == 400);
    CHECK(c.Post("/oauth/register", std::string(40000, ' '), "application/json")->status == 413);
    Chat chat{s, {}, {}, {}, {}, {}};
    chat.registerAs("<script>alert(1)</script>", "http://127.0.0.1:5000/callback");
    // another address than the registered one, or a client that nobody knows: said here, and not sent there
    for (auto& [name, value] : std::vector<std::pair<std::string, std::string>>{{"redirect_uri", "https://evil.example/"}, {"redirect_uri", "http://127.0.0.1:5000/other"}, {"redirect_uri", "https://chatgpt.com/x"},
                                                                                {"client_id", "ocl_nobody"}, {"client_id", "https://evil.example/client.json"}}) {
        auto res = chat.page({{name, value}});
        CHECK(res->status == 400);
        CHECK_FALSE(res->has_header("Location"));
    }
    // what is wrong otherwise goes back to the chat
    for (auto& [name, value] : std::vector<std::pair<std::string, std::string>>{{"code_challenge", ""}, {"code_challenge_method", "plain"}, {"response_type", "token"}, {"resource", "https://other.example/mcp"}}) {
        auto res = chat.page({{name, value}});
        CHECK(res->status == 303);
        CHECK(startsWith(res->get_header_value("Location"), "http://127.0.0.1:5000/callback?error="));
    }
    // a program on this computer takes a port that is free; its name is text
    auto res = chat.page({{"redirect_uri", "http://127.0.0.1:61234/callback"}});
    CHECK(res->status == 200);
    CHECK_FALSE(has(res->body, "<script>"));
    CHECK(has(res->body, "&lt;script&gt;"));
    CHECK(has(res->body, "a program on this computer"));
    // the code wants the verifier that belongs to it
    auto code = chat.signIn({{"username", "ada"}, {"password", "pw"}});
    CHECK(chat.post("/oauth/token", {{"grant_type", "authorization_code"}, {"code", code}, {"redirect_uri", chat.redirect}, {"client_id", chat.id}, {"code_verifier", std::string(60, 'x')}}, 400)["error"] == "invalid_grant");
    CHECK(chat.exchange(code, 400)["error"] == "invalid_grant");  // (and is gone with it)
    // too many wrong passwords: the ournotesd says stop
    auto ticket = Chat::ticketOf(chat.page()->body);
    for (int i = 0; i < 10; ++i)
        chat.decide(ticket, {{"username", "ada"}, {"password", "wrong"}});
    CHECK(has(chat.decide(ticket, {{"username", "ada"}, {"password", "pw"}})->body, "Too many wrong attempts"));
    // without an address of its own: no such pages, as before
    Setup plain;
    httplib::Client p(plain.web.url());
    for (auto path : {"/oauth/authorize", "/.well-known/oauth-authorization-server", "/.well-known/oauth-protected-resource"})
        CHECK(p.Get(path)->status == 404);
}

TEST_CASE("mcp over http: with a token of its own the PDFs are read before any chat comes")
{
    Setup s;
    auto lib = s.library();
    std::string pdf;
    paperWithPdf(s.computer, lib, s.dir.path, "One", &pdf);
    s.sync();
    writeFileAtomic(s.dir.path / "token", "# for reading ahead\n" + s.store.createToken("ada", "MCP service") + "\n" + std::string(64, 'a') + "\n");
    McpHttpOptions o;
    o.dir = s.dir.path / "others";
    o.server = s.server.url();
    o.settle = std::chrono::milliseconds(50);
    o.readAhead = true;
    o.tokenFile = s.dir.path / "token";
    McpHttpServer own(s.commands, o);
    auto isRead = [&](const std::string& key) {
        for (int i = 0; i < 150; ++i) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            std::error_code ec;
            if (!fs::exists(o.dir / "user-ada" / "fulltext.sqlite", ec))
                continue;
            Library copy(o.dir / "user-ada");
            for (auto& l : copy.libraries())
                if (copy.fulltext().keys(l.id).count(key))
                    return true;
        }
        return false;
    };
    CHECK(isRead(pdf));
    std::string later;
    paperWithPdf(s.computer, lib, s.dir.path, "Two", &later);
    s.sync();
    CHECK(isRead(later));
}
