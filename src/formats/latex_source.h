#pragma once

#include <map>
#include <string>
#include <vector>

#include "core/util.h"

// A paper's LaTeX, as arXiv has it: its formulas can be copied as they are, which a PDF's text does not
// give. Read by sections, as one file, without what is of no use to a reader: comments, the preamble,
// the references, what draws a figure (its caption stays).
namespace on::formats {

// The .tex files (and the paper's own .sty) of arXiv's source of `id` ("2609.37677", "2609.37677v2",
// "hep-th/9901001"). Kept in `cache` and asked for once. Throws on::Error: arXiv has only a PDF of it, or
// does not answer. No more than one request in three seconds goes to arXiv, as it asks.
std::map<std::string, std::string> arxivSource(const std::string& id, const fs::path& cache);
// Whether it is in the cache already, as files or as known to have none
bool arxivSourceKept(const std::string& id, const fs::path& cache);

struct LatexSection {
    std::string number;  // "3.1", "A.2"; empty: \section*
    std::string title;   // its words, without commands
    int level = 1;
    size_t from = 0, to = 0;  // in LatexPaper::body, with the sections in it
};

struct LatexPaper {
    std::string body;  // without the preamble; before the first section: the title, the abstract
    std::vector<LatexSection> sections;
    std::map<std::string, std::string> macros;  // "\\skill": its definition, as it is written
};
LatexPaper readLatex(const std::map<std::string, std::string>& files);

// The definitions of the paper's own commands that `text` uses, and those that they use, a line each
std::string macrosFor(const LatexPaper& paper, const std::string& text);

// "3", "3.1", "Sec. 3", "III", "A", "Method", "abstract": which section that is; -1: none
int findSection(const std::vector<LatexSection>& sections, const std::string& spec);

} // namespace on::formats
