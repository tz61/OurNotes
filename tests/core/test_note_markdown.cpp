#include <doctest.h>

#include "core/note_markdown.h"
#include "core/passages.h"
#include "core/util.h"

using namespace on;

namespace {

std::string wrapped(const std::string& body) { return "<div data-schema-version=\"9\">" + body + "</div>"; }
std::string md(const std::string& body) { return noteToMarkdown(wrapped(body)).text; }

} // namespace

TEST_CASE("a note as Markdown comes back the same")
{
    const std::string notes[] = {
        "<h1>Title</h1><p>A <em>first</em> and <strong>strong</strong> line, <code>code_x</code> and snake_case.</p>",
        "<p>one<br>two</p><p>three</p>",
        "<ul><li>one</li><li>two<ol><li>deep</li><li>deeper<ul><li>deepest</li></ul></li></ol></li><li>three</li></ul>",
        "<ol><li>first</li><li><a href=\"https://example.org/a?b=1&amp;c=2\">second</a></li></ol><p>after</p>",
        "<blockquote><p>quoted</p><p>on two lines</p></blockquote><hr><pre>int main() { return 1 &lt; 2; }\n\n  x</pre>",
        "<p>Inline <span class=\"math\">$a&lt;b_i * c_j$</span> here.</p><pre class=\"math\">$$\\sum_i x_i\n+ y$$</pre>",
        "<table><tr><th align=\"left\">A</th><th align=\"right\">B</th></tr><tr><td>a | b</td><td align=\"right\"><strong>2</strong></td></tr></table>",
        "<p>a <span style=\"color: #ff6666\">red <strong>bold</strong></span> <u>u</u><sub>i</sub></p>",
        "<p>text <img data-attachment-key=\"ABCD2345\" width=\"300\" alt=\"a figure\"> after</p>",
        // what would be something else in Markdown
        "<p>1. not a list</p><p>- nor this</p><p># nor a heading</p><p>&gt; nor a quote</p>",
        "<p>2 * 3 * 4, a_b_c, *x*, **, `, [1] (2), [a](b), $5 and $6$, C:\\new, &lt;u&gt;x&lt;/u&gt;</p>",
        "<p><strong>a</strong><em>b</em> and <em>c <strong>d</strong></em></p>",
        "<p>\u8868\u5f81\u5b66\u4e60\uff1a<strong>\u91cd\u70b9</strong>\u3002</p>",
        "<p>a <a href=\"https://en.wikipedia.org/wiki/X_(y)\">link</a></p>",
    };
    for (auto& body : notes) {
        CAPTURE(body);
        auto m = noteToMarkdown(wrapped(body));
        CAPTURE(m.text);
        CHECK(m.lost.empty());
        auto again = markdownToNoteHtml(m.text);
        CHECK(noteToMarkdown(again).text == m.text);
        CHECK(htmlToText(again) == htmlToText(wrapped(body)));
    }
    // as one would write it
    CHECK(md("<h2>A</h2><p>b <strong>c</strong></p><ul><li>d</li><li>e</li></ul>") == "## A\n\nb **c**\n\n- d\n- e");
    CHECK(md("<ul><li>a<ul><li>b</li></ul></li></ul>") == "- a\n  - b");
    CHECK(md("<p>x</p><p></p><p>y</p>") == "x\n\ny");
    CHECK(noteToMarkdown("<div class=\"zotero-note znv1\">Comment: 9 pages</div>").text == "Comment: 9 pages");
    CHECK(md("<p><span style=\"color: rgb(255, 32, 32)\">x</span></p>") == "<span style=\"color: #ff2020\">x</span>");
    // what it does not say is told
    CHECK(noteToMarkdown(wrapped("<p style=\"text-align: center\">x</p>")).lost.size() == 1);
    CHECK(noteToMarkdown(wrapped("<p><span data-citation=\"x\">(A)</span></p>")).lost.count("data-citation"));
    CHECK(noteToMarkdown(wrapped("<ul><li><p>a</p><p>b</p></li></ul>")).lost.size() == 1);
    CHECK(noteToMarkdown("").text.empty());
    CHECK(noteToMarkdown("<p>open <strong>never closed").text == "open **never closed**");
}

