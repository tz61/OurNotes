// ournotesd: the OurNotes sync server and its administration commands.

#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <thread>

#include <httplib.h>  // before anything that may include <windows.h>

#ifdef _WIN32
#include <io.h>
#include <shellapi.h>
#else
#include <grp.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>
#endif

#include "core/config.h"
#include "core/login_link.h"
#include "core/qr_code.h"
#include "ournotes/version.h"
#include "sync/google_service.h"
#include "sync/server_api.h"
#include "sync/store.h"

using namespace on;
using namespace on::sync;

namespace {

class UsageError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// --- argument parsing ----------------------------------------------------------------

struct Args {
    std::vector<std::string> positional;
    std::map<std::string, std::vector<std::string>> options;

    bool has(const std::string& name) const { return options.count(name) > 0; }
    std::string get(const std::string& name, const std::string& def = {}) const
    {
        auto it = options.find(name);
        return it == options.end() ? def : it->second.back();
    }
    std::vector<std::string> all(const std::string& name) const
    {
        auto it = options.find(name);
        return it == options.end() ? std::vector<std::string>() : it->second;
    }
};

struct Command {
    const char* name;
    const char* usage;
    const char* help;
    std::set<std::string> valued;  // options taking a value
    std::set<std::string> flags;   // options without a value
    size_t minArgs;
    size_t maxArgs;
    int (*run)(const Args&);
};

Args parseArgs(const std::vector<std::string>& argv, const Command& cmd)
{
    Args a;
    for (size_t i = 0; i < argv.size(); ++i) {
        const auto& arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            a.options["help"].push_back("");
        } else if (arg == "--") {
            a.positional.insert(a.positional.end(), argv.begin() + (long)i + 1, argv.end());
            break;
        } else if (startsWith(arg, "--")) {
            auto name = arg.substr(2);
            std::optional<std::string> value;
            if (auto eq = name.find('='); eq != std::string::npos) {
                value = name.substr(eq + 1);
                name.resize(eq);
            }
            if (cmd.valued.count(name) || name == "data") {
                if (!value) {
                    if (i + 1 >= argv.size())
                        throw UsageError("option --" + name + " needs a value");
                    value = argv[++i];
                }
                a.options[name].push_back(*value);
            } else if (cmd.flags.count(name) && !value) {
                a.options[name].push_back("");
            } else {
                throw UsageError("unknown option " + arg);
            }
        } else if (arg.size() > 1 && arg[0] == '-') {
            throw UsageError("unknown option " + arg);
        } else {
            a.positional.push_back(arg);
        }
    }
    if (!a.has("help") && (a.positional.size() < cmd.minArgs || a.positional.size() > cmd.maxArgs))
        throw UsageError(a.positional.size() < cmd.minArgs ? "missing argument" : "too many arguments");
    return a;
}

int64_t parseInt(const std::string& s, const char* what, int64_t min, int64_t max)
{
    try {
        size_t used = 0;
        auto v = std::stoll(s, &used);
        if (used == s.size() && v >= min && v <= max)
            return v;
    } catch (const std::exception&) {
    }
    throw UsageError(std::string("invalid ") + what + " '" + s + "'");
}

// --- environment ------------------------------------------------------------------------

static fs::path serverDataDir(const char* name, const char* envName, const wchar_t* wideEnvName)
{
#ifdef _WIN32
    (void)envName;
    if (const wchar_t* v = _wgetenv(wideEnvName); v && *v)
        return fs::path(v);
    if (const wchar_t* v = _wgetenv(L"LOCALAPPDATA"); v && *v)
        return fs::path(v) / name;
    return homeDir() / "AppData" / "Local" / name;
#else
    (void)wideEnvName;
    if (const char* v = std::getenv(envName); v && *v)
        return u8path(v);
    if (geteuid() == 0)
        return fs::path("/var/lib") / name;
#ifdef __APPLE__
    return homeDir() / "Library" / "Application Support" / name;
#else
    if (const char* v = std::getenv("XDG_DATA_HOME"); v && *v)
        return u8path(v) / name;
    return homeDir() / ".local" / "share" / name;
#endif
#endif
}

