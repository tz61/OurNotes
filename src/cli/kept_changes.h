#pragma once

#include <map>
#include <set>

#include "cli/commands.h"

// What a chat changed or deleted (`mcp --write`, and over the internet: mcp_http.h), with what was
// there before: in DIR/changes.json beside the library, so that it can be put back. Only of
// the tools that change something; the last changes, and no more than a few MB. What was added is
// kept too: undone, it goes to the trash (an annotation, which has none, is deleted).
class KeptChanges {
public:
    explicit KeptChanges(on::fs::path dir);
    static bool keeps(const std::string& tool);  // what this one changes

    // Before a tool runs: what it is about to change is written down. Throws when it cannot be,
    // and the tool is not to run then.
    void before(on::Library& lib, const std::string& tool, const on::Json& args);
    // After it: the change's number; 0 when everything is as it was
    int64_t after(on::Library& lib);

private:
    on::fs::path file_;
    std::string adding_;                                         // the tool, one that makes new things
    std::map<std::string, std::set<std::string>> there_, collections_;  // what there was before it, by library
};

// mcp-changes [--limit N]            the last changes, as JSON
// mcp-undo NUMBER [--anyway]         what was there before one of them put back; not over what was
//                                    changed again since, unless --anyway
void registerKeptChangesCommands(CommandMap& commands);
