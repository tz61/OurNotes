#include "cli/mcp_http.h"

#include "cli/kept_changes.h"
#include "cli/mcp_oauth.h"
#include "cli/paper.h"

#include <httplib.h>

#include <atomic>
#include <condition_variable>
#include <csignal>
#include <cstdio>
#include <deque>
#include <iostream>
#include <map>
#include <mutex>
#include <set>
#include <thread>

#ifndef _WIN32
#include <sys/stat.h>
#endif
#ifdef __GLIBC__
#include <malloc.h>
#endif

#include "core/hash.h"
#include "core/fulltext.h"
#include "core/schema.h"
#include "core/sync/engine.h"
#include "formats/latex_source.h"
#include "ournotes/version.h"
#include "sync/change_watcher.h"
#include "sync/http_transport.h"

using namespace on;
using Clock = std::chrono::steady_clock;

namespace {

constexpr size_t kMaxBody = 8u << 20;                    // a message (a note with pictures in it)
constexpr std::chrono::seconds kSign{10};                // while a tool runs: that it does
constexpr size_t kMostFiles = 5;                         // PDFs that one note's pictures are of
constexpr const char* kFilesHere = "files-here.json";    // the PDFs fetched, the last read last
constexpr const char* kTarget = "server";
// Browsers say from which page a request is: from another than these it is no chat's
const std::set<std::string> kOrigins = {"https://claude.ai", "https://claude.com", "https://chatgpt.com", "https://gemini.google.com"};

void sendJson(httplib::Response& res, int status, const Json& j)
{
    res.status = status;
    res.set_content(j.dump(-1, ' ', false, Json::error_handler_t::replace), "application/json");
}

void refuse(httplib::Response& res, int status, const std::string& why) { sendJson(res, status, Json{{"error", why}}); }

// Opens the link that its own address has after '#': <library>/<key>?page=3. Browsers do not send
// that part, so neither this server nor a proxy hears what is read. It leads into OurNotes alone.
constexpr const char* kOpenPage = R"html(<!doctype html>
<html lang="en">
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="robots" content="noindex">
<title>Open in OurNotes</title>
<style>
:root { color-scheme: light dark; }
body { margin: 0; min-height: 100vh; display: flex; align-items: center; justify-content: center; font: 17px/1.5 system-ui, sans-serif; background: Canvas; color: CanvasText; }
main { padding: 24px; text-align: center; max-width: 21em; }
a { display: inline-block; padding: 13px 26px; border-radius: 14px; background: #2f5bd8; color: #fff; text-decoration: none; font-weight: 600; }
p { margin: 20px 0 0; font-size: 15px; opacity: .65; }
</style>
<main>
<a id="open" hidden>Open in OurNotes</a>
<p id="about">This link does not lead to anything in OurNotes.</p>
</main>
<script>
const to = location.hash.slice(1);
if (/^[\w.~%-]+\/[A-Z0-9]{8}(\?[\w.~%=&,-]*)?$/.test(to)) {
  const link = document.getElementById("open");
  link.href = "ournotes://item/" + to;
  link.hidden = false;
  document.getElementById("about").textContent = "If nothing opens: OurNotes has to be on this device (on a computer, version 0.3.10 or later), and some apps' own browsers do not open it. Their menu has \u201cOpen in browser\u201d.";
  location.href = link.href;
}
</script>
</html>
)html";

std::string asPattern(const std::string& path)  // (the server matches paths with regular expressions)
{
    std::string out;
    for (char c : path) {
        if (std::string_view(".^$|()[]{}*+?\\").find(c) != std::string_view::npos)
            out += '\\';
        out += c;
    }
    return out;
}

// "https://example.org/o" -> its path "/o/" and the address links begin with; throws on one that is none
struct OpenPage {
    std::string path, links;
    explicit OpenPage(std::string url)
    {
        if (url.empty())
            return;
        if (url.back() != '/')
            url += '/';
        const auto host = url.find("://");
        const auto from = host == std::string::npos ? host : url.find('/', host + 3);
        if ((!startsWith(url, "https://") && !startsWith(url, "http://")) || from == host + 3 || url.find_first_of("?#()<>\" ") != std::string::npos)
            throw Error("--links should be the address of a page, such as https://example.org/o/");
        path = url.substr(from);
        links = url + "#";
    }
};

} // namespace

