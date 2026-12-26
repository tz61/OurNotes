#pragma once

#include <functional>
#include <iosfwd>
#include <optional>

#include "cli/commands.h"

// `ournotes-cli mcp`: a Model Context Protocol server on standard input and output, so that
// a chat with Claude (the desktop app) or another MCP client can read the library, and with
// --write change it. Its tools run the commands of ournotes-cli (docs/mcp.md).

struct McpOptions {
    on::fs::path dataDir;  // the library; opened afresh for each tool call
    bool write = false;    // the tools that change the library offered too
    // For a chat at another computer, over the internet (mcp_http.h): of the tools that change the
    // library those that add to it and those whose doing can be put back (kept_changes.h), and none
    // that names a file or needs one of this computer.
    bool remote = false;
    // Apps that show the chat may not follow links of other kinds than https:, as Claude's do not
    // (ournotes://item/...). The address of a page that does (mcp_http.h), which then stands in
    // links in place of ournotes://item/ and ends with '#'; empty: links stay as they are.
    std::string links = {};
    std::string author = "Claude";  // whom notes and annotations made here say they are by
    // Around each tool that is run: its name, its arguments; whether it may have changed something,
    // and what is to be said of that in the answer
    std::function<void(const std::string& tool, const on::Json& args)> before = {};
    std::function<std::string(bool changes)> after = {};
};

// The answer to one JSON-RPC message; nullopt for a notification, or an answer: there is none.
std::optional<on::Json> answerMcp(CommandMap& commands, const McpOptions& options, const on::Json& message);

// Answers JSON-RPC messages, one per line, from `in` on `out` until `in` ends.
void runMcpServer(CommandMap& commands, const McpOptions& options, std::istream& in, std::ostream& out);

// The `mcp` command (registerAllCommands).
void registerMcpCommand(CommandMap& commands);
