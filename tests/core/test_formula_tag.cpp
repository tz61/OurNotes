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