fs::path defaultServerDataDir()
{
    auto dir = serverDataDir("ournotesd", "OURNOTESD_DATA", L"OURNOTESD_DATA");
    // a server set up before the rename to OurNotes (freepend) keeps its data
    std::error_code ec;
    if (!fs::exists(dir, ec)) {
        auto legacy = serverDataDir("freepend", "FREEPEND_DATA", L"FREEPEND_DATA");
        if (fs::exists(legacy, ec))
            return legacy;
    }
    return dir;
}

// The data directory. Run as root on a directory owned by a service account
// (/var/lib/ournotesd owned by "ournotesd"), ournotesd first switches to that
// account, so files it creates stay accessible to the daemon.
fs::path dataDir(const Args& a)
{
    auto dir = a.has("data") ? u8path(a.get("data")) : defaultServerDataDir();
#ifndef _WIN32
    struct stat st {};
    if (geteuid() == 0 && ::stat(pathString(dir).c_str(), &st) == 0 && st.st_uid != 0) {
        if (setgroups(0, nullptr) != 0 || setgid(st.st_gid) != 0 || setuid(st.st_uid) != 0)
            throw std::runtime_error("cannot switch to the owner of " + pathString(dir));
    }
#endif
    return dir;
}

bool stdinIsTerminal()
{
#ifdef _WIN32
    return _isatty(_fileno(stdin)) != 0;
#else
    return isatty(STDIN_FILENO) != 0;
#endif
}

// Reads one line from stdin without echoing it when stdin is a terminal.
std::string readSecretLine()
{
    std::string line;
    bool ok = false;
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (GetConsoleMode(h, &mode)) {
        SetConsoleMode(h, mode & ~(DWORD)ENABLE_ECHO_INPUT);
        std::wstring wline;
        wchar_t buf[256];
        DWORD n = 0;
        while (ReadConsoleW(h, buf, 256, &n, nullptr) && n > 0) {
            wline.append(buf, n);
            if (wline.back() == L'\n')
                break;
        }
        SetConsoleMode(h, mode);
        while (!wline.empty() && (wline.back() == L'\n' || wline.back() == L'\r'))
            wline.pop_back();
        ok = true;
        int len = WideCharToMultiByte(CP_UTF8, 0, wline.data(), (int)wline.size(), nullptr, 0, nullptr, nullptr);
        line.resize((size_t)len);
        WideCharToMultiByte(CP_UTF8, 0, wline.data(), (int)wline.size(), line.data(), len, nullptr, nullptr);
        std::cerr << "\n";
    } else {
        ok = (bool)std::getline(std::cin, line);
    }
#else
    termios old{};
    bool tty = isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &old) == 0;
    if (tty) {
        termios quiet = old;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &quiet);
    }
    ok = (bool)std::getline(std::cin, line);
    if (tty) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &old);
        std::cerr << "\n";
    }
#endif
    if (!ok)
        throw UsageError("nothing given");
    if (!line.empty() && line.back() == '\r')
        line.pop_back();
    return line;
}

std::string passwordFrom(const Args& a)
{
    if (a.has("password"))
        return a.get("password");
    if (!stdinIsTerminal())
        return readSecretLine();  // piped in: a single line
    std::cerr << "Password: " << std::flush;
    auto pw = readSecretLine();
    std::cerr << "Repeat password: " << std::flush;
    if (readSecretLine() != pw)
        throw UsageError("passwords do not match");
    return pw;
}

// --- serve ----------------------------------------------------------------------------------

std::atomic<bool> g_stop{false};
static_assert(std::atomic<bool>::is_always_lock_free, "needed in signal handlers");

extern "C" void onSignal(int) { g_stop = true; }

