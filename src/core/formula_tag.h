#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace on {

// The number of a formula: \tag{1} in its LaTeX, as LaTeX, KaTeX (Zotero's notes) and MathJax have
// it; shown as (1) at the end of its line, \tag*{1} without the brackets.
//
// One that is counted has an empty group after it, \tag{1{}}, which is seen nowhere: these are 1, 2,
// 3... down the note, whatever is put in or taken out between them. \tag{} is one not counted yet.
// Any other was written by hand, a paper's (7) or (3.1): it stays as it is, and is not counted.
struct FormulaTag {
    std::string body;    // the formula without it
    std::string number;  // "1", "3.1", "*"
    bool tagged = false;
    bool counted = false;
    bool bare = false;  // \tag*
};
FormulaTag readFormulaTag(std::string_view latex);  // (of several, the last)

std::string withFormulaTag(const FormulaTag& tag);  // LaTeX again, its tag at the end
std::string withCountedTag(std::string_view latex, int number);  // in place of the one it has
std::string withoutFormulaTag(std::string_view latex);
std::string shownFormulaNumber(const FormulaTag& tag);  // "(1)"

} // namespace on