struct McpHttpServer::State {
    CommandMap& commands;
    McpHttpOptions options;
    const OpenPage page;
    std::unique_ptr<McpOAuth> oauth;

    struct Known {
        std::string user;
        Clock::time_point until;
    };
    std::mutex knownMutex;
    std::map<std::string, Known> known;  // by the token's hash
    // One tool at a time: the commands write to standard output, which is one for all
    std::mutex work;
    std::map<std::string, Clock::time_point> synced;  // by user

    State(CommandMap& c, McpHttpOptions o) : commands(c), options(std::move(o)), page(options.links)
    {
        auto at = options.address;
        while (!at.empty() && at.back() == '/')
            at.pop_back();
        if (at.empty())
            return;
        if ((!startsWith(at, "https://") && !startsWith(at, "http://127.0.0.1")) || at.find_first_of("?#()<>\" ", 8) != std::string::npos || at.find('/', 8) != std::string::npos)
            throw Error("--address should be this server's own, such as https://mcp.example.org");
        fs::create_directories(options.dir);
        oauth = std::make_unique<McpOAuth>(McpOAuth::Options{at, at + "/mcp", options.dir / "oauth.json", options.server, options.verifyTls, options.oauthAlso});
    }

    // Whose token it is; empty: nobody's. Throws when the server cannot be asked.
    std::string userOf(const std::string& token)
    {
        if (token.size() < 16 || token.size() > 256)
            return {};
        auto hash = sha256Hex(token);
        {
            std::lock_guard lock(knownMutex);
            if (auto it = known.find(hash); it != known.end() && Clock::now() < it->second.until)
                return it->second.user;
        }
        std::string user;
        try {
            user = jstr(sync::HttpTransport(options.server, token, options.verifyTls).me(), "username");
        } catch (const sync::SyncError& e) {
            if (e.status != 401 && e.status != 403)
                throw;
        }
        std::lock_guard lock(knownMutex);
        for (auto it = known.begin(); it != known.end();)
            it = Clock::now() >= it->second.until ? known.erase(it) : std::next(it);
        if (user.empty())
            known.erase(hash);
        else
            known[hash] = {user, Clock::now() + options.known};
        return user;
    }

    fs::path folder(const std::string& user) const
    {
        // (a user's name has letters, digits and _.- only, and could be ".." all the same)
        return options.dir / u8path("user-" + user);
    }

    // The copy as the server has it, and what was changed in it sent there. What went wrong is thrown.
    sync::SyncReport syncCopy(Library& lib, const std::string& token)
    {
        sync::HttpTransport server(options.server, token, options.verifyTls);
        sync::SyncOptions o;
        o.downloadFiles = false;
        auto report = sync::SyncEngine(lib, server, kTarget, o).syncAll();
        if (!report.errors.empty())
            throw Error(join(report.errors, "\n"));
        return report;
    }

    // --- the PDFs' files ----------------------------------------------------------------------

    struct Files {
        fs::path list;
        std::deque<std::pair<int64_t, std::string>> here;  // library and key
        explicit Files(const fs::path& dir) : list(dir / kFilesHere)
        {
            std::error_code ec;
            auto j = fs::exists(list, ec) ? Json::parse(readFile(list), nullptr, false) : Json();
            if (j.is_array())
                for (auto& f : j)
                    if (f.is_object())
                        here.emplace_back(jint(f, "library"), jstr(f, "key"));
        }
        void read(int64_t library, const std::string& key)
        {
            here.erase(std::remove(here.begin(), here.end(), std::pair(library, key)), here.end());
            here.emplace_back(library, key);
        }
        // (only files that are on the server, so that nothing is lost)
        void keepLast(Library& lib, size_t n)
        {
            while (here.size() > n) {
                auto [id, key] = here.front();
                here.pop_front();
                std::error_code ec;
                if (auto att = lib.item(id, key))
                    if (auto file = lib.attachmentFile(id, *att); !file.empty())
                        fs::remove(file, ec);
            }
            Json j = Json::array();
            for (auto& [id, key] : here)
                j.push_back(Json{{"library", id}, {"key", key}});
            writeFileAtomic(list, j.dump());
        }
    };