TEST_CASE("Markdown: lists in lists, a list with blank lines in it, a quote of several lines")
{
    CHECK(markdownToNoteHtml("- a\n  - b\n  - c\n    1. d\n- e") ==
          wrapped("<ul><li>a<ul><li>b</li><li>c<ol><li>d</li></ol></li></ul></li><li>e</li></ul>"));
    CHECK(markdownToNoteHtml("1. a\n\n2. b\n\nend") == wrapped("<ol><li>a</li><li>b</li></ol><p>end</p>"));
    CHECK(markdownToNoteHtml("- a\n1. b") == wrapped("<ul><li>a</li></ul><ol><li>b</li></ol>"));
    CHECK(markdownToNoteHtml("> a\n> b") == wrapped("<blockquote><p>a</p><p>b</p></blockquote>"));
    CHECK(markdownToNoteHtml("\\- a") == wrapped("<p>- a</p>"));
    CHECK(markdownToNoteHtml("12\\. a") == wrapped("<p>12. a</p>"));
    CHECK(markdownToNoteHtml("see file\\.txt") == wrapped("<p>see file\\.txt</p>"));
    CHECK(markdownToNoteHtml("<img src=\"x\">") == wrapped("<p>&lt;img src=&quot;x&quot;&gt;</p>"));  // (not one of its own)
    CHECK(markdownToNoteHtml("<em>a</em> <a href=\"https://x.org\">b</a>") == wrapped("<p><em>a</em> <a href=\"https://x.org\">b</a></p>"));
}

TEST_CASE("a part of a note is replaced, and the rest stays to the letter")
{
    const auto note = wrapped("<h1 data-x=\"1\">Title</h1>\n<p style=\"text-align: center\">The <strong>key</strong> is $5.</p>"
                              "<p>Same words. Same words.</p><p><span data-citation=\"%7B\">(Smith, 2020)</span> says so</p>"
                              "<ul><li>a</li><li>b</li></ul><p>The end</p>");
    // words in a paragraph: how it is aligned stays
    CHECK(replaceInNote(note, "The **key** is", "The *new* **key** was") ==
          replaceAll(note, "The <strong>key</strong> is", "The <em>new</em> <strong>key</strong> was"));
    // of a list; a block more; blocks taken out
    CHECK(replaceInNote(note, "- b", "- b\n- c") == replaceAll(note, "<li>b</li>", "<li>b</li><li>c</li>"));
    CHECK(replaceInNote(note, "The end", "The end\n\n## More\n\nof it") == replaceAll(note, "<p>The end</p>", "<p>The end</p><h2>More</h2><p>of it</p>"));
    CHECK(replaceInNote(note, "- a\n- b\n\nThe end", "") == replaceAll(note, "<ul><li>a</li><li>b</li></ul><p>The end</p>", ""));
    CHECK(replaceInNote(note, "# Title", "# Another") == replaceAll(note, "Title", "Another"));
    // a blank is a blank, also at a line's end
    CHECK(replaceInNote(note, "The  **key**\nis", "It is") == replaceAll(note, "The <strong>key</strong> is", "It is"));
    // from the blank line before a paragraph on
    CHECK(replaceInNote(note, "\nThe end", "\nIt ends") == replaceAll(note, "The end", "It ends"));
    CHECK(replaceInNote(note, "\n\nThe end", "") == replaceAll(note, "<p>The end</p>", ""));
    // a table's header stays as it was aligned
    const auto table = wrapped("<table><tr><th align=\"center\">A</th></tr><tr><td>1</td></tr></table>");
    CHECK(replaceInNote(table, "| 1 |", "| 2 |") == replaceAll(table, "1", "2"));
    // not there, more than once, nothing asked for, or what Markdown would lose
    CHECK_THROWS_WITH(replaceInNote(note, "nowhere", "x"), doctest::Contains("does not have those words"));
    CHECK_THROWS_WITH(replaceInNote(note, "Same words", "x"), doctest::Contains("2 times"));
    CHECK_THROWS(replaceInNote(note, " ", "x"));
    CHECK_THROWS_WITH(replaceInNote(note, "says so", "x"), doctest::Contains("data-citation"));
    CHECK_THROWS_WITH(replaceInNote(note, "The **key** is $5.", "# A heading"), doctest::Contains("text-align"));
}

