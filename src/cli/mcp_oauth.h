#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/util.h"

namespace httplib {
class Server;
}

// How a chat gets to the library of a user who signs in to it in a browser (OAuth 2.1, as MCP has it):
// ChatGPT and Gemini know no other way, Claude takes this too. The user gives the address …/mcp to the
// chat, which leads them to a page of this server: there they sign in to their own ournotesd, with the
// password or a code that a device of theirs shows, and say whether the chat may also change things.
//
// The chat gets tokens of this server's own, good for the tools here alone: one for an hour, and one to
// get the next with, each used once. Behind them is a token of the ournotesd for this chat, which
// `ournotesd tokens` lists by the chat's name and takes back. It is kept here only in a form that the
// chat's token opens: what lies on the disk is of no use by itself.
class McpOAuth {
public:
    struct Options {
        std::string issuer;    // this server's address for the world, "https://mcp.example.org"
        std::string resource;  // that of the tools: issuer + "/mcp"
        on::fs::path file;     // the clients and what was allowed
        std::string server;    // the ournotesd
        bool verifyTls = true;
        std::vector<std::string> alsoTo;  // hosts that users may be sent back to, beside those of the chats known here
        int accessSeconds = 3600;
    };
    explicit McpOAuth(Options options);
    ~McpOAuth();

    void mount(httplib::Server& server);  // /.well-known/oauth-…, /oauth/…

    struct Grant {
        std::string token;   // of the ournotesd
        std::string chat;    // "ChatGPT"
        bool write = false;  // may it change things?
    };
    static bool isOurs(const std::string& token);         // one of these, not an ournotesd's
    std::optional<Grant> grantOf(const std::string& token);  // nullopt: too old, taken back, never given
    void forget(const std::string& token);                // the ournotesd does not know it any more
    std::string challenge(bool wrong) const;              // for WWW-Authenticate

private:
    struct State;
    std::shared_ptr<State> state_;
};