    // The PDFs that the tool is to read (or the item, or the annotation, that they are of)
    static std::set<std::string> toRead(const std::string& tool, const Json& args)
    {
        std::set<std::string> keys;
        if (tool == "read_text" || tool == "view_page" || tool == "annotate_pdf" || tool == "get_outline" || tool == "search_text" ||
            (tool == "get_link" && (args.contains("page") || args.contains("pages"))))
            keys = {jstr(args, "key")};
        if (tool == "fetch")
            keys = {jstr(args, "id")};
        if (tool == "add_note" || tool == "edit_note") {  // places of PDFs, as pictures in the text
            const auto text = jstr(args, "text");
            for (size_t at = 0; (at = text.find("pdf:", at)) != std::string::npos; at += 4)
                if (auto key = text.substr(at + 4, 8); isValidKey(key))
                    keys.insert(key);
            if (keys.size() > kMostFiles)
                throw Error("pictures of at most " + std::to_string(kMostFiles) + " PDFs in one call");
        }
        return keys;
    }

    // Those, if they are not here
    void fetchFor(Library& lib, const std::string& token, const std::string& user, const std::string& tool, const std::set<std::string>& keys)
    {
        if (keys.empty())
            return;
        Files files(folder(user));
        const bool textOnly = tool == "read_text" || tool == "get_outline" || tool == "search_text" || tool == "fetch";
        for (auto& key : keys)
            fetch(lib, token, key, files, textOnly);
        files.keepLast(lib, std::max(options.keptFiles, keys.size()));
    }

    // textOnly: not the file of a PDF whose text is kept
    void fetch(Library& lib, const std::string& token, const std::string& key, Files& files, bool textOnly)
    {
        for (auto& l : lib.libraries()) {
            auto item = lib.item(l.id, key);
            if (item && jstr(*item, "itemType") == "annotation")  // (its place on the page)
                item = lib.item(l.id, jstr(*item, "parentItem"));
            if (!item)
                continue;
            std::vector<Json> pdfs;
            if (jstr(*item, "itemType") == "attachment")
                pdfs = {*item};
            else
                pdfs = lib.children(l.id, jstr(*item, "key"), "attachment");
            for (auto& a : pdfs) {
                if (jstr(a, "contentType") != "application/pdf" || !schema::isStoredLinkMode(jstr(a, "linkMode")) || jbool(a, "deleted"))
                    continue;
                if (textOnly && paperIsRead(lib, l.id, a))
                    continue;
                if (!lib.attachmentFileExists(l.id, a)) {
                    sync::HttpTransport server(options.server, token, options.verifyTls);
                    sync::SyncOptions o;
                    o.downloadFiles = false;
                    if (!sync::SyncEngine(lib, server, kTarget, o).downloadAttachment(l.id, jstr(a, "key")))
                        continue;  // (the tool says that it is not there)
                }
                files.read(l.id, jstr(a, "key"));
            }
        }
    }

    // --- reading ahead -------------------------------------------------------------------------

    // The PDFs' text and outlines (paper.h), and arXiv's LaTeX, one after the other, whenever a tool was
    // used: what is new since. At half of one processor's time at most, and not while a tool runs.
    struct Reader {
        std::mutex mutex;
        std::condition_variable wake;
        std::map<std::string, std::string> wanted;  // user: a token, for as long as that takes
        std::map<std::string, Clock::time_point> failed;  // what could not be had or read: until then not again
        std::map<std::string, int> missing;               // files that were not there: how often
        bool stop = false;
        std::thread thread;

        bool isFailed(const std::string& key)
        {
            auto it = failed.find(key);
            return it != failed.end() && Clock::now() < it->second;
        }
    } reader;

