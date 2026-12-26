#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

// Where words stand in the text of a PDF or a note, each place with the sentences around it: enough
// to answer from, or to know which page to read.
namespace on {

struct Passage {
    int page = 0;      // which of the texts given
    std::string text;  // its lines joined, words broken at a line's end whole again
};

struct Passages {
    std::vector<Passage> found;  // in the text's order
    // The words stand together as given; else, all of them near each other
    bool together = true;
    std::map<std::string, int> alone;  // when nothing is found: how often each word is there by itself
};

// `words` in any case, without accents, blanks and hyphens as one ("GPU-hours", "GPU hours", "GPU-\nhours");
// those in "quotes" stay together. A place has some `around` bytes, whole sentences where they are short.
Passages findPassages(const std::vector<std::string>& pages, std::string_view words, size_t around = 500);

// A text's lines as paragraphs run on: "mod-\neling" is "modeling"
std::string joinLines(std::string_view text);

} // namespace on
