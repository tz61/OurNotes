#include <doctest.h>

#include <clocale>

#include "core/config.h"
#include "core/hash.h"
#include "core/schema.h"
#include "core/ascii.h"
#include "core/util.h"

using namespace on;

TEST_CASE("md5 and sha256 test vectors")
{
    CHECK(md5Hex("") == "d41d8cd98f00b204e9800998ecf8427e");
    CHECK(md5Hex("The quick brown fox jumps over the lazy dog") == "9e107d9d372bb6826bd81d3542a419d6");
    CHECK(sha256Hex("abc") == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    std::string million(1000000, 'a');
    CHECK(sha256Hex(million) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
    CHECK(md5Hex(million) == "7707d6ae4e027c70eea2a935c2296f21");
    // RFC 7914 section 11
    CHECK(toHex(pbkdf2Sha256("passwd", "salt", 1, 64)) ==
          "55ac046e56e3089fec1691c22544b605f94185216dde0465e68b9d57c20dacbc"
          "49ca9cccf179b645991664b39d77ef317c71b845b1e30bd509112041d3a19783");
    CHECK(toHex(pbkdf2Sha256("Password", "NaCl", 80000, 64)) ==
          "4ddcd8f60b98be21830cee5ef22701f9641a4418d04c0414aeff08876b34ab56"
          "a1d425a1225833549adb841b51c9b3176a272bdebba1d078478f62b397f33c8d");
}

TEST_CASE("normalize folds case and accents")
{
    CHECK(normalize("Ångström ÉCOLE Straße") == "angstrom ecole strasse");
    CHECK(normalize("Łódź Čapek") == "lodz capek");
    CHECK(normalize("ΑΒΓ") == "αβγ");
}

TEST_CASE("string helpers")
{
    CHECK(yearOf("2023-05-01") == "2023");
    CHECK(yearOf("May 12, 1999") == "1999");
    CHECK(yearOf("12345") == "");
    CHECK(searchTokens("foo \"Bar baz\"  qux") == std::vector<std::string>{"foo", "bar baz", "qux"});
    CHECK(htmlToText("<div><p>Hello &amp; <b>world</b></p><p>Second</p></div>") == "Hello & world\nSecond");
    // a reference to no character (a surrogate, past U+10FFFF) is U+FFFD, as a browser shows
    // it: not bytes that are no UTF-8 (JSON could not be written of them)
    CHECK(htmlUnescape("a&#xD800;b&#x110000;") == "a\xEF\xBF\xBD" "b\xEF\xBF\xBD");
    CHECK(htmlUnescape("&#x1F600;&#233;&amp;") == "\xF0\x9F\x98\x80\xC3\xA9&");
    CHECK(noteTitle("<h1>Title</h1><p>body</p>") == "Title");
    CHECK(safeFilename("a/b:c?.pdf") == "a_b_c_.pdf");
    // long names are cut, their extension kept; a long "extension" (a synced filename) is
    // no extension, and nothing is read past the end of the name
    CHECK(safeFilename(std::string(300, 'y') + ".pdf") == std::string(196, 'y') + ".pdf");
    CHECK(safeFilename("a." + std::string(300, 'x')) == "a." + std::string(198, 'x'));
    // (a long name with a dot in it, as before: where its file was kept)
    CHECK(safeFilename(std::string(190, 'a') + ". Subtitle of the work, part two") ==
          std::string(168, 'a') + ". Subtitle of the work, part two");
    // JSON from elsewhere nested deeper than OurNotes writes is not taken
    CHECK(parseExternalJson(R"({"a": [1, {"b": "]]]"}]})").is_object());
    CHECK(parseExternalJson(std::string(100000, '[') + std::string(100000, ']')).is_discarded());
    // (out of CHECK: MSVC's preprocessor quotes a raw string's \" wrongly)
    const std::string brackets = R"(["\"[[[[", "{{{"])";
    CHECK(parseExternalJson(brackets, 2).is_array());
    // a response has room for an object a request brought, a few levels further in
    auto nested = [](size_t depth) { return std::string(depth, '[') + std::string(depth, ']'); };
    CHECK(parseExternalJson(nested(kMaxRequestDepth)).is_array());
    CHECK(parseExternalJson(nested(kMaxRequestDepth + 4)).is_discarded());
    CHECK(parseExternalJson(nested(kMaxRequestDepth + 4), kMaxResponseDepth).is_array());
    CHECK(parseExternalJson(nested(kMaxResponseDepth + 1), kMaxResponseDepth).is_discarded());
    CHECK(isoToEpoch("1970-01-02T00:00:00Z") == 86400);
    CHECK(epochToIso(86400) == "1970-01-02T00:00:00Z");
    CHECK(isValidKey(newKey()));
    CHECK(newKey().size() == 8);
}