    // Something new on the ournotesd (a paper added on the phone): the copy is synced, and what is new
    // is read. With the token shown last; when that is taken back, until the next one comes.
    struct Watched {
        std::atomic<uint64_t> syncs{0};
        std::atomic<bool> over{false};  // the token is good no more
        std::unique_ptr<sync::ChangeWatcher> watcher;
    };
    std::mutex watchedMutex;
    std::map<std::string, std::shared_ptr<Watched>> watched;  // by user

    void watchFor(const std::string& user, const std::string& token)
    {
        std::shared_ptr<Watched> before;
        struct End {  // (after the lock is given back: it waits for what the watcher does just now)
            std::shared_ptr<Watched>& w;
            ~End()
            {
                if (w)
                    w->watcher.reset();
            }
        } end{before};
        std::lock_guard lock(watchedMutex);
        auto& now = watched[user];
        if (now && !now->over)
            return;
        before = std::move(now);
        now = std::make_shared<Watched>();
        std::weak_ptr<Watched> self = now;
        sync::ChangeWatcher::Hooks hooks;
        hooks.connect = [this, self, token]() -> std::unique_ptr<sync::Transport> {
            auto t = std::make_unique<sync::HttpTransport>(options.server, token, options.verifyTls);
            try {
                t->me();
            } catch (const sync::SyncError& e) {
                if (e.status == 401 || e.status == 403)
                    if (auto w = self.lock())
                        w->over = true;
                throw;
            }
            return t;
        };
        hooks.pulledVersions = [this, user] {
            std::map<std::string, int64_t> pulled;
            fs::create_directories(folder(user));
            Library lib(folder(user));
            for (auto& l : lib.libraries())
                if (l.syncTarget == kTarget)
                    pulled[l.uid] = l.syncVersion;
            return pulled;
        };
        hooks.syncCount = [self] {
            auto w = self.lock();
            return w ? w->syncs.load() : 0;
        };
        hooks.changed = [this, self, user, token] {
            auto w = self.lock();
            if (!w)
                return;
            // (a paper comes in several steps, its file last)
            if (!restFor(options.settle))
                return;
            ++w->syncs;
            try {
                std::lock_guard lock(work);
                Library lib(folder(user));
                lib.setFollowsLinks(false);
                syncCopy(lib, token);
                synced[user] = Clock::now();
            } catch (const std::exception& e) {
                std::fprintf(stderr, "%s %s: the copy is not synced: %s\n", nowIso().c_str(), user.c_str(), e.what());
            }
            ++w->syncs;
            readLater(user, token);
        };
        now->watcher = std::make_unique<sync::ChangeWatcher>(std::move(hooks));
    }

    // Those whose tokens this service has of its own are watched from the start on
    std::thread starting;

    void begin()
    {
        if (!options.readAhead || options.tokenFile.empty())
            return;
        std::vector<std::string> tokens;
        for (auto& line : split(readFile(options.tokenFile), '\n'))
            if (auto t = trim(line); !t.empty() && t[0] != '#')
                tokens.push_back(t);
        starting = std::thread([this, tokens] {
            auto left = tokens;
            for (auto wait = std::chrono::seconds(1); !left.empty(); wait = std::min(wait * 2, std::chrono::seconds(300))) {
                std::vector<std::string> later;
                for (auto& t : left) {
                    try {
                        if (auto user = userOf(t); !user.empty()) {
                            watchFor(user, t);
                            readLater(user, t);  // (what was left before a restart)
                        } else
                            std::fprintf(stderr, "%s a token in %s is of nobody (any more)\n", nowIso().c_str(), pathString(options.tokenFile).c_str());
                    } catch (const std::exception&) {  // (the ournotesd is not up yet)
                        later.push_back(t);
                    }
                }
                left.swap(later);
                if (!left.empty() && !restFor(wait))
                    return;
            }
        });
    }