#ifdef _WIN32
BOOL WINAPI onConsoleEvent(DWORD)
{
    g_stop = true;
    return TRUE;
}
#endif

void installSignalHandlers()
{
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
#ifdef _WIN32
    SetConsoleCtrlHandler(onConsoleEvent, TRUE);
#else
    std::signal(SIGPIPE, SIG_IGN);
#endif
}

std::string printable(std::string s)
{
    for (auto& c : s)
        if ((unsigned char)c < 0x20 || c == 0x7f)
            c = '?';
    return s;
}

void logRequest(const httplib::Request& req, const httplib::Response& res)
{
    static std::mutex mutex;
    // start_time_ is set by httplib when it starts reading the request.
    auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - req.start_time_).count();
    auto user = ApiServer::requestUser(res);
    std::lock_guard lock(mutex);
    std::printf("%s %s %s %s %d %s %.1fms\n", nowIso().c_str(), req.remote_addr.c_str(), req.method.c_str(),
                printable(req.path).c_str(), res.status, user.empty() ? "-" : user.c_str(), ms);
    std::fflush(stdout);
}

int cmdServe(const Args& a)
{
    auto dir = dataDir(a);
    auto host = a.get("host", "0.0.0.0");
    int port = (int)parseInt(a.get("port", "8642"), "port", 1, 65535);
    auto cert = a.get("cert");
    auto key = a.get("key");
    if (cert.empty() != key.empty())
        throw UsageError("--cert and --key must be given together");
    ServerOptions opts;
    if (a.has("max-upload-mb"))
        opts.maxUploadBytes = parseInt(a.get("max-upload-mb"), "upload limit", 1, 1 << 24) << 20;

    Store store(dir);
    opts.google = std::make_shared<GoogleService>(dir);
    std::unique_ptr<httplib::Server> svr;
    if (!cert.empty()) {
#ifdef CPPHTTPLIB_SSL_ENABLED
        svr = std::make_unique<httplib::SSLServer>(cert.c_str(), key.c_str());
        if (!svr->is_valid()) {
            std::cerr << "ournotesd: cannot load TLS certificate " << cert << " / key " << key << "\n";
            return 1;
        }
#else
        std::cerr << "ournotesd: built without TLS support; run it behind a TLS reverse proxy instead\n";
        return 1;
#endif
    } else {
        svr = std::make_unique<httplib::Server>();
    }

    ApiServer api(store, opts);
    api.mount(*svr);
    // a thread for each client waiting to hear of changes, and as many for the rest
    svr->new_task_queue = [] { return new httplib::ThreadPool(8, 8 + 2 * ApiServer::kMaxWaiting); };
    svr->set_read_timeout(60);
    svr->set_write_timeout(60);
    if (a.has("trusted-proxy"))
        svr->set_trusted_proxies(a.all("trusted-proxy"));
    svr->set_logger(logRequest);

    if (!svr->bind_to_port(host, port)) {
        std::cerr << "ournotesd: cannot listen on " << host << ":" << port << "\n";
        return 1;
    }
    installSignalHandlers();
    std::atomic<bool> finished{false};
    std::thread watcher([&] {
        while (!g_stop)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        api.stop();
        while (!finished) {  // stop() is a no-op until listen_after_bind() is running
            svr->stop();
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });

    std::printf("ournotesd %s listening on %s://%s:%d (data: %s)\n", OURNOTES_VERSION, cert.empty() ? "http" : "https",
                host.c_str(), port, pathString(dir).c_str());
    if (store.users().empty())
        std::printf("no users yet: create one with 'ournotesd useradd NAME --data %s'\n", pathString(dir).c_str());
    std::fflush(stdout);

    bool ok = svr->listen_after_bind();
    finished = true;
    g_stop = true;
    watcher.join();
    std::printf("ournotesd stopped\n");
    return ok ? 0 : 1;
}

// --- administration -------------------------------------------------------------------------

int cmdUseradd(const Args& a)
{
    Store store(dataDir(a));
    auto& name = a.positional[0];
    if (!isValidUsername(name))
        throw UsageError("invalid user name '" + name + "' (use 1-64 of A-Z a-z 0-9 _ . -)");
    if (store.userExists(name))
        throw SyncError("user '" + name + "' already exists", 409);
    store.createUser(name, passwordFrom(a), a.has("admin"));
    std::printf("created user %s%s\n", name.c_str(), a.has("admin") ? " (admin)" : "");
    return 0;
}

int cmdPasswd(const Args& a)
{
    Store store(dataDir(a));
    auto& name = a.positional[0];
    if (!store.userExists(name))
        throw SyncError("no such user '" + name + "'", 404);
    store.setPassword(name, passwordFrom(a));
    std::printf("password changed for %s; existing tokens were revoked\n", name.c_str());
    return 0;
}

int cmdUserdel(const Args& a)
{
    Store store(dataDir(a));
    store.deleteUser(a.positional[0], a.has("delete-libraries"));
    std::printf("deleted user %s\n", a.positional[0].c_str());
    return 0;
}

int cmdUsers(const Args& a)
{
    Store store(dataDir(a));
    auto users = store.users();
    if (users.empty()) {
        std::printf("no users\n");
        return 0;
    }
    std::printf("%-24s %-6s %-7s %s\n", "USER", "ADMIN", "TOKENS", "CREATED");
    for (auto& u : users)
        std::printf("%-24s %-6s %-7lld %s\n", jstr(u, "username").c_str(), jbool(u, "admin") ? "yes" : "no",
                    jint(u, "tokens"), jstr(u, "created").c_str());
    return 0;
}

int cmdToken(const Args& a)
{
    Store store(dataDir(a));
    std::printf("%s\n", store.createToken(a.positional[0], a.get("device", "ournotesd token")).c_str());
    return 0;
}

int cmdTokens(const Args& a)
{
    Store store(dataDir(a));
    auto& name = a.positional[0];
    if (!store.userExists(name))
        throw SyncError("no such user '" + name + "'", 404);
    auto tokens = store.tokens(name);
    if (tokens.empty()) {
        std::printf("no tokens\n");
        return 0;
    }
    std::printf("%-14s %-21s %-21s %s\n", "ID", "LAST USED", "CREATED", "DEVICE");
    for (auto& t : tokens)
        std::printf("%-14s %-21s %-21s %s\n", jstr(t, "id").c_str(), jstr(t, "lastUsed").c_str(), jstr(t, "created").c_str(),
                    jstr(t, "device").c_str());
    return 0;
}

int cmdRevokeToken(const Args& a)
{
    Store store(dataDir(a));
    if (!store.revokeTokenById(a.positional[0], a.positional[1]))
        throw SyncError("user '" + a.positional[0] + "' has no token " + a.positional[1] + " (see: ournotesd tokens " +
                            a.positional[0] + ")", 404);
    std::printf("revoked %s\n", a.positional[1].c_str());
    return 0;
}

int cmdLibraries(const Args& a)
{
    Store store(dataDir(a));
    bool perUser = a.has("user");
    auto libs = perUser ? store.libraries(a.get("user")) : store.allLibraries();
    if (libs.empty()) {
        std::printf("no libraries\n");
        return 0;
    }
    std::printf("%-20s %-24s %-6s %-16s %-8s %s\n", "UID", "NAME", "TYPE", "OWNER", "VERSION",
                perUser ? "ROLE" : "MEMBERS");
    for (auto& l : libs) {
        std::string extra = l.role;
        if (!perUser) {
            std::vector<std::string> members;
            for (auto& m : store.members(l.uid))
                members.push_back(jstr(m, "username") + ":" + jstr(m, "role"));
            extra = members.empty() ? "-" : join(members, ", ");
        }
        std::printf("%-20s %-24s %-6s %-16s %-8lld %s\n", l.uid.c_str(), l.name.c_str(), l.type.c_str(),
                    l.owner.c_str(), (long long)l.version, extra.c_str());
    }
    return 0;
}

int cmdShare(const Args& a)
{
    Store store(dataDir(a));
    auto role = a.get("role", "write");
    store.share(a.positional[0], a.positional[1], role);
    std::printf("shared %s with %s (%s)\n", a.positional[0].c_str(), a.positional[1].c_str(), role.c_str());
    return 0;
}

int cmdUnshare(const Args& a)
{
    Store store(dataDir(a));
    bool removed = store.unshare(a.positional[0], a.positional[1]);
    std::printf(removed ? "%s is no longer shared with %s\n" : "%s was not shared with %s\n", a.positional[0].c_str(),
                a.positional[1].c_str());
    return 0;
}

int cmdGoogleKey(const Args& a)
{
    GoogleService service(dataDir(a));
    auto state = [&] {
        for (auto use : {GoogleUse::Translate, GoogleUse::Speech})
            std::printf("%-15s %lld of %lld characters used this month\n", use == GoogleUse::Speech ? "reading aloud:" : "translations:",
                        (long long)service.used(use), (long long)service.limit(use));
    };
    if (a.has("remove")) {
        service.setKey({});
        std::printf("the key is removed; nobody signed in here can use Google with it any more\n");
        return 0;
    }
    if (a.has("status")) {
        const auto since = service.since();
        std::printf("%s\n", !service.configured() ? "there is no key" : since.empty() ? "there is a key" : ("there is a key, since " + since).c_str());
        state();
        return 0;
    }
    bool limits = false;
    for (auto [option, use] : {std::pair{"limit", GoogleUse::Translate}, {"speech-limit", GoogleUse::Speech}})
        if (a.has(option)) {
            service.setLimit(use, parseInt(a.get(option), "limit", 0, 1000000000));
            limits = true;
        }
    const bool there = limits && service.configured();
    if (stdinIsTerminal())
        std::cerr << "Google Cloud API key (it is not shown" << (there ? "; Enter alone keeps the one there is" : "") << "): " << std::flush;
    std::string key;
    try {
        key = trim(readSecretLine());
    } catch (const UsageError&) {
        if (!there)
            throw;
    }
    if (key.empty() && there) {
        state();
        return 0;
    }
    if (!GoogleService::canBeKey(key))
        throw UsageError("that is not a key");
    auto check = service.check(key);
    if (check.unknownKey()) {
        std::fprintf(stderr, "ournotesd: %s\nNothing was changed.\n", check.translate.why.c_str());
        return 1;
    }
    service.setKey(key);
    std::printf("the key is kept in the data directory; every device signed in to this server uses it\n");
    std::printf("translations:   %s\n", check.translate.works ? "it works" : check.translate.why.c_str());
    std::printf("reading aloud:  %s\n", check.speech.works ? "it works" : check.speech.why.c_str());
    state();
    return check.translate.works || check.speech.works ? 0 : 1;
}

// The address by which devices reach this server, in <data>/address.json once it was told
int cmdLoginCode(const Args& a)
{
    const auto dir = dataDir(a);
    const auto file = dir / "address.json";
    auto& name = a.positional[0];
    LoginLink link;
    std::error_code ec;
    if (a.has("url")) {
        auto address = serverAddress(a.get("url"));
        if (!address)
            throw UsageError("invalid address '" + a.get("url") + "'");
        link.server = *address;
        link.verifyTls = !a.has("insecure");
    } else if (fs::exists(file, ec)) {
        auto j = Json::parse(readFile(file), nullptr, false);
        if (j.is_object())
            if (auto address = serverAddress(jstr(j, "url"))) {
                link.server = *address;
                link.verifyTls = jbool(j, "verifyTls", true) && !a.has("insecure");
            }
    }
    if (link.server.empty())
        throw UsageError("the address by which the devices reach this server is needed once:\n"
                         "  ournotesd login-code " + name + " --url https://example.org:8642\n"
                         "(and --insecure, if its certificate is one of its own making)");
    Store store(dir);
    link.user = name;
    link.code = store.createLoginCode(name);
    if (a.has("url"))
        writeFileAtomic(file, Json{{"url", link.server}, {"verifyTls", link.verifyTls}}.dump(2) + "\n");
    const auto url = loginLinkUrl(link);
    std::printf("%s\n%s\n\nScan it with the phone, or paste the link into OurNotes where one signs in.\n"
                "It signs one device in to %s as %s, within %d minutes. Whoever has it can: do not pass it on.\n",
                qr::terminalText(qr::encode(url), qr::terminalTakesColors()).c_str(), url.c_str(), link.server.c_str(), name.c_str(),
                kLoginCodeSeconds / 60);
    if (isThisComputer(link.server))
        std::printf("Note: no other device reaches %s; give the address they use with --url.\n", link.server.c_str());
    return 0;
}

int cmdVersion(const Args&)
{
#ifdef CPPHTTPLIB_SSL_ENABLED
    const char* tls = "yes";
#else
    const char* tls = "no";
#endif
    std::printf("ournotesd %s (sync API %d, TLS support: %s)\n", OURNOTES_VERSION, kApiVersion, tls);
    return 0;
}

const std::vector<Command>& commands()
{
    static const std::vector<Command> cmds = {
        {"serve",
         "serve [--data DIR] [--host ADDR] [--port N] [--cert FILE --key FILE] [--max-upload-mb N]\n"
         "                [--trusted-proxy ADDR]...",
         "Run the sync server (default 0.0.0.0:8642). --cert/--key enable HTTPS. --trusted-proxy\n"
         "names a reverse proxy whose X-Forwarded-For header is believed (repeatable).",
         {"host", "port", "cert", "key", "max-upload-mb", "trusted-proxy"}, {}, 0, 0, cmdServe},
        {"useradd", "useradd NAME [--admin] [--password PW]",
         "Create a user. Prompts for the password unless --password is given\n"
         "(or reads one line from stdin when it is not a terminal).",
         {"password"}, {"admin"}, 1, 1, cmdUseradd},
        {"passwd", "passwd NAME [--password PW]", "Change a user's password and revoke the user's tokens.",
         {"password"}, {}, 1, 1, cmdPasswd},
        {"userdel", "userdel NAME [--delete-libraries]",
         "Delete a user with their tokens and memberships. Libraries the user owns\n"
         "must be deleted explicitly with --delete-libraries.",
         {}, {"delete-libraries"}, 1, 1, cmdUserdel},
        {"users", "users", "List users.", {}, {}, 0, 0, cmdUsers},
        {"token", "token NAME [--device D]", "Create an access token for a user and print it.", {"device"}, {}, 1, 1,
         cmdToken},
        {"tokens", "tokens NAME", "List a user's access tokens: a device signed in has one each.", {}, {}, 1, 1, cmdTokens},
        {"revoke-token", "revoke-token NAME ID",
         "Take one token back (its ID from `tokens`): that device is signed out, the others stay.", {}, {}, 2, 2, cmdRevokeToken},
        {"libraries", "libraries [--user NAME]", "List all libraries, or those a user can access.", {"user"}, {}, 0, 0,
         cmdLibraries},
        {"share", "share UID USER [--role read|write]", "Give a user access to a library (default role: write).",
         {"role"}, {}, 2, 2, cmdShare},
        {"unshare", "unshare UID USER", "Remove a user's access to a library.", {}, {}, 2, 2, cmdUnshare},
        {"login-code", "login-code NAME [--url URL [--insecure]]",
         "Print a QR code, and the link in it, that signs one more device in as the user, without\n"
         "the password, within 10 minutes. --url: the address by which devices reach this server\n"
         "(remembered); --insecure: its certificate is one of its own making.",
         {"url"}, {"insecure"}, 1, 1, cmdLoginCode},
        {"google-key", "google-key [--limit N] [--speech-limit N] | --status | --remove",
         "Give the server a key of Google Cloud, for its Translation and its Text-to-Speech API:\n"
         "those signed in translate with it and have papers read aloud. One key for both; the one\n"
         "given last is the only one (the apps can give one, too). It is asked for (or one line is\n"
         "read from stdin when it is not a terminal), kept in the data directory and tried once.\n"
         "--limit, --speech-limit: at most N characters a month are translated (default 400000;\n"
         "Google gives 500000 for nothing) and spoken (default 3200000, of 4000000). No restart\n"
         "is needed.",
         {"limit", "speech-limit"}, {"status", "remove"}, 0, 0, cmdGoogleKey},
        {"translate-key", "translate-key ...", "Another name for google-key: what it was called before 0.3.8.",
         {"limit", "speech-limit"}, {"status", "remove"}, 0, 0, cmdGoogleKey},
        {"version", "version", "Print the version.", {}, {}, 0, 0, cmdVersion},
    };
    return cmds;
}

void printUsage(std::FILE* out)
{
    std::fprintf(out, "ournotesd %s - OurNotes sync server\n\nUsage: ournotesd COMMAND [OPTIONS]\n\nCommands:\n",
                 OURNOTES_VERSION);
    for (auto& c : commands())
        std::fprintf(out, "  %s\n", c.usage);
    std::fprintf(out,
                 "\nEvery command accepts --data DIR (default: $OURNOTESD_DATA, /var/lib/ournotesd\n"
                 "as root, else a per-user data directory: %s).\n"
                 "Run 'ournotesd COMMAND --help' for details.\n",
                 pathString(defaultServerDataDir()).c_str());
}

std::vector<std::string> utf8Args(int argc, char** argv)
{
#ifdef _WIN32
    // argv is in the ANSI code page on Windows; rebuild it as UTF-8.
    (void)argv;
    std::vector<std::string> out;
    int n = 0;
    if (wchar_t** w = CommandLineToArgvW(GetCommandLineW(), &n)) {
        for (int i = 0; i < n; ++i)
            out.push_back(pathString(fs::path(w[i])));
        LocalFree(w);
        return out;
    }
#endif
    return std::vector<std::string>(argv, argv + argc);
}

} // namespace

