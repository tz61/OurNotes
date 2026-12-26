#pragma once

#include <optional>
#include <string>
#include <vector>

#include "cli/commands.h"

// What a chat reads of a paper: its text by pages or sections, its outline, its LaTeX, the places of
// words in it. What was read from a PDF once is kept beside the library: its text in the full-text
// index, its outline and arXiv's source in the folder "papers".

// Is all of a PDF kept, so that its file is not needed to answer?
bool paperIsRead(on::Library& lib, int64_t id, const on::Json& pdf);
// Reads a PDF that is here and keeps its text and outline, if they are not. False: it cannot be read.
bool readPaper(on::Library& lib, int64_t id, const on::Json& pdf);
// The arXiv ID of an item, with its version where the item's PDF says which ("2609.37677v2"); or empty
std::string arxivIdOf(on::Library& lib, int64_t id, const on::Json& item);
on::fs::path arxivCache(on::Library& lib);
// The items that have such an ID and a PDF: library and arXiv ID, each ID once
std::vector<std::pair<int64_t, std::string>> arxivPapers(on::Library& lib);

// `text KEY`, of a PDF
int printPaper(on::Library& lib, Args& args, int64_t id, const on::Json& item, const on::Json& pdf);
void registerPaperCommands(CommandMap& commands);
// chat-search WORDS, chat-fetch KEY: as ChatGPT wants to search anything ({"results": [{"id", "title",
// "url"}]}) and to read what it found ({"id", "title", "text", "url"}), as JSON
void registerChatCommands(CommandMap& commands);