    ~State()
    {
        {
            std::lock_guard lock(reader.mutex);
            reader.stop = true;
        }
        reader.wake.notify_all();
        if (starting.joinable())
            starting.join();
        {
            std::map<std::string, std::shared_ptr<Watched>> all;
            {
                std::lock_guard lock(watchedMutex);
                all.swap(watched);
            }
            for (auto& [user, w] : all)
                w->watcher.reset();
        }
        if (reader.thread.joinable())
            reader.thread.join();
    }

    void readLater(const std::string& user, const std::string& token)
    {
        if (!options.readAhead && !options.latexAhead)
            return;
        std::lock_guard lock(reader.mutex);
        reader.wanted[user] = token;
        if (!reader.thread.joinable())
            reader.thread = std::thread([this] { readAll(); });
        reader.wake.notify_all();
    }

    bool restFor(std::chrono::milliseconds t)  // false: to end
    {
        std::unique_lock lock(reader.mutex);
        return !reader.wake.wait_for(lock, t, [&] { return reader.stop; });
    }

    void readAll()
    {
        for (;;) {
            std::string user, token;
            {
                std::unique_lock lock(reader.mutex);
                reader.wake.wait(lock, [&] { return reader.stop || !reader.wanted.empty(); });
                if (reader.stop)
                    return;
                user = reader.wanted.begin()->first;
                token = reader.wanted.begin()->second;
                reader.wanted.erase(reader.wanted.begin());
            }
            bool again = false;
            try {
                if (options.readAhead)
                    again = readPdfs(user, token);
                if (options.latexAhead)
                    fetchLatex(user, token);
            } catch (const std::exception& e) {
                std::fprintf(stderr, "%s reading ahead: %s\n", nowIso().c_str(), e.what());
            }
            if (!restFor(options.settle))  // (looking through the library for what is new is work too)
                return;
            if (again)
                readLater(user, token);
        }
    }

