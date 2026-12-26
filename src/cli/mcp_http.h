#pragma once

#include <chrono>
#include <memory>
#include <string>
#include <vector>

#include "cli/mcp_server.h"

namespace httplib {
class Server;
}

// `ournotes-cli mcp --http`: the tools of mcp_server.h for a chat that is not on this computer,
// as Claude on the web and the phone. It runs beside an ournotesd server, behind a reverse
// proxy, and speaks MCP's Streamable HTTP at /mcp.
//
// Who asks shows a token of that ournotesd (`Authorization: Bearer`), which says whose library
// it is: a token taken back there is of no use here either, and none is written down. Or a token that this
// server gave a chat which the user let in (mcp_oauth.h). Each user's library
// has a copy here, synced before a tool runs and after one that changed something, so that the
// tools are those of ournotes-cli; the files of its PDFs come as they are read, and few are kept.
struct McpHttpOptions {
    on::fs::path dir;    // the copies, each in a folder of its own
    std::string server;  // the ournotesd's address
    bool verifyTls = true;
    std::chrono::milliseconds fresh{3000};   // so long a copy is not synced again before reading
    std::chrono::milliseconds known{60000};  // so long a token is not asked about again
    size_t keptFiles = 8;                   // PDFs of a user kept here, those read last
    // Where a browser finds this server's page that opens links in OurNotes, such as
    // "https://example.org/o/": links are given out by way of it, since Claude's apps follow no
    // others. Empty: as ournotes://item/...
    std::string links = {};
    // Read the text and the outline of every PDF ahead, one after the other while nothing is asked, so
    // that all of them can be searched; and fetch arXiv's LaTeX of its papers. That is done as soon as
    // something new comes to the ournotesd: from the start on for the users whose tokens are in
    // tokenFile (a line each), and for the others from their chat's first request on, with the token
    // that it showed, which stays in memory for that and nowhere else.
    bool readAhead = false;
    on::fs::path tokenFile = {};
    bool latexAhead = false;
    std::chrono::milliseconds settle{5000};  // waited after a change on the ournotesd, for the rest of it
    // This server's address for the world ("https://mcp.example.org"): then chats sign in with OAuth
    // too, as ChatGPT and Gemini want it (mcp_oauth.h). Empty: with a token of the ournotesd only.
    std::string address = {};
    std::vector<std::string> oauthAlso = {};  // hosts users may be sent back to, beside those known
    bool log = false;                       // a line for each request: who and which tool, not what
};

class McpHttpServer {
public:
    McpHttpServer(CommandMap& commands, McpHttpOptions options);
    ~McpHttpServer();
    void mount(httplib::Server& server);  // the server is to end before this goes

private:
    struct State;
    std::unique_ptr<State> state_;
};

// mcp --http [HOST:]PORT --server URL [--insecure] [--address URL] [--links URL] [--data-dir DIR]
int serveMcpHttp(Args& args);
