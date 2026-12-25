#pragma once

#include <optional>
#include <string>
#include <string_view>

namespace on {

// A link that signs another device in to an ournotesd server, shown as a QR code and as text:
//
//   ournotes://login?server=https://example.org:8642&user=alice&code=...[&verify=0]
//
// The code is one the server made for this (POST /login-code): good for one device and a few
// minutes. There is no password in the link, and no token: the device gets one of its own for the
// code. Who has the link can sign in as the user as long as the code is good.
//
// Links come from anywhere (another app, a code on a poster). So nothing is done with one, and
// nothing is asked of the server in it, before the user has seen the server's address and the
// name in it and agreed.
struct LoginLink {
    std::string server;     // its address, without a / at the end
    std::string user;
    std::string code;
    bool verifyTls = true;  // false: its certificate is one of its own making
};

constexpr std::string_view kLoginLinkPrefix = "ournotes://login?";

bool isLoginLink(std::string_view url);  // meant to be one, whether it can be read or not
std::string loginLinkUrl(const LoginLink& link);
// nullopt: not one, or one with an address, a name or a code that cannot be right
std::optional<LoginLink> parseLoginLink(std::string_view url);

// A server's address as it is kept: http or https, a host, perhaps a port and a path, no / at the
// end; "https://" put before one without. nullopt: it is none.
std::optional<std::string> serverAddress(std::string_view text);
std::string hostOf(const std::string& address);          // "example.org", "::1"
bool isThisComputer(const std::string& address);         // localhost and the like: no other device gets there
bool isUserName(std::string_view name);                  // as ournotesd takes them: 1 to 64 of A-Z a-z 0-9 _ . -

} // namespace on