    // True: a file was not on the ournotesd yet, and is to be looked for again
    bool readPdfs(const std::string& user, const std::string& token)
    {
        Library lib(folder(user));
        lib.setFollowsLinks(false);
        int read = 0;
        bool again = false;
        for (auto& l : lib.libraries()) {
            const auto known = lib.fulltext().keys(l.id);
            for (auto& r : lib.itemRows(l.id)) {
                if (r.itemType != "attachment" || r.contentType != "application/pdf" || r.trashed || !schema::isStoredLinkMode(r.linkMode))
                    continue;
                const auto started = Clock::now();
                auto pdf = lib.item(l.id, r.key);
                if (reader.isFailed(r.key)) {
                    again = again || (reader.missing.count(r.key) && reader.missing[r.key] < 20);
                    continue;
                }
                if (!pdf || (known.count(r.key) && paperIsRead(lib, l.id, *pdf)))
                    continue;
                bool brought = false;
                {
                    std::lock_guard lock(work);  // (its file is not one that a tool takes away meanwhile)
                    if (!lib.attachmentFileExists(l.id, *pdf)) {
                        sync::HttpTransport server(options.server, token, options.verifyTls);
                        sync::SyncOptions o;
                        o.downloadFiles = false;
                        try {
                            brought = sync::SyncEngine(lib, server, kTarget, o).downloadAttachment(l.id, r.key);
                        } catch (const std::exception&) {
                        }
                        if (!brought) {  // (of a paper just added the file comes last)
                            const bool soon = ++reader.missing[r.key] < 20;
                            reader.failed[r.key] = Clock::now() + (soon ? options.settle * 2 : std::chrono::hours(6));
                            again = again || soon;
                            continue;
                        }
                    }
                }
                if (!readPaper(lib, l.id, *pdf))
                    reader.failed[r.key] = Clock::now() + std::chrono::hours(24);
                else
                    ++read;
                if (brought) {
                    std::lock_guard lock(work);
                    Files files(folder(user));
                    if (std::none_of(files.here.begin(), files.here.end(), [&](auto& f) { return f.first == l.id && f.second == r.key; })) {
                        std::error_code ec;
                        if (auto file = lib.attachmentFile(l.id, *pdf); !file.empty())
                            fs::remove(file, ec);
                    }
                }
#ifdef __GLIBC__
                malloc_trim(0);
#endif
                if (!restFor(std::max(std::chrono::milliseconds(200), std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started))))
                    return false;
            }
        }
        if (read && options.log)
            std::fprintf(stderr, "%s %s: the text of %d PDFs read ahead\n", nowIso().c_str(), user.c_str(), read);
        return again;
    }

    void fetchLatex(const std::string& user, const std::string& token)
    {
        std::vector<std::string> ids;
        fs::path cache;
        {
            Library lib(folder(user));
            cache = arxivCache(lib);
            for (auto& [l, id] : arxivPapers(lib))
                if (!formats::arxivSourceKept(id, cache) && !reader.isFailed(id))
                    ids.push_back(id);
        }
        int fetched = 0, unanswered = 0;
        for (auto& id : ids) {
            try {
                formats::arxivSource(id, cache);
                ++fetched;
            } catch (const std::exception&) {  // (none, which is kept; or arXiv does not answer: at the next start)
                if (!formats::arxivSourceKept(id, cache)) {
                    reader.failed[id] = Clock::now() + std::chrono::hours(1);
                    if (++unanswered == 3)
                        break;
                }
            }
            if (!restFor(std::chrono::seconds(4)))
                return;
            std::lock_guard lock(reader.mutex);
            if (!reader.wanted.empty() && &id != &ids.back()) {  // (something new: its PDF first, then the rest of these)
                reader.wanted.emplace(user, token);
                return;
            }
        }
        if (!ids.empty() && options.log)
            std::fprintf(stderr, "%s %s: LaTeX of %d of %d papers fetched from arXiv\n", nowIso().c_str(), user.c_str(), fetched, (int)ids.size());
    }

    // --- a message -----------------------------------------------------------------------------

    // Who asks: the user, a token of the ournotesd for them, the chat, and whether it may change things
    struct Caller {
        std::string user, token, chat = "Claude";
        bool write = true;
    };

    std::optional<Json> answer(const Caller& caller, const Json& message)
    {
        const auto &user = caller.user, &token = caller.token;
        const bool runs = message.is_object() && jstr(message, "method") == "tools/call";
        std::unique_lock lock(work, std::defer_lock);
        if (runs)
            lock.lock();
        McpOptions o;
        o.dataDir = folder(user);
        o.write = caller.write;
        o.remote = true;
        o.author = caller.chat;
        o.links = page.links;
        auto open = [&] {
            fs::create_directories(o.dataDir);
            auto lib = std::make_unique<Library>(o.dataDir);
            lib->setFollowsLinks(false);
            return lib;
        };
        std::optional<KeptChanges> kept;
        o.before = [&](const std::string& tool, const Json& args) {
            auto lib = open();
            const auto files = toRead(tool, args);
            try {
                if (auto it = synced.find(user); it == synced.end() || Clock::now() - it->second > options.fresh) {
                    syncCopy(*lib, token);
                    synced[user] = Clock::now();
                }
                fetchFor(*lib, token, user, tool, files);
            } catch (const std::exception& e) {
                throw Error(std::string("the user's library cannot be read from the server just now: ") + e.what());
            }
            kept.emplace(o.dataDir);
            kept->before(*lib, tool, args);
        };
        o.after = [&](bool changes) -> std::string {
            readLater(user, token);
            if (options.readAhead)
                watchFor(user, token);
            if (!changes)
                return {};
            auto lib = open();
            std::string said;
            if (auto number = kept ? kept->after(*lib) : 0)
                said = "(change " + std::to_string(number) + ": undo_change undoes it)";
            try {
                auto report = syncCopy(*lib, token);
                synced[user] = Clock::now();
                Files files(o.dataDir);  // (what was added is on the server now, with its file)
                for (auto& c : report.changes)
                    if (c.type == "file" && !c.incoming)
                        files.read(c.libraryId, c.key);
                files.keepLast(*lib, options.keptFiles);
            } catch (const std::exception& e) {
                synced.erase(user);
                return said + (said.empty() ? "" : "\n") +
                       "(It is kept, but could not be sent to the user's devices yet; the next tool sends it: " + e.what() + ")";
            }
            return said;
        };
        auto started = Clock::now();
        auto reply = answerMcp(commands, o, message);
        if (options.log && runs) {
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - started).count();
            auto name = message.contains("params") && message["params"].is_object() ? jstr(message["params"], "name") : std::string();
            std::fprintf(stderr, "%s %s %.40s %lldms%s\n", nowIso().c_str(), user.c_str(), name.c_str(), (long long)ms,
                         reply && (reply->contains("error") || (reply->contains("result") && jbool((*reply)["result"], "isError"))) ? " refused or failed" : "");
        }
        return reply;
    }

    void post(const httplib::Request& req, httplib::Response& res)
    {
        res.set_header("Cache-Control", "no-store");
        if (auto origin = req.get_header_value("Origin"); !origin.empty() && !kOrigins.count(origin))
            return refuse(res, 403, "not from there");
        auto said = req.get_header_value("Authorization");
        const std::string given = startsWith(toLower(said.substr(0, 7)), "bearer ") ? trim(said.substr(7)) : std::string();
        Caller caller;
        caller.token = given;
        if (oauth && McpOAuth::isOurs(given)) {
            auto grant = oauth->grantOf(given);
            caller.token = grant ? grant->token : std::string();
            if (grant) {
                caller.chat = grant->chat;
                caller.write = grant->write;
            }
        }
        try {
            caller.user = caller.token.empty() ? std::string() : userOf(caller.token);
        } catch (const std::exception&) {
            return refuse(res, 503, "the ournotesd server does not answer");
        }
        if (caller.user.empty()) {
            if (oauth && caller.token != given && !caller.token.empty())
                oauth->forget(given);
            res.set_header("WWW-Authenticate", oauth ? oauth->challenge(!given.empty()) : "Bearer");
            return refuse(res, 401, "a token of the ournotesd server is needed");
        }
        auto message = Json::parse(req.body, nullptr, false);
        if (message.is_discarded())
            return sendJson(res, 400, Json{{"jsonrpc", "2.0"}, {"id", nullptr}, {"error", Json{{"code", -32700}, {"message", "Parse error"}}}});
        if (message.is_array()) {  // (a batch, from an older client)
            Json all = Json::array();
            for (auto& m : message)
                if (auto a = answer(caller, m))
                    all.push_back(*a);
            if (all.empty())
                res.status = 202;
            else
                sendJson(res, 200, all);
            return;
        }
        const bool runs = message.is_object() && jstr(message, "method") == "tools/call" && message.contains("id");
        if (!runs || req.get_header_value("Accept").find("text/event-stream") == std::string::npos) {
            if (auto a = answer(caller, message))
                sendJson(res, 200, *a);
            else
                res.status = 202;
            return;
        }
        // A tool may take minutes (papers looked up, their PDFs fetched): meanwhile a sign now and
        // then, or a proxy on the way takes the connection for dead.
        struct Running {
            std::mutex mutex;
            std::condition_variable wake;
            std::optional<std::string> answer;
            std::thread thread;
            ~Running() { thread.join(); }
        };
        auto running = std::make_shared<Running>();
        running->thread = std::thread([this, caller, message, r = running.get()] {
            auto a = answer(caller, message);
            std::lock_guard lock(r->mutex);
            r->answer = a ? a->dump(-1, ' ', false, Json::error_handler_t::replace) : std::string("{}");
            r->wake.notify_all();
        });
        res.set_header("X-Accel-Buffering", "no");  // (nginx: passed on as it comes)
        res.set_chunked_content_provider("text/event-stream", [running](size_t, httplib::DataSink& sink) {
            std::unique_lock lock(running->mutex);
            if (!running->wake.wait_for(lock, kSign, [&] { return running->answer.has_value(); })) {
                static const std::string sign = ": at work\n\n";
                return sink.write(sign.data(), sign.size());
            }
            auto event = "event: message\ndata: " + *running->answer + "\n\n";
            if (!sink.write(event.data(), event.size()))
                return false;
            sink.done();
            return true;
        });
    }
};

