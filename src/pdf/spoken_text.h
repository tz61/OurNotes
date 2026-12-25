#pragma once

#include <string>
#include <vector>

#include "pdf/document.h"

// A page's text as it is read aloud (see gui/read_aloud.h): its words in reading order, in
// sentences. Left out are page numbers, running heads and feet, a stamp up the side, what is
// written in figures and tables, citations ("[12]", "(Smith et al., 2020)"), footnote marks,
// addresses, and formulas longer than one can follow by ear; short ones are said ("theta equals
// 0.5"). A caption or a footnote that comes in the middle of a sentence is read after it.
namespace on::pdf {

struct SpokenWord {
    std::string text;  // as it is said, with its punctuation: "models.", "theta"
    int from = 0, to = 0;     // its characters on the page (PageText::chars)
    std::vector<Rect> boxes;  // where it is; several when it is broken at a line's end
    bool ends = false;        // a sentence ends with it
    bool joined = false;      // no space before it (Chinese, Japanese)
};

struct SpokenPage {
    std::vector<SpokenWord> words;
    // The page's own text (without captions and footnotes) goes on from the page before it, and on
    // the page after it, if that is so there as well
    bool fromBefore = false, goesOn = false;
    int first = 0, last = -1;  // that text's first and last word (words)
    bool broken = false;       // that last word ends with a hyphen: its other half is on the next page
};

SpokenPage spokenPage(Document& doc, int page);

// "imple" and "mentation" (hyphen: as it was written, "imple-"), broken at the end of a line. The
// hyphen stays in "peg-in-hole"
std::string joinBroken(const std::string& hyphened, const std::string& rest);

} // namespace on::pdf
