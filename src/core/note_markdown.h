#pragma once

#include <set>
#include <string>
#include <string_view>
#include <vector>

// A note's HTML as Markdown, the way back of markdownToNoteHtml (core/util.h): what a chat reads
// and changes is shorter so, and the formatting is all there. Each paragraph, heading, list, table
// or formula of the note is a block, a blank line between them.
namespace on {

struct NoteMarkdown {
    std::string text;
    // What of the note Markdown does not say, and what would be gone if this were written back:
    // "text-align", "data-citation"... Empty: it comes back the same.
    std::set<std::string> lost;
};
NoteMarkdown noteToMarkdown(std::string_view html);

// The note with `with` in the place of `old`, words of its Markdown that stand there once (blanks and
// line ends as they come). Only the blocks they are in are written anew: the others stay as they are,
// to the letter. Throws on::Error when they are not there, or more than once, or when what is written
// anew has formatting that Markdown would lose.
std::string replaceInNote(std::string_view html, std::string_view old, std::string_view with);

// What is wrong with the formulas ($…$, $$…$$) of a note, a line for each: a brace or an environment
// not closed, a command the app does not know. (The app shows such a formula's source.)
std::vector<std::string> formulaProblems(std::string_view html, int* formulas = nullptr);

} // namespace on