McpHttpServer::McpHttpServer(CommandMap& commands, McpHttpOptions options)
    : state_(std::make_unique<State>(commands, std::move(options)))
{
    setConfined(true);
    registerKeptChangesCommands(commands);
    registerChatCommands(commands);
    state_->begin();
}

McpHttpServer::~McpHttpServer() { setConfined(false); }

void McpHttpServer::mount(httplib::Server& server)
{
    auto* s = state_.get();
    server.set_payload_max_length(kMaxBody);
    server.Post("/mcp", [s](const httplib::Request& req, httplib::Response& res) {
        try {
            s->post(req, res);
        } catch (const std::exception& e) {
            std::cerr << "ournotes-cli mcp: " << e.what() << std::endl;
            refuse(res, 500, "failed");
        }
    });
    auto only = [](const httplib::Request&, httplib::Response& res) {
        res.set_header("Allow", "POST");
        refuse(res, 405, "POST only");
    };
    server.Get("/mcp", only);
    server.Delete("/mcp", only);
    if (s->oauth)
        s->oauth->mount(server);
    if (!s->page.path.empty())
        server.Get(asPattern(s->page.path), [](const httplib::Request&, httplib::Response& res) {
            res.set_header("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; script-src 'unsafe-inline'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'");
            res.set_header("Referrer-Policy", "no-referrer");
            res.set_header("Cache-Control", "public, max-age=3600");
            res.set_content(kOpenPage, "text/html; charset=utf-8");
        });
}