TEST_CASE("formulas that the app cannot draw are told")
{
    auto problem = [](const std::string& tex) {
        int n = 0;
        auto p = formulaProblems("<p><span class=\"math\">$" + htmlEscape(tex) + "$</span></p>", &n);
        CHECK(n == 1);
        return p.empty() ? std::string() : p[0];
    };
    for (auto good : {"x^2", "\\frac{a}{b}", "\\left( a \\right)", "\\begin{aligned} a &= b \\\\ c &= d \\end{aligned}", "\\{ a \\}", "\\mathbb{E}_{x \\sim p}[f(x)]",
                      "\\operatorname{softmax}(z)", "\\lVert x \\rVert_2"})
        CHECK(problem(good).empty());
    CHECK(problem("\\frac{a}{b").find("not closed") != std::string::npos);
    CHECK(problem("a}").find("opens nothing") != std::string::npos);
    CHECK(problem("\\bm{x}").find("\\boldsymbol") != std::string::npos);
    CHECK(problem("\\nosuchthing").find("not known") != std::string::npos);
    CHECK(problem("\\begin{align} a").find("not ended") != std::string::npos);
    CHECK(problem("\\left( a").find("without") != std::string::npos);
    CHECK(problem("\\begin{tikzcd} a \\end{tikzcd}").find("tikzcd") != std::string::npos);
    int n = 0;
    CHECK(formulaProblems("<p>none</p><pre class=\"math\">$$x$$</pre>", &n).empty());
    CHECK(n == 1);
}

TEST_CASE("passages: words found across line ends, hyphens and case, with their sentences")
{
    const std::vector<std::string> pages = {
        "A first page about nothing.\nIt has two lines.",
        "SONIC reports seven days (about 21k GPU-\nhours) of training. Our tracker needs 144 GPU\nhours on one card. Then we eval-\nuate it.",
        "\u8868\u5f81\u5b66\u4e60\u662f\u4e00\u79cd\u65b9\u6cd5\u3002\u5b83\u5f88\u6709\u7528\u3002 The world and RL.",
    };
    auto r = findPassages(pages, "gpu-hours");
    CHECK(r.together);
    REQUIRE(r.found.size() >= 1);
    CHECK(r.found[0].page == 1);
    CHECK(r.found[0].text.find("21k GPU-hours") == std::string::npos);  // (joined: "GPUhours", as a word broken there is)
    CHECK(r.found[0].text.find("SONIC reports") == 0);
    CHECK(findPassages(pages, "evaluate").found.size() == 1);
    CHECK(findPassages(pages, "GPU hours on").found.size() == 1);
    CHECK(findPassages(pages, "\u5b66\u4e60").found.size() == 1);
    CHECK(findPassages(pages, "RL").found.size() == 1);  // (not in "world")
    CHECK(findPassages(pages, "rld").found.empty());
    // apart from each other
    auto near = findPassages(pages, "card SONIC");
    CHECK_FALSE(near.together);
    CHECK(near.found.size() == 1);
    auto none = findPassages(pages, "SONIC banana");
    CHECK(none.found.empty());
    CHECK(none.alone.at("sonic") == 1);
    CHECK(none.alone.at("banana") == 0);
    CHECK(findPassages(pages, " ").found.empty());
    CHECK(findPassages({}, "x").found.empty());
    CHECK(joinLines("mod-\neling of\nit") == "modeling of it");
    CHECK(joinLines("GPU-\nHours") == "GPU- Hours");
}
