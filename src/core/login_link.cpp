#include "core/login_link.h"

#include <algorithm>
#include <cctype>

#include "core/ascii.h"
#include "core/util.h"

namespace on {

namespace {

constexpr size_t kMostAddress = 300;

// Percent-encoded, but for what a query may have as it is (the shorter, the easier the code is to scan)
std::string encoded(const std::string& s)
{
    std::string out;
    for (char c : s)
        out += c == ':' || c == '/' ? std::string(1, c) : urlEncode(std::string_view(&c, 1));
    return out;
}

bool plain(std::string_view s, std::string_view also)
{
    return std::all_of(s.begin(), s.end(), [&](unsigned char c) { return (c < 0x80 && ascii::isalnum(c)) || also.find((char)c) != also.npos; });
}

} // namespace

bool isUserName(std::string_view name) { return !name.empty() && name.size() <= 64 && plain(name, "_.-"); }

std::optional<std::string> serverAddress(std::string_view text)
{
    auto s = trim(text);
    if (s.size() > kMostAddress)
        return std::nullopt;
    if (s.find("://") == std::string::npos)
        s = "https://" + s;
    const auto after = s.find("://") + 3;
    const auto scheme = toLower(s.substr(0, after));
    if (scheme != "http://" && scheme != "https://")
        return std::nullopt;
    s = scheme + s.substr(after);
    while (s.size() > after && s.back() == '/')
        s.pop_back();
    const auto slash = s.find('/', scheme.size());
    const auto host = s.substr(scheme.size(), slash == std::string::npos ? std::string::npos : slash - scheme.size());
    // (no user@: what looks like the address would be another's; letters of other scripts neither)
    if (host.empty() || !plain(host, ".-_:[]") || (slash != std::string::npos && !plain(s.substr(slash), "/._-~%")))
        return std::nullopt;
    if (hostOf(s).empty())
        return std::nullopt;
    return s;
}

std::string hostOf(const std::string& address)
{
    auto s = address.substr(address.find("://") == std::string::npos ? 0 : address.find("://") + 3);
    s = s.substr(0, s.find('/'));
    if (!s.empty() && s[0] == '[')
        return s.substr(1, s.find(']') == std::string::npos ? std::string::npos : s.find(']') - 1);
    return s.substr(0, s.find(':'));
}

bool isThisComputer(const std::string& address)
{
    const auto host = toLower(hostOf(address));
    return host == "localhost" || endsWith(host, ".localhost") || startsWith(host, "127.") || host == "::1" || host == "0.0.0.0";
}

bool isLoginLink(std::string_view url)
{
    const auto n = kLoginLinkPrefix.size() - 1;
    return url.size() >= n && iequals(url.substr(0, n), kLoginLinkPrefix.substr(0, n)) &&
           (url.size() == n || url[n] == '?' || url[n] == '/');
}

std::string loginLinkUrl(const LoginLink& link)
{
    return std::string(kLoginLinkPrefix) + "server=" + encoded(link.server) + "&user=" + urlEncode(link.user) +
           "&code=" + urlEncode(link.code) + (link.verifyTls ? "" : "&verify=0");
}

std::optional<LoginLink> parseLoginLink(std::string_view text)
{
    const auto url = trim(text);
    if (!isLoginLink(url) || url.size() > 2000)
        return std::nullopt;
    const auto question = url.find('?');
    if (question == std::string::npos)
        return std::nullopt;
    LoginLink out;
    std::string server;
    for (auto& part : split(url.substr(question + 1, url.find('#') - question - 1), '&', true)) {
        const auto eq = part.find('=');
        const auto name = part.substr(0, eq), value = eq == std::string::npos ? std::string() : urlDecode(part.substr(eq + 1));
        if (name == "server")
            server = value;
        else if (name == "user")
            out.user = value;
        else if (name == "code")
            out.code = value;
        else if (name == "verify")
            out.verifyTls = value != "0";
    }
    if (server.find("://") == std::string::npos)
        return std::nullopt;
    auto address = serverAddress(server);
    if (!address || !isUserName(out.user) || out.code.size() < 16 || out.code.size() > 128 || !plain(out.code, ""))
        return std::nullopt;
    out.server = *address;
    return out;
}

} // namespace on
