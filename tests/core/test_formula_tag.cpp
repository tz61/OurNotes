#include <doctest.h>

#include "core/formula_tag.h"

using namespace on;

TEST_CASE("a formula's number is read out of its LaTeX, and put back at its end")
{
    struct Case {
        const char *latex, *body, *shown, *settled;
        bool counted;
    };
    for (auto& c : {
             Case{"E = mc^2", "E = mc^2", "", "E = mc^2", false},
             Case{"E = mc^2 \\tag{1{}}", "E = mc^2", "(1)", "E = mc^2 \\tag{1{}}", true},
             Case{"E = mc^2 \\tag{7}", "E = mc^2", "(7)", "E = mc^2 \\tag{7}", false},
             Case{"\\tag{3.1} a = b", "a = b", "(3.1)", "a = b \\tag{3.1}", false},
             Case{"a \\tag* {*} + b", "a + b", "*", "a + b \\tag*{*}", false},
             Case{"a = \\alpha\\tag{2{}}b", "a = \\alpha b", "(2)", "a = \\alpha b \\tag{2{}}", true},
             Case{"a \\tag{}", "a", "", "a \\tag{}", true},
             Case{"a \\tag{1} \\tag{12{}}", "a", "(12)", "a \\tag{12{}}", true},
             Case{"a \\tag{2{}\\vphantom{k3}}", "a", "(2)", "a \\tag{2{}\\vphantom{k3}}", true},
             Case{"a \\tag{7\\vphantom{k3}}", "a", "(7)", "a \\tag{7\\vphantom{k3}}", false},
             Case{"a \\tag{A\\{1\\}{}}", "a", "(A\\{1\\}{})", "a \\tag{A\\{1\\}{}}", false},
             // no numbers
             Case{"a \\\\tag{1}", "a \\\\tag{1}", "", "a \\\\tag{1}", false},
             Case{"a \\tagged{1}", "a \\tagged{1}", "", "a \\tagged{1}", false},
             Case{"a \\tag{1", "a \\tag{1", "", "a \\tag{1", false},
             Case{"a \\tag", "a \\tag", "", "a \\tag", false},
             Case{"\\", "\\", "", "\\", false},
         }) {
        CAPTURE(c.latex);
        const auto tag = readFormulaTag(c.latex);
        CHECK(tag.body == c.body);
        CHECK(shownFormulaNumber(tag) == c.shown);
        CHECK(tag.counted == c.counted);
        CHECK(withFormulaTag(tag) == c.settled);
        CHECK(withFormulaTag(readFormulaTag(c.settled)) == c.settled);
        CHECK(withoutFormulaTag(c.latex) == c.body);
    }
    CHECK(withCountedTag("a = b", 3) == "a = b \\tag{3{}}");
    CHECK(withCountedTag("a = b \\tag*{7}", 3) == "a = b \\tag{3{}}");
}

TEST_CASE("a note's formulas are counted, and what refers to them says their number")
{
    const std::string self = "ournotes://item/abc123/ABCD2345";
    auto pre = [](const std::string& tex) { return "<pre class=\"math\">$$" + tex + "$$</pre>"; };
    auto to = [&](const std::string& name, const std::string& says) { return "<a href=\"" + self + "?formula=" + name + "\">" + says + "</a>"; };
    // counted, whatever stood there; those by hand not
    CHECK(settleNoteFormulas("<p>a</p>" + pre("x \\tag{4{}}") + pre("y \\tag{7}") + pre("z \\tag{}"), self) ==
          "<p>a</p>" + pre("x \\tag{1{}}") + pre("y \\tag{7}") + pre("z \\tag{2{}}"));
    // references follow their formula; to none, they say so
    const auto name = std::string("\\vphantom{k3}");
    CHECK(settleNoteFormulas(pre("x \\tag{}") + pre("y \\tag{1{}" + name + "}") + "<p>by " + to("k3", "(1)") + " and " + to("gone", "(9)") + "</p>", self) ==
          pre("x \\tag{1{}}") + pre("y \\tag{2{}" + name + "}") + "<p>by " + to("k3", "(2)") + " and " + to("gone", "(?)") + "</p>");
    CHECK(referenceWords("(1)", "(2)") == "(2)");
    CHECK(referenceWords("Eqs. (1) and (1)", "(3.1)") == "Eqs. (3.1) and (3.1)");
    CHECK(referenceWords("(1", "(2)") == "(1");
    CHECK(referenceWords("the loss", "(2)") == "the loss");
    CHECK(settleNoteFormulas(pre("x \\tag{1{}" + name + "}") + "<p>" + to("k3", "(5") + to("k3", "<b>)</b>") + " " + to("k3", "Eq. (5)") + "</p>", self) ==
          pre("x \\tag{1{}" + name + "}") + "<p>" + to("k3", "(1)") + " " + to("k3", "Eq. (1)") + "</p>");
    // one of another note is not looked at here
    const std::string other = "<p><a href=\"ournotes://item/abc123/ZZZZ2345?formula=k3\">(5)</a></p>" + pre("x \\tag{1{}}");
    CHECK(settleNoteFormulas(other, self) == other);
    // written by a chat: to the number, and to a heading
    const auto made = settleNoteFormulas("<h2>What it is</h2>" + pre("x \\tag{}") + pre("y \\tag{3.1}") + "<p><a href=\"#formula-1\">so</a>, <a href=\"#formula-3.1\">(3.1)</a>, <a href=\"#what-it-is\">there</a>, <a href=\"#nowhere\">n</a></p>", self);
    const auto first = readFormulaTag(made.substr(made.find("$$") + 2, made.find("$$</pre>") - made.find("$$") - 2));
    CHECK(first.number == "1");
    CHECK(first.name.size() == 5);
    CHECK(made.find(to(first.name, "(1)")) != std::string::npos);
    CHECK(made.find("\">(3.1)</a>") != std::string::npos);
    CHECK(made.find("<a href=\"" + self + "?heading=What%20it%20is\">there</a>") != std::string::npos);
    CHECK(made.find("<a href=\"#nowhere\">n</a>") != std::string::npos);
    CHECK(settleNoteFormulas(made, self) == made);
    CHECK(formulaNumberIn(made, first.name) == "(1)");
    CHECK(formulaNumberIn(made, "other").empty());
    // all of them, also in single dollars where one is a paragraph; not in a cell or a list
    const std::string span = "<span class=\"math\">$\\displaystyle a &lt; b$</span>";
    const std::string note = "<div data-schema-version=\"9\"><p>w " + span + "</p><p>" + span + "</p><p><span style=\"color: #ff6666\">" + span + "</span></p><ul><li>" + span +
                             "</li></ul><table><tr><td><p>" + span + "</p></td></tr></table>" + pre("c \\tag{7}") + pre("d") + "</div>";
    int changed = 0;
    const auto all = settleNoteFormulas(numberNoteFormulas(note, true, &changed), self);
    CHECK(changed == 3);
    CHECK(all == "<div data-schema-version=\"9\"><p>w " + span + "</p>" + pre("a &lt; b \\tag{1{}}") + "<pre class=\"math\" style=\"color: #ff6666\">$$a &lt; b \\tag{2{}}$$</pre><ul><li>" + span +
                     "</li></ul><table><tr><td><p>" + span + "</p></td></tr></table>" + pre("c \\tag{7}") + pre("d \\tag{3{}}") + "</div>");
    CHECK(numberNoteFormulas(all, true, &changed) == all);
    CHECK(changed == 0);
    CHECK(numberNoteFormulas(all, false, &changed).find("{}}") == std::string::npos);
    CHECK(changed == 3);
}