TEST_CASE("creator summary")
{
    Json c = Json::parse(R"([{"creatorType":"author","firstName":"A","lastName":"Smith"},
                             {"creatorType":"author","firstName":"B","lastName":"Jones"},
                             {"creatorType":"editor","name":"Org"}])");
    CHECK(creatorSummary(c) == "Smith and Jones");
    c.push_back(Json{{"creatorType", "author"}, {"lastName", "Lee"}});
    CHECK(creatorSummary(c) == "Smith et al.");
}

TEST_CASE("schema")
{
    CHECK(schema::isValidType("journalArticle"));
    CHECK(schema::hasField("journalArticle", "DOI"));
    CHECK(schema::typeLabel("journalArticle") == "Journal Article");
    CHECK(schema::fieldLabel("abstractNote") == "Abstract");
    CHECK(schema::primaryCreatorType("computerProgram") == "programmer");
    Json d{{"itemType", "conferencePaper"}, {"title", "T"}, {"proceedingsTitle", "Proc"}};
    CHECK(schema::getField(d, "publicationTitle") == "Proc");
    Json dropped;
    auto j = schema::convertType(d, "journalArticle", &dropped);
    CHECK(j["publicationTitle"] == "Proc");
    CHECK(j["itemType"] == "journalArticle");
}

TEST_CASE("markdownToNoteHtml: a note as an agent writes it")
{
    auto html = markdownToNoteHtml("# Title\n\nA *first* and **strong** line\nrunning on, `code_x` and snake_case.\n\n"
                                   "- one\n- [two](https://example.org)\n\n1. first\n2. second\n\n> quoted\n\n"
                                   "Inline $a<b$ and display:\n\n$$\n\\sum_i x_i\n$$\n\n```\nint main() { return 1 < 2; }\n```\n---\n#### deep");
    CHECK(html == "<div data-schema-version=\"9\"><h1>Title</h1>"
                  "<p>A <em>first</em> and <strong>strong</strong> line running on, <code>code_x</code> and snake_case.</p>"
                  "<ul><li>one</li><li><a href=\"https://example.org\">two</a></li></ul>"
                  "<ol><li>first</li><li>second</li></ol>"
                  "<blockquote><p>quoted</p></blockquote>"
                  "<p>Inline <span class=\"math\">$a&lt;b$</span> and display:</p>"
                  "<pre class=\"math\">$$\\sum_i x_i$$</pre>"
                  "<pre>int main() { return 1 &lt; 2; }</pre><hr><h3>deep</h3></div>");
    CHECK(markdownToNoteHtml("costs $5 and $10") == "<div data-schema-version=\"9\"><p>costs $5 and $10</p></div>");
    // a ** or __ that closes nothing is text, not an empty emphasis
    CHECK(markdownToNoteHtml("Runtime is O(n**2) at worst") ==
          "<div data-schema-version=\"9\"><p>Runtime is O(n**2) at worst</p></div>");
    CHECK(markdownToNoteHtml("*args and **kwargs, __x") ==
          "<div data-schema-version=\"9\"><p>*args and **kwargs, __x</p></div>");
}

TEST_CASE("markdownToNoteHtml: colours and the other inline HTML the app writes, and no other")
{
    auto body = [](const std::string& md) {
        auto html = markdownToNoteHtml(md);
        return html.substr(29, html.size() - 29 - 6);  // (inside <div data-schema-version="9"> ... </div>)
    };
    CHECK(body("a <span style=\"color: #ff6666\">red **bold** $x$</span> word") ==
          "<p>a <span style=\"color: #ff6666\">red <strong>bold</strong> <span class=\"math\">$x$</span></span> word</p>");
    CHECK(body("<span style='COLOR:#2EA8E5;background-color: yellow;'>both</span>") ==
          "<p><span style=\"color: #2ea8e5; background-color: yellow\">both</span></p>");
    CHECK(body("- <u>under</u>, <s>gone</s>, x<sub>i</sub><sup>2</sup><br>next") ==
          "<ul><li><u>under</u>, <s>gone</s>, x<sub>i</sub><sup>2</sup><br>next</li></ul>");
    // nested, the closing tag found past the inner one
    CHECK(body("<span style=\"color: red\">a <span style=\"background-color: #ffd400\">b</span> c</span>") ==
          "<p><span style=\"color: red\">a <span style=\"background-color: #ffd400\">b</span> c</span></p>");
    // what else is text: other tags, other styles, a tag not closed, \<
    CHECK(body("<script>x</script>") == "<p>&lt;script&gt;x&lt;/script&gt;</p>");
    CHECK(body("<span style=\"color: red\" onclick=\"x\">a</span>") ==
          "<p>&lt;span style=&quot;color: red&quot; onclick=&quot;x&quot;&gt;a&lt;/span&gt;</p>");
    CHECK(body("<span style=\"position: fixed\">a</span>").find("<span") == std::string::npos);
    CHECK(body("<span style=\"color: url(x)\">a</span>").find("<span") == std::string::npos);
    CHECK(body("<u>open") == "<p>&lt;u&gt;open</p>");
    CHECK(body("\\<u>x</u>") == "<p>&lt;u&gt;x&lt;/u&gt;</p>");
    CHECK(body("`<u>x</u>`") == "<p><code>&lt;u&gt;x&lt;/u&gt;</code></p>");
    CHECK(body("1 < 2 and 3 > 2") == "<p>1 &lt; 2 and 3 &gt; 2</p>");
}