// --- the command -----------------------------------------------------------------------------------

namespace {
std::atomic<bool> g_stop{false};
extern "C" void onMcpStop(int) { g_stop = true; }
} // namespace

int serveMcpHttp(Args& args)
{
    auto at = args.option("--http");
    auto colon = at.rfind(':');
    auto host = colon == std::string::npos ? std::string("127.0.0.1") : at.substr(0, colon);
    int port = 0;
    try {
        port = std::stoi(colon == std::string::npos ? at : at.substr(colon + 1));
    } catch (const std::exception&) {
    }
    McpHttpOptions options;
    options.server = args.option("--server");
    options.verifyTls = !args.flag("--insecure");
    options.links = args.option("--links");
    options.log = true;
    options.address = args.option("--address");
    options.oauthAlso = commaList(args.option("--oauth-also"));
    options.tokenFile = u8path(args.option("--token-file"));
    options.readAhead = options.latexAhead = !args.flag("--no-reading-ahead");
    if (port < 1 || port > 65535 || options.server.empty() || args.option("--data-dir").empty()) {
        std::cerr << "usage: ournotes-cli mcp --http [HOST:]PORT --server URL [--insecure] [--address URL] [--links URL] --data-dir DIR\n"
                     "       (DIR: for copies of the users' libraries, not a library; see docs/mcp.md)\n";
        return 1;
    }
#ifndef _WIN32
    umask(077);
    std::signal(SIGPIPE, SIG_IGN);
#endif
    options.dir = u8path(args.option("--data-dir"));
    fs::create_directories(options.dir);
    Config config(options.dir / "config.json");
    CommandMap commands;
    registerAllCommands(commands, config);
    McpHttpServer mcp(commands, options);
    httplib::Server server;
    mcp.mount(server);
    server.set_read_timeout(30);
    server.set_write_timeout(60);
    if (!server.bind_to_port(host, port)) {
        std::cerr << "ournotes-cli mcp: cannot listen on " << host << ":" << port << "\n";
        return 1;
    }
    std::signal(SIGINT, onMcpStop);
    std::signal(SIGTERM, onMcpStop);
    std::atomic<bool> finished{false};
    std::thread watcher([&] {
        while (!g_stop && !finished)
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        while (!finished) {
            server.stop();
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    });
    std::cerr << "ournotes-cli mcp " << OURNOTES_VERSION << ": http://" << host << ":" << port << "/mcp, for the users of "
              << options.server << std::endl;
    bool ok = server.listen_after_bind();
    finished = true;
    watcher.join();
    return ok ? 0 : 1;
}