int main(int argc, char** argv)
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
#else
    umask(077);  // the data directory holds password and token hashes
#endif
    auto args = utf8Args(argc, argv);
    if (args.size() < 2 || args[1] == "help" || args[1] == "--help" || args[1] == "-h") {
        printUsage(stdout);
        return args.size() < 2 ? 2 : 0;
    }
    if (args[1] == "--version")
        return cmdVersion({});

    const Command* cmd = nullptr;
    for (auto& c : commands())
        if (args[1] == c.name)
            cmd = &c;
    if (!cmd) {
        std::fprintf(stderr, "ournotesd: unknown command '%s'\n\n", args[1].c_str());
        printUsage(stderr);
        return 2;
    }

    try {
        auto parsed = parseArgs(std::vector<std::string>(args.begin() + 2, args.end()), *cmd);
        if (parsed.has("help")) {
            std::printf("Usage: ournotesd %s\n\n%s\n", cmd->usage, cmd->help);
            if (std::string(cmd->name) != "version")
                std::printf("\n--data DIR   data directory (default: %s)\n",
                            pathString(defaultServerDataDir()).c_str());
            return 0;
        }
        return cmd->run(parsed);
    } catch (const UsageError& e) {
        std::fprintf(stderr, "ournotesd %s: %s\nUsage: ournotesd %s\n", cmd->name, e.what(), cmd->usage);
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "ournotesd: %s\n", e.what());
        return 1;
    }
}
