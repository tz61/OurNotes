#pragma once

#include <string>
#include <vector>

#include "pdf/document.h"

// How a paper is made up, read from its PDF: its sections, its figures and tables with where they
// are on their pages, and its lists of references. For finding what to read without reading it all.
namespace on::pdf {

struct PaperSection {
    std::string number;  // "3.1", "IV", "A.2"; empty: it has none
    std::string title;   // "Tracking"
    int level = 1;
    int page = 0;
    int line = 0;  // of its heading (PageText::lines); the page's first when it is not found there
    float y = 0;
};

struct PaperFigure {
    std::string name;     // "Figure 3", "Table II", "Algorithm 1"
    std::string caption;  // without the name
    int page = 0;
    Rect area;  // without its caption; empty: not found
};

struct PaperOutline {
    std::vector<PaperSection> sections;  // of the file's own outline, or else found in the text
    bool fromFile = false;
    std::vector<PaperFigure> figures;
};
PaperOutline paperOutline(Document& doc);

// A list of references: from its heading to the first line after its last entry (an appendix, or none)
struct ReferenceSection {
    int page = 0, line = 0;        // PageText::lines
    int endPage = 0, endLine = 0;  // (the document's end: the page after the last, 0)
    bool has(int p, int l) const { return (p > page || (p == page && l >= line)) && (p < endPage || (p == endPage && l < endLine)); }
};
std::vector<ReferenceSection> referenceSections(Document& doc);

} // namespace on::pdf
