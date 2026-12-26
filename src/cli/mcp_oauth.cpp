#include "cli/mcp_oauth.h"

#include <httplib.h>

#include <algorithm>
#include <chrono>
#include <ctime>
#include <map>
#include <mutex>
#include <set>

#include "core/ascii.h"
#include "core/hash.h"
#include "core/json.h"
#include "core/login_link.h"
#include "core/sync/protocol.h"
#include "sync/http_transport.h"

using namespace on;
using httplib::Request;
using httplib::Response;
using Clock = std::chrono::steady_clock;

namespace {

constexpr const char* kAccess = "oat_";
constexpr const char* kRefresh = "ort_";
constexpr size_t kMostClients = 200, kMostGrants = 200, kMostAsked = 500;
constexpr std::chrono::minutes kToDecide{15};    // from the page shown to the answer
constexpr std::chrono::seconds kCode{300};       // that a code is good for
constexpr int64_t kGrace = 60;                   // seconds in which a used refresh token may come again (its answer was lost)
constexpr int64_t kUnused = 90 * 24 * 3600;      // after which a chat that did not come is forgotten

// The chats known here, by the host that they have users sent back to. A page anywhere can ask to be let
// in under any name: by the host alone it is told who gets the answer.
const std::map<std::string, std::string>& knownHosts()
{
    static const std::map<std::string, std::string> hosts = {
        {"chatgpt.com", "ChatGPT"},
        {"claude.ai", "Claude"},
        {"claude.com", "Claude"},
        // (developers.google.com/connected-apps/mcp/oauth: Gemini names all three when it registers)
        {"oauth-redirect.googleusercontent.com", "Gemini"},
        {"oauth-redirect-sandbox.googleusercontent.com", "Gemini"},
        {"oauth-redirect-test.googleusercontent.com", "Gemini"},
        {"gemini.google.com", "Gemini"},
        {"vertexaisearch.cloud.google.com", "Gemini"},
    };
    return hosts;
}

int64_t now() { return (int64_t)std::time(nullptr); }

struct Address {
    std::string scheme, host, port, path;  // path with the query
};

std::optional<Address> parseAddress(const std::string& url)
{
    Address a;
    if (url.size() > 2000 || std::any_of(url.begin(), url.end(), [](char c) { return (unsigned char)c <= ' ' || (unsigned char)c >= 0x7f || c == '\\' || c == '"' || c == '<' || c == '>'; }))
        return std::nullopt;
    auto at = url.find("://");
    if (at == std::string::npos || url.find('#') != std::string::npos)
        return std::nullopt;
    a.scheme = toLower(url.substr(0, at));
    auto rest = url.substr(at + 3);
    auto slash = rest.find_first_of("/?");
    auto host = rest.substr(0, slash);
    a.path = slash == std::string::npos ? "" : rest.substr(slash);
    if (host.empty() || host.find('@') != std::string::npos)
        return std::nullopt;
    auto colon = host.rfind(':');
    if (colon != std::string::npos && host.back() != ']') {
        a.port = host.substr(colon + 1);
        host.resize(colon);
    }
    a.host = toLower(host);
    if (a.host.empty() || a.port.find_first_not_of("0123456789") != std::string::npos)
        return std::nullopt;
    return a;
}

bool isLoopback(const Address& a) { return a.scheme == "http" && (a.host == "127.0.0.1" || a.host == "localhost" || a.host == "[::1]"); }

// As registered; on this computer, at any port (a program takes one that is free)
bool sameRedirect(const std::string& given, const std::string& registered)
{
    if (given == registered)
        return true;
    auto a = parseAddress(given), b = parseAddress(registered);
    return a && b && isLoopback(*a) && isLoopback(*b) && a->host == b->host && a->path == b->path;
}

std::string base64Url(const std::string& in)
{
    static const char* letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
    std::string out;
    uint32_t bits = 0;
    int have = 0;
    for (unsigned char c : in) {
        bits = bits << 8 | c;
        have += 8;
        while (have >= 6) {
            have -= 6;
            out += letters[(bits >> have) & 63];
        }
    }
    if (have)
        out += letters[(bits << (6 - have)) & 63];
    return out;
}

std::string fromBase64(const std::string& in)
{
    static const std::string letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    uint32_t bits = 0;
    int have = 0;
    for (char c : in) {
        auto v = letters.find(c);
        if (v == std::string::npos)
            break;
        bits = bits << 6 | (uint32_t)v;
        if ((have += 6) >= 8) {
            have -= 8;
            out += char(bits >> have & 255);
        }
    }
    return out;
}

std::string sha256(const std::string& s)
{
    Sha256 h;
    h.update(s.data(), s.size());
    return h.digest();
}

std::string nameOf(const std::string& secret) { return sha256Hex("ournotes " + secret); }

// `data` as only who has `secret` (32 random bytes) reads it; done twice it is there again
std::string boxed(const std::string& secret, const std::string& data)
{
    std::string out = data;
    for (size_t i = 0; i < data.size(); i += 32) {
        auto key = hmacSha256(secret, "ournotes mcp box " + std::to_string(i / 32));
        for (size_t k = i; k < std::min(i + 32, data.size()); ++k)
            out[k] = char(out[k] ^ key[k - i]);
    }
    return out;
}

std::string fromHex(const std::string& s)
{
    std::string out;
    auto digit = [](char c) { return c >= 'a' ? c - 'a' + 10 : c - '0'; };
    for (size_t i = 0; i + 1 < s.size(); i += 2)
        out += char(digit(s[i]) << 4 | digit(s[i + 1]));
    return out;
}

std::string param(const Request& req, const char* name)
{
    return req.get_param_value_count(name) == 1 ? req.get_param_value(name) : std::string();
}

void noStore(Response& res)
{
    res.set_header("Cache-Control", "no-store");
    res.set_header("Pragma", "no-cache");
}

void sendJson(Response& res, int status, const Json& j)
{
    res.status = status;
    noStore(res);
    res.set_content(j.dump(-1, ' ', false, Json::error_handler_t::replace), "application/json");
}

void sendError(Response& res, int status, const char* error, const std::string& about)
{
    sendJson(res, status, Json{{"error", error}, {"error_description", about}});
}

const char* const kStyle = R"css(
:root { color-scheme: light dark; --line: color-mix(in srgb, CanvasText 22%, transparent); }
* { box-sizing: border-box; }
body { margin: 0; min-height: 100vh; display: flex; align-items: center; justify-content: center; font: 16px/1.5 system-ui, sans-serif; background: Canvas; color: CanvasText; }
main { padding: 28px 24px; width: 100%; max-width: 25em; }
h1 { font-size: 22px; line-height: 1.3; margin: 0 0 14px; }
p { margin: 0 0 14px; }
label { display: block; margin: 0 0 12px; font-size: 14px; font-weight: 600; }
input[type=text], input[type=password] { display: block; width: 100%; margin-top: 4px; padding: 10px 12px; font: inherit; font-weight: 400; font-size: 16px; border: 1px solid var(--line); border-radius: 10px; background: Field; color: FieldText; }
.check { display: flex; gap: 10px; font-weight: 400; font-size: 15px; margin: 4px 0 18px; }
.check input { margin: 4px 0 0; flex: none; width: 18px; height: 18px; }
.buttons { display: flex; gap: 10px; }
button { flex: 1; padding: 12px; font: inherit; font-weight: 600; border-radius: 12px; border: 1px solid var(--line); background: transparent; color: inherit; cursor: pointer; }
button.yes { background: #2f5bd8; border-color: #2f5bd8; color: #fff; }
.small { font-size: 14px; opacity: .72; }
.wrong { padding: 10px 12px; border-radius: 10px; background: color-mix(in srgb, #d0342c 16%, transparent); }
details { margin: 0 0 14px; } summary { cursor: pointer; font-size: 14px; margin-bottom: 10px; }
)css";

void sendPage(Response& res, int status, const std::string& title, const std::string& body)
{
    res.status = status;
    noStore(res);
    // (form-action holds for every step of the way that a form's answer leads on: to the chat, which may
    // send the browser on to other addresses of its own, as Google does. So not to the first one alone)
    res.set_header("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; form-action 'self' https: http://127.0.0.1:* http://localhost:*; "
                                              "base-uri 'none'; frame-ancestors 'none'");
    res.set_header("X-Frame-Options", "DENY");
    res.set_header("X-Content-Type-Options", "nosniff");
    res.set_header("Referrer-Policy", "no-referrer");
    res.set_content("<!doctype html>\n<html lang=\"en\">\n<meta charset=\"utf-8\">\n<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                    "<meta name=\"robots\" content=\"noindex\">\n<title>" + htmlEscape(title) + "</title>\n<style>" + kStyle + "</style>\n<main>\n" + body + "\n</main>\n</html>\n",
                    "text/html; charset=utf-8");
}

std::string withParams(const std::string& url, const std::vector<std::pair<std::string, std::string>>& params)
{
    std::string out = url;
    char sep = url.find('?') == std::string::npos ? '?' : '&';
    for (auto& [name, value] : params) {
        out += sep + name + "=" + urlEncode(value);
        sep = '&';
    }
    return out;
}

} // namespace

struct McpOAuth::State {
    Options options;
    std::mutex mutex;
    Json kept;  // {"clients": {id: ...}, "grants": [...]}

    // What a chat has asked for and the user has not answered yet
    struct Asked {
        std::string client, chat, host, redirect, state, challenge;
        bool loopback = false, mayWrite = true;
        Clock::time_point until;
        std::string answer;  // where the user was sent with it: there again, when the button is pressed twice
    };
    std::map<std::string, Asked> asked;
    struct Code {
        std::string client, redirect, challenge, token, chat, user;
        bool write = false;
        Clock::time_point until;
    };
    std::map<std::string, Code> codes;        // by their names
    std::map<std::string, std::string> spent;  // codes used: the grant that came of each
    std::map<std::string, std::pair<Json, Clock::time_point>> documents;  // clients that are described at an address of theirs

    explicit State(Options o) : options(std::move(o))
    {
        std::error_code ec;
        if (fs::is_regular_file(options.file, ec))
            kept = Json::parse(readFile(options.file), nullptr, false);
        if (!kept.is_object() || !kept["clients"].is_object() || !kept["grants"].is_array())
            kept = Json{{"clients", Json::object()}, {"grants", Json::array()}};
    }

    void save()  // (locked)
    {
        auto& grants = kept["grants"];
        for (size_t i = 0; i < grants.size();)
            if (now() - jint(grants[i], "used") > kUnused)
                grants.erase(i);
            else
                ++i;
        while (grants.size() > kMostGrants)
            grants.erase((size_t)0);
        auto& clients = kept["clients"];
        while (clients.size() > kMostClients) {  // the oldest that nothing was allowed to
            std::string oldest;
            int64_t since = INT64_MAX;
            for (auto& [id, c] : clients.items()) {
                const bool used = std::any_of(grants.begin(), grants.end(), [&](const Json& g) { return jstr(g, "client") == id; });
                if (!used && jint(c, "since") < since)
                    since = jint(c, "since"), oldest = id;
            }
            if (oldest.empty())
                break;
            clients.erase(oldest);
        }
        writeFileAtomic(options.file, kept.dump());
#ifndef _WIN32
        std::error_code ec;
        fs::permissions(options.file, fs::perms::owner_read | fs::perms::owner_write, ec);
#endif
    }

    bool allowedHost(const std::string& host) const
    {
        return knownHosts().count(host) || std::find(options.alsoTo.begin(), options.alsoTo.end(), host) != options.alsoTo.end();
    }

    bool allowedRedirect(const std::string& url) const
    {
        auto a = parseAddress(url);
        return a && (isLoopback(*a) || (a->scheme == "https" && (a->port.empty() || a->port == "443") && allowedHost(a->host)));
    }

    // --- clients -----------------------------------------------------------------------------------

    // {"name", "redirects", "secret"?}; null: none. One whose ID is an address is described there: of
    // the chats known here alone, so that nobody has this server fetch what they like.
    Json clientOf(const std::string& id)
    {
        {
            std::lock_guard lock(mutex);
            if (kept["clients"].contains(id))
                return kept["clients"][id];
            if (auto it = documents.find(id); it != documents.end() && Clock::now() < it->second.second)
                return it->second.first;
        }
        auto a = parseAddress(id);
        if (!a || a->scheme != "https" || !a->port.empty() || !allowedHost(a->host) || a->path.size() < 2)
            return nullptr;
        httplib::Client http("https://" + a->host);
        http.set_connection_timeout(8);
        http.set_read_timeout(8);
        http.set_follow_location(false);
        std::string body;
        auto res = http.Get(a->path, {{"Accept", "application/json"}, {"User-Agent", "OurNotes"}}, [&](const char* data, size_t n) {
            body.append(data, n);
            return body.size() < 65536;
        });
        if (!res || res->status != 200)
            return nullptr;
        auto j = Json::parse(body, nullptr, false);
        if (!j.is_object() || jstr(j, "client_id") != id || !j.contains("redirect_uris") || !j["redirect_uris"].is_array())
            return nullptr;
        Json redirects = Json::array();
        for (auto& r : j["redirect_uris"])
            if (r.is_string() && allowedRedirect(r.get<std::string>()))
                redirects.push_back(r);
        if (redirects.empty())
            return nullptr;
        Json client{{"name", jstr(j, "client_name").substr(0, 60)}, {"redirects", redirects}};
        std::lock_guard lock(mutex);
        if (documents.size() > 50)
            documents.clear();
        documents[id] = {client, Clock::now() + std::chrono::hours(1)};
        return client;
    }

    void registerClient(const Request& req, Response& res)
    {
        auto j = Json::parse(req.body, nullptr, false);
        if (!j.is_object())
            return sendError(res, 400, "invalid_client_metadata", "a JSON object is wanted");
        // Of several addresses those that users may be sent back to are registered, and the answer says
        // which (RFC 7591); with none of them the client is of no use here
        Json redirects = Json::array();
        if (j.contains("redirect_uris") && j["redirect_uris"].is_array())
            for (auto& r : j["redirect_uris"]) {
                const auto to = r.is_string() ? r.get<std::string>() : std::string();
                if (redirects.size() < 20 && allowedRedirect(to)) {
                    redirects.push_back(r);
                    continue;
                }
                auto a = parseAddress(to);
                std::fprintf(stderr, "%s oauth: not sent back to: %.80s\n", nowIso().c_str(), a ? (a->scheme + "://" + a->host).c_str() : "what is no address");
            }
        if (redirects.empty())
            return sendError(res, 400, "invalid_redirect_uri", "this server sends its users back to ChatGPT, Claude, Gemini and programs on their own computer only (--oauth-also)");
        auto method = jstr(j, "token_endpoint_auth_method");
        if (method.empty())
            method = "client_secret_basic";  // (as RFC 7591 has it)
        if (method != "none" && method != "client_secret_basic" && method != "client_secret_post")
            return sendError(res, 400, "invalid_client_metadata", "token_endpoint_auth_method: none, client_secret_basic or client_secret_post");
        const auto id = "ocl_" + randomToken(16);
        Json client{{"name", jstr(j, "client_name").substr(0, 60)}, {"redirects", redirects}, {"since", now()}};
        Json out{{"client_id", id},
                 {"client_id_issued_at", now()},
                 {"client_name", jstr(client, "name")},
                 {"redirect_uris", redirects},
                 {"grant_types", Json::array({"authorization_code", "refresh_token"})},
                 {"response_types", Json::array({"code"})},
                 {"token_endpoint_auth_method", method}};
        if (method != "none") {
            const auto secret = "ocs_" + randomToken(32);
            client["secret"] = nameOf(secret);
            out["client_secret"] = secret;
            out["client_secret_expires_at"] = 0;
        }
        {
            std::lock_guard lock(mutex);
            kept["clients"][id] = client;
            save();
        }
        sendJson(res, 201, out);
    }

    // The client that asks for a token, by what it says of itself; empty, and answered: a wrong one
    std::string clientAsking(const Request& req, Response& res)
    {
        std::string id = param(req, "client_id"), secret = param(req, "client_secret");
        if (auto said = req.get_header_value("Authorization"); startsWith(toLower(said.substr(0, 6)), "basic ")) {
            auto both = fromBase64(trim(said.substr(6)));
            auto colon = both.find(':');
            if (colon != std::string::npos) {
                id = urlDecode(both.substr(0, colon));
                secret = urlDecode(both.substr(colon + 1));
            }
        }
        auto client = id.empty() ? Json() : clientOf(id);
        if (client.is_null() || (client.contains("secret") && !constantTimeEquals(jstr(client, "secret"), nameOf(secret)))) {
            res.set_header("WWW-Authenticate", "Basic realm=\"ournotes\"");
            sendError(res, 401, "invalid_client", "this client is not known here: register again");
            return {};
        }
        return id;
    }

    // --- the page ----------------------------------------------------------------------------------

    std::string backTo(const std::string& redirect, std::vector<std::pair<std::string, std::string>> params, const std::string& state) const
    {
        if (!state.empty())
            params.push_back({"state", state});
        params.push_back({"iss", options.issuer});
        return withParams(redirect, params);
    }

    static void sendTo(Response& res, const std::string& url)
    {
        noStore(res);
        res.set_header("Referrer-Policy", "no-referrer");
        res.set_redirect(url, 303);
    }

    void authorize(const Request& req, Response& res)
    {
        auto wrong = [&](const std::string& what) {
            sendPage(res, 400, "OurNotes", "<h1>This does not work</h1>\n<p>" + htmlEscape(what) + "</p>\n<p class=\"small\">Take OurNotes out of the chat's connectors and add it again.</p>");
        };
        const auto id = param(req, "client_id"), redirect = param(req, "redirect_uri");
        auto client = id.empty() ? Json() : clientOf(id);
        if (client.is_null())
            return wrong("The program that sent you here is not known to this server.");
        const bool fits = std::any_of(client["redirects"].begin(), client["redirects"].end(), [&](const Json& r) { return sameRedirect(redirect, r.get<std::string>()); });
        if (!fits || !allowedRedirect(redirect))
            return wrong("The address that you would be sent back to is not the one that was registered.");
        const auto state = param(req, "state");
        auto refuse = [&](const char* error, const std::string& about) { sendTo(res, backTo(redirect, {{"error", error}, {"error_description", about}}, state)); };
        if (param(req, "response_type") != "code")
            return refuse("unsupported_response_type", "response_type is code");
        const auto challenge = param(req, "code_challenge");
        if (param(req, "code_challenge_method") != "S256" || challenge.size() != 43)
            return refuse("invalid_request", "PKCE with S256 is wanted");
        if (!isResource(param(req, "resource")))
            return refuse("invalid_target", "this server is " + options.resource);
        Asked a;
        a.client = id;
        a.redirect = redirect;
        a.state = state;
        a.challenge = challenge;
        auto address = *parseAddress(redirect);
        a.host = address.host;
        a.loopback = isLoopback(address);
        auto known = knownHosts().find(a.host);
        a.chat = known != knownHosts().end() ? known->second : jstr(client, "name").empty() ? a.host : jstr(client, "name");
        if (auto scope = param(req, "scope"); !scope.empty()) {
            auto scopes = split(scope, ' ');
            a.mayWrite = std::find(scopes.begin(), scopes.end(), "library.write") != scopes.end() || std::find(scopes.begin(), scopes.end(), "library.read") == scopes.end();
        }
        a.until = Clock::now() + kToDecide;
        const auto ticket = randomToken(24);
        {
            std::lock_guard lock(mutex);
            for (auto it = asked.begin(); it != asked.end();)
                it = it->second.until < Clock::now() ? asked.erase(it) : std::next(it);
            if (asked.size() >= kMostAsked)
                return wrong("Too many are signing in just now: try again in a quarter of an hour.");
            asked[ticket] = a;
        }
        show(res, 200, ticket, a, {}, {}, a.mayWrite);
    }

    void show(Response& res, int status, const std::string& ticket, const Asked& a, const std::string& problem, const std::string& user, bool write)
    {
        const auto chat = htmlEscape(a.chat);
        // (a program on this computer calls itself what it likes)
        std::string body = "<h1>Let " + (a.loopback ? "a program on this computer that calls itself \u201c" + chat + "\u201d" : chat) + " use your OurNotes library?</h1>\n";
        if (!problem.empty())
            body += "<p class=\"wrong\" role=\"alert\">" + htmlEscape(problem) + "</p>\n";
        body += "<p>It can then search and read your papers, notes and highlights. What it reads goes to " + chat + ".</p>\n"
                "<p class=\"small\">Go on only if you have just added OurNotes to " + chat + " yourself. " +
                (a.loopback ? "The answer goes to a program on this computer."
                            : "The answer goes to <b>" + htmlEscape(a.host) + "</b>.") +
                "</p>\n<form method=\"post\" action=\"/oauth/authorize\">\n<input type=\"hidden\" name=\"ticket\" value=\"" + ticket + "\">\n"
                "<label>User name on your OurNotes server<input type=\"text\" name=\"username\" value=\"" + htmlEscape(user) +
                "\" autocomplete=\"username\" autocapitalize=\"none\" autocorrect=\"off\" spellcheck=\"false\"></label>\n"
                "<label>Password<input type=\"password\" name=\"password\" autocomplete=\"current-password\"></label>\n"
                "<details><summary>Or with a sign-in link, without the password</summary>\n"
                "<label>In OurNotes on a device that is signed in: Settings, the server, Sign In Another Device. Copy the link<input type=\"text\" name=\"link\" autocomplete=\"off\" "
                "autocapitalize=\"none\" spellcheck=\"false\" placeholder=\"ournotes://login?…\"></label></details>\n";
        if (a.mayWrite)
            body += std::string("<label class=\"check\"><input type=\"checkbox\" name=\"write\" value=\"1\"") + (write ? " checked" : "") +
                    "><span>It may also add papers, notes and highlights, and change them. What was there before is kept, and can be put back. It cannot delete papers, notes or PDFs.</span></label>\n";
        body += "<div class=\"buttons\"><button name=\"answer\" value=\"no\" formnovalidate>Cancel</button><button class=\"yes\" name=\"answer\" value=\"yes\">Allow</button></div>\n</form>";
        sendPage(res, status, "OurNotes: " + a.chat, body);
    }

    void decide(const Request& req, Response& res)
    {
        // (from this page alone: another site's form says where it comes from)
        if (auto origin = req.get_header_value("Origin"); !origin.empty() && origin != "null" && origin != options.issuer)
            return sendPage(res, 403, "OurNotes", "<h1>Not from there</h1>");
        const auto ticket = param(req, "ticket");
        Asked a;
        {
            std::lock_guard lock(mutex);
            auto it = asked.find(ticket);
            if (it == asked.end() || it->second.until < Clock::now())
                return sendPage(res, 400, "OurNotes", "<h1>This page is too old</h1>\n<p>It is good for a quarter of an hour, or the server was started again meanwhile. Start again from the chat.</p>");
            a = it->second;
        }
        if (!a.answer.empty())
            return sendTo(res, a.answer);
        // The first answer counts, and goes out again when it is given twice
        auto answered = [&](const std::string& url) {
            std::lock_guard lock(mutex);
            auto& there = asked[ticket];
            if (there.answer.empty()) {
                there = a;
                there.answer = url;
            }
            return there.answer;
        };
        if (param(req, "answer") != "yes")
            return sendTo(res, answered(backTo(a.redirect, {{"error", "access_denied"}, {"error_description", "the user said no"}}, a.state)));
        const auto user = trim(param(req, "username")), password = param(req, "password"), link = trim(param(req, "link"));
        const bool write = a.mayWrite && param(req, "write") == "1";
        std::string token, problem, who = user;
        int status = 200;
        try {
            if (!link.empty()) {
                auto parsed = parseLoginLink(link);
                auto in = sync::HttpTransport::loginWithCode(options.server, parsed ? parsed->code : link, a.chat, options.verifyTls);
                token = in.token;
                who = in.username;
            } else if (user.empty() || password.empty()) {
                problem = "The user name and the password are wanted, or a sign-in link.";
            } else {
                token = sync::HttpTransport::login(options.server, user, password, a.chat, options.verifyTls);
            }
        } catch (const sync::SyncError& e) {
            status = e.status == 401 || e.status == 429 ? 200 : 502;
            problem = e.status == 429   ? "Too many wrong attempts: try again in ten minutes."
                      : e.status == 401 ? (link.empty() ? "The user name or the password is wrong." : "This link has been used, or is too old: make another one.")
                                        : "The OurNotes server does not answer just now.";
        } catch (const std::exception&) {
            status = 502;
            problem = "The OurNotes server does not answer just now.";
        }
        if (token.empty())
            return show(res, status, ticket, a, problem, user, write);
        const auto code = "oac_" + randomToken(32), mine = backTo(a.redirect, {{"code", code}}, a.state);
        const auto url = answered(mine);
        std::vector<std::string> unused;  // tokens that no chat came for
        if (url != mine) {
            unused.push_back(token);
        } else {
            std::lock_guard lock(mutex);
            for (auto it = codes.begin(); it != codes.end();) {
                const bool old = it->second.until < Clock::now();
                if (old)
                    unused.push_back(it->second.token);
                it = old ? codes.erase(it) : std::next(it);
            }
            codes[nameOf(code)] = {a.client, a.redirect, a.challenge, token, a.chat, who, write, Clock::now() + kCode};
        }
        for (auto& t : unused)
            signOut(t);
        sendTo(res, url);
    }

    // --- tokens ------------------------------------------------------------------------------------

    bool isResource(std::string given) const
    {
        while (!given.empty() && given.back() == '/')
            given.pop_back();
        return given.empty() || given == options.resource || given == options.issuer;
    }

    static std::string scopeOf(bool write) { return write ? "library.read library.write offline_access" : "library.read offline_access"; }

    // A pair of new ones for a grant; what was the refresh token is good for a moment longer. `same`: the
    // refresh token that was shown stays, as Google wants it
    Json give(Json& grant, const std::string& token, const std::string& same = {})  // (locked)
    {
        const auto access = kAccess + randomToken(32), refresh = same.empty() ? kRefresh + randomToken(32) : same;
        Json list = Json::array();
        for (auto& a : grant.value("access", Json::array()))
            if (jint(a, "until") > now() && list.size() < 8)
                list.push_back(a);
        list.push_back(Json{{"name", nameOf(access)}, {"box", toHex(boxed(access, token))}, {"until", now() + options.accessSeconds}});
        grant["access"] = list;
        if (grant.contains("refresh") && same.empty())
            grant["before"] = Json{{"name", grant["refresh"]["name"]}, {"box", grant["refresh"]["box"]}, {"at", now()}};
        grant["refresh"] = Json{{"name", nameOf(refresh)}, {"box", toHex(boxed(refresh, token))}};
        grant["used"] = now();
        return Json{{"access_token", access}, {"token_type", "Bearer"}, {"expires_in", options.accessSeconds}, {"refresh_token", refresh}, {"scope", scopeOf(jbool(grant, "write"))}};
    }

    void signOut(const std::string& token)
    {
        try {
            sync::HttpTransport(options.server, token, options.verifyTls).logout();
        } catch (const std::exception&) {  // (it is gone, or the server is out of reach: `ournotesd tokens` has it)
        }
    }

    void token(const Request& req, Response& res)
    {
        const auto client = clientAsking(req, res);
        if (client.empty())
            return;
        const auto type = param(req, "grant_type");
        if (!isResource(param(req, "resource")))
            return sendError(res, 400, "invalid_target", "this server is " + options.resource);
        if (type == "authorization_code") {
            const auto name = nameOf(param(req, "code"));
            std::optional<Code> code;
            std::string again;
            {
                std::lock_guard lock(mutex);
                if (auto it = codes.find(name); it != codes.end()) {
                    code = it->second;
                    codes.erase(it);
                } else if (auto s = spent.find(name); s != spent.end()) {
                    again = s->second;
                }
            }
            if (!again.empty())  // used twice: somebody else has it too
                revokeGrant(again, {});
            const auto verifier = param(req, "code_verifier");
            const bool good = code && Clock::now() < code->until && code->client == client && code->redirect == param(req, "redirect_uri") && verifier.size() >= 43 &&
                              verifier.size() <= 128 && constantTimeEquals(base64Url(sha256(verifier)), code->challenge);
            if (!good) {
                if (code)
                    signOut(code->token);
                return sendError(res, 400, "invalid_grant", "the code is wrong, used or too old");
            }
            std::lock_guard lock(mutex);
            const auto id = randomToken(8);
            Json grant{{"id", id}, {"client", client}, {"chat", code->chat}, {"user", code->user}, {"write", code->write}, {"since", now()}};
            auto out = give(grant, code->token);
            kept["grants"].push_back(grant);
            save();
            if (spent.size() > 1000)
                spent.clear();
            spent[name] = id;
            return sendJson(res, 200, out);
        }
        if (type == "refresh_token") {
            const auto given = param(req, "refresh_token"), name = nameOf(given);
            const bool secret = clientOf(client).contains("secret");
            std::string id, token;
            bool stolen = false;
            {
                std::lock_guard lock(mutex);
                for (auto& g : kept["grants"]) {
                    if (jstr(g, "client") != client)
                        continue;
                    if (constantTimeEquals(jstr(g["refresh"], "name"), name)) {
                        id = jstr(g, "id");
                        token = boxed(given, fromHex(jstr(g["refresh"], "box")));
                    } else if (g.contains("before") && constantTimeEquals(jstr(g["before"], "name"), name)) {
                        id = jstr(g, "id");
                        token = boxed(given, fromHex(jstr(g["before"], "box")));
                        stolen = now() - jint(g["before"], "at") > kGrace;
                    }
                }
            }
            if (id.empty())
                return sendError(res, 400, "invalid_grant", "sign in again");
            if (stolen) {
                revokeGrant(id, token);
                return sendError(res, 400, "invalid_grant", "sign in again");
            }
            // (taken back at the ournotesd: no more here either)
            try {
                sync::HttpTransport(options.server, token, options.verifyTls).me();
            } catch (const sync::SyncError& e) {
                if (e.status == 401 || e.status == 403) {
                    revokeGrant(id, {});
                    return sendError(res, 400, "invalid_grant", "sign in again");
                }
                return sendError(res, 503, "temporarily_unavailable", "the ournotesd server does not answer");
            }
            std::lock_guard lock(mutex);
            for (auto& g : kept["grants"])
                if (jstr(g, "id") == id) {
                    // (one that has no secret gets another each time, as OAuth 2.1 has it)
                    const bool stays = secret || jstr(g, "chat") == "Gemini";
                    auto out = give(g, token, stays ? given : std::string());
                    save();
                    return sendJson(res, 200, out);
                }
            return sendError(res, 400, "invalid_grant", "sign in again");
        }
        sendError(res, 400, "unsupported_grant_type", "authorization_code or refresh_token");
    }

    void revokeGrant(const std::string& id, const std::string& token)
    {
        {
            std::lock_guard lock(mutex);
            auto& grants = kept["grants"];
            for (size_t i = 0; i < grants.size(); ++i)
                if (jstr(grants[i], "id") == id) {
                    grants.erase(i);
                    save();
                    break;
                }
        }
        if (!token.empty())
            signOut(token);
    }

    // Which grant a token is of: its ID and the ournotesd's token
    std::optional<std::pair<Json, std::string>> find(const std::string& given, bool refreshToo)  // (locked)
    {
        const auto name = nameOf(given);
        for (auto& g : kept["grants"]) {
            for (auto& a : g["access"])
                if (constantTimeEquals(jstr(a, "name"), name))
                    return jint(a, "until") > now() || refreshToo ? std::make_optional(std::make_pair(g, boxed(given, fromHex(jstr(a, "box"))))) : std::nullopt;
            if (refreshToo && constantTimeEquals(jstr(g["refresh"], "name"), name))
                return std::make_pair(g, boxed(given, fromHex(jstr(g["refresh"], "box"))));
        }
        return std::nullopt;
    }

    void revoke(const Request& req, Response& res)
    {
        if (clientAsking(req, res).empty())
            return;
        std::optional<std::pair<Json, std::string>> found;
        {
            std::lock_guard lock(mutex);
            found = find(param(req, "token"), true);
        }
        if (found)
            revokeGrant(jstr(found->first, "id"), found->second);
        sendJson(res, 200, Json::object());
    }
};

McpOAuth::McpOAuth(Options options) : state_(std::make_shared<State>(std::move(options))) {}
McpOAuth::~McpOAuth() = default;

bool McpOAuth::isOurs(const std::string& token) { return startsWith(token, kAccess); }

std::optional<McpOAuth::Grant> McpOAuth::grantOf(const std::string& token)
{
    std::lock_guard lock(state_->mutex);
    auto found = state_->find(token, false);
    if (!found)
        return std::nullopt;
    return Grant{found->second, jstr(found->first, "chat"), jbool(found->first, "write")};
}

void McpOAuth::forget(const std::string& token)
{
    std::string id;
    {
        std::lock_guard lock(state_->mutex);
        if (auto found = state_->find(token, true))
            id = jstr(found->first, "id");
    }
    if (!id.empty())
        state_->revokeGrant(id, {});
}

std::string McpOAuth::challenge(bool wrong) const
{
    return std::string("Bearer ") + (wrong ? "error=\"invalid_token\", error_description=\"The token is too old or was taken back\", " : "") + "resource_metadata=\"" +
           state_->options.issuer + "/.well-known/oauth-protected-resource/mcp\", scope=\"library.read library.write\"";
}

void McpOAuth::mount(httplib::Server& server)
{
    auto s = state_;
    auto safely = [](auto fn) {
        return [fn](const Request& req, Response& res) {
            try {
                fn(req, res);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "%s oauth: %s\n", nowIso().c_str(), e.what());
                sendError(res, 500, "server_error", "failed");
            }
        };
    };
    auto resource = [s](const Request&, Response& res) {
        res.set_header("Cache-Control", "public, max-age=300");
        res.set_header("Access-Control-Allow-Origin", "*");
        res.set_content(Json{{"resource", s->options.resource},
                             {"authorization_servers", Json::array({s->options.issuer})},
                             {"scopes_supported", Json::array({"library.read", "library.write"})},
                             {"bearer_methods_supported", Json::array({"header"})},
                             {"resource_name", "OurNotes"}}
                            .dump(),
                        "application/json");
    };
    server.Get("/\\.well-known/oauth-protected-resource", resource);
    server.Get("/\\.well-known/oauth-protected-resource/mcp", resource);
    server.Get("/\\.well-known/oauth-authorization-server", [s](const Request&, Response& res) {
        const auto& at = s->options.issuer;
        res.set_header("Cache-Control", "public, max-age=300");
        res.set_header("Access-Control-Allow-Origin", "*");
        res.set_content(Json{{"issuer", at},
                             {"authorization_endpoint", at + "/oauth/authorize"},
                             {"token_endpoint", at + "/oauth/token"},
                             {"registration_endpoint", at + "/oauth/register"},
                             {"revocation_endpoint", at + "/oauth/revoke"},
                             {"response_types_supported", Json::array({"code"})},
                             {"response_modes_supported", Json::array({"query"})},
                             {"grant_types_supported", Json::array({"authorization_code", "refresh_token"})},
                             {"code_challenge_methods_supported", Json::array({"S256"})},
                             {"token_endpoint_auth_methods_supported", Json::array({"none", "client_secret_basic", "client_secret_post"})},
                             // (offline_access: ChatGPT and Claude ask for it, and stay signed in then)
                             {"scopes_supported", Json::array({"library.read", "library.write", "offline_access"})},
                             {"authorization_response_iss_parameter_supported", true},
                             {"client_id_metadata_document_supported", true}}
                            .dump(),
                        "application/json");
    });
    server.Get("/oauth/authorize", safely([s](const Request& q, Response& r) { s->authorize(q, r); }));
    server.Post("/oauth/authorize", safely([s](const Request& q, Response& r) { s->decide(q, r); }));
    server.Post("/oauth/token", safely([s](const Request& q, Response& r) { s->token(q, r); }));
    server.Post("/oauth/register", safely([s](const Request& q, Response& r) {
        if (q.body.size() > 32768)
            return sendError(r, 413, "invalid_client_metadata", "too long");
        s->registerClient(q, r);
    }));
    server.Post("/oauth/revoke", safely([s](const Request& q, Response& r) { s->revoke(q, r); }));
}