TEST_CASE("markdownToNoteHtml: tables, as GitHub has them")
{
    auto html = markdownToNoteHtml("Results:\n\n| Model | Acc. | Notes |\n|:------|----:|:-:|\n| **A** | 0.91 | a \\| b |\n"
                                   "| B | 0.87 |\nafter");
    CHECK(html.find("<p>Results:</p><table>") != std::string::npos);
    CHECK(html.find("<tr><th align=\"left\">Model</th><th align=\"right\">Acc.</th><th align=\"center\">Notes</th></tr>") !=
          std::string::npos);
    CHECK(html.find("<tr><td><strong>A</strong></td><td align=\"right\">0.91</td><td align=\"center\">a | b</td></tr>") !=
          std::string::npos);
    CHECK(html.find("<tr><td>B</td><td align=\"right\">0.87</td><td align=\"center\"></td></tr></table><p>after</p>") !=
          std::string::npos);
    // no delimiter row, or one of another width: not a table
    CHECK(markdownToNoteHtml("a | b\nc | d").find("<table>") == std::string::npos);
    CHECK(markdownToNoteHtml("| a | b |\n|---|\n| c | d |").find("<table>") == std::string::npos);
    CHECK(markdownTableCells("no pipes").empty());
    CHECK(markdownTableAlignments("| a | b |").empty());
    CHECK(markdownTableAlignments("---|:--:") == "lc");
    // as text: a row's cells apart
    CHECK(htmlToText("<table><tr><th>A</th><th>B</th></tr><tr><td>1</td><td>2</td></tr></table>") == "A\tB\n1\t2");
}

TEST_CASE("config: signed in to a server again, its target is the one it was")
{
    auto dir = fs::temp_directory_path() / ("ournotes-config-" + randomToken(6));
    fs::create_directories(dir);
    {
        Config config(dir / "config.json");
        const auto id = config.accountId("https://example.org:8642", "ada");
        CHECK(id.size() == 8);
        CHECK(config.accountId("https://Example.org:8642/", "ada") == id);
        CHECK(config.accountId("https://example.org:8642", "bob") != id);
        CHECK(config.accountId("https://example.org:9000", "ada") != id);
        SyncTarget t;  // one that an older version named at random
        t.id = "abcd1234";
        t.kind = "remote";
        t.url = "https://example.org:8642";
        t.username = "ada";
        config.upsertTarget(t);
        CHECK(config.accountId("https://example.org:8642/", "ada") == "abcd1234");
        CHECK(config.accountId("https://example.org:8642", "bob") != "abcd1234");
    }
    fs::remove_all(dir);
}

TEST_CASE("letters of other scripts are whole at a text's ends, in the language the program runs in as well")
{
    // (as Qt sets it; Apple's isspace() takes the last byte of the first two for a space then)
    const std::string was = std::setlocale(LC_CTYPE, nullptr);
    for (const char* language : {"", "en_US.UTF-8", "C.UTF-8", "zh_CN.UTF-8"}) {
        CAPTURE(language);
        std::setlocale(LC_CTYPE, language);
        CHECK(noteTitle("<p>\u8868\u5f81\u5b66\u4e60</p><p>more</p>") == "\u8868\u5f81\u5b66\u4e60");  // "习" ends with A0
        CHECK(trim(" \u5b66\u4e60\t\n") == "\u5b66\u4e60");
        CHECK(trim("\u00e0") == "\u00e0");              // C3 A0
        CHECK(trim("\u8145") == "\u8145");              // E8 85 85
        CHECK(toLower("\u00c9COLE \u4e60") == "\u00c9cole \u4e60");  // (C3 89: no letter of Latin-1)
        for (int c = 128; c < 256; ++c) {
            CHECK_FALSE(ascii::isspace(c));
            CHECK_FALSE(ascii::isalnum(c));
            CHECK(ascii::tolower(c) == c);
        }
    }
    std::setlocale(LC_CTYPE, was.c_str());
}
