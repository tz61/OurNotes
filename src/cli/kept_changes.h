#pragma once

#include "cli/commands.h"

// What Claude changed or deleted over the internet (mcp_http.h), with what was there before: in
// DIR/changes.json beside the user's copy of the library, so that it can be put back. Only of
// the tools that replace or delete something; the last changes, and no more than a few MB.
class KeptChanges {
public:
    explicit KeptChanges(on::fs::path dir);

    // Before a tool runs: what it is about to change is written down. Throws when it cannot be,
    // and the tool is not to run then.
    void before(on::Library& lib, const std::string& tool, const on::Json& args);
    // After it: the change's number; 0 when everything is as it was
    int64_t after(on::Library& lib);

private:
    on::fs::path file_;
};

// mcp-changes [--limit N]            the last changes, as JSON
// mcp-undo NUMBER [--anyway]         what was there before one of them put back; not over what was
//                                    changed again since, unless --anyway
void registerKeptChangesCommands(CommandMap& commands);
