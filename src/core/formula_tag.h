#pragma once

#include <map>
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
//
// One that is referred to has a name besides, which stays as its number changes: \vphantom{k3} at
// the end, which takes no room. (KaTeX has no \label.) The reference is a link to the note with it,
// ournotes://item/<library>/<note>?formula=k3 (links.h), and says the number.
struct FormulaTag {
    std::string body;    // the formula without it
    std::string number;  // "1", "3.1", "*"
    bool tagged = false;
    bool counted = false;
    bool bare = false;  // \tag*
    std::string name;
};
FormulaTag readFormulaTag(std::string_view latex);  // (of several, the last)

std::string withFormulaTag(const FormulaTag& tag);  // LaTeX again, its tag at the end
std::string withCountedTag(std::string_view latex, int number);  // in place of the one it has
std::string withoutFormulaTag(std::string_view latex);
std::string shownFormulaNumber(const FormulaTag& tag);  // "(1)"
std::string newFormulaName();
// What a reference is to say that says `said`: the number in the place of each (…) there, "Eq. (2)" too.
// Without one (some of it was just deleted, or it has words of its own) it is let be.
std::string referenceWords(std::string_view said, const std::string& number);
constexpr const char* kFormulaGone = "(?)";  // what a reference says whose formula has no number, or is gone

// In a note's HTML, for what writes notes without the app (ournotes-cli, chats): the numbers counted,
// and what refers to them set right. `self`: the note's own link, ournotes://item/<library>/<note>;
// links in it to #formula-2, the one with that number, or #Words of a heading become real ones.
std::string settleNoteFormulas(std::string_view html, const std::string& self);
// The formulas on lines of their own counted (also $…$ that is a paragraph by itself, $$…$$ then), or
// those that are counted no longer; how many it was
std::string numberNoteFormulas(std::string_view html, bool on, int* changed = nullptr);
// The number shown of the formula of that name; empty: there is none
std::string formulaNumberIn(std::string_view html, const std::string& name);

} // namespace on
