#include "mobile/accounts.h"

#include <algorithm>

#include "core/hash.h"
#include "core/util.h"

namespace on::mobile::accounts {

namespace {

constexpr const char* kShown = "/mobile/libraryDir";
constexpr const char* kLibraries = "/mobile/libraries";  // {an account's key: {dir, id}}
constexpr const char* kKept = "/mobile/kept";            // {dir: what is remembered of it}

// The same for the same account, whatever id it had when it was signed in to
std::string keyOf(const SyncTarget& t)
{
    auto url = toLower(t.url);
    while (!url.empty() && url.back() == '/')
        url.pop_back();
    return md5Hex(url + '\n' + t.username).substr(0, 8);
}

Json object(const Config& config, const char* where)
{
    auto v = config.get(where, Json::object());
    return v.is_object() ? v : Json::object();
}

bool isName(const std::string& s)
{
    return s == "library" || (startsWith(s, "library-") && s.size() == 16 &&
                              std::all_of(s.begin() + 8, s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }));
}

} // namespace

std::string libraryDir(const Config& config)
{
    auto v = config.get(kShown, "library");
    auto s = v.is_string() ? v.get<std::string>() : std::string();
    return isName(s) ? s : "library";
}

void adopt(Config& config)
{
    auto active = config.activeTarget();
    if (!active || !object(config, kLibraries).empty())
        return;
    config.set(kLibraries, Json{{keyOf(*active), {{"dir", libraryDir(config)}, {"id", active->id}}}});
    config.save();
}

std::string idBefore(const Config& config, const SyncTarget& account)
{
    auto all = object(config, kLibraries);
    auto it = all.find(keyOf(account));
    return it != all.end() ? jstr(*it, "id") : std::string();
}

static bool isFree(const Json& all, const std::string& dir)
{
    return std::none_of(all.begin(), all.end(), [&](const Json& a) { return jstr(a, "dir") == dir; });
}

bool takesShown(const Config& config, const SyncTarget& account)
{
    auto all = object(config, kLibraries);
    return !all.contains(keyOf(account)) && isFree(all, libraryDir(config));
}

bool show(Config& config, const SyncTarget& account)
{
    auto all = object(config, kLibraries);
    const auto key = keyOf(account), now = libraryDir(config);
    std::string dir;
    if (auto it = all.find(key); it != all.end() && isName(jstr(*it, "dir")))
        dir = jstr(*it, "dir");
    else if (isFree(all, now))
        dir = now;
    else
        dir = "library-" + key;
    all[key] = {{"dir", dir}, {"id", account.id}};
    config.set(kLibraries, all);
    if (dir == now)
        return false;
    auto kept = object(config, kKept);
    Json before = Json::object();
    const Json after = kept.contains(dir) ? kept[dir] : Json::object();
    for (auto [name, none] : {std::pair<const char*, Json>{"library", 0}, {"recent", Json::array()}, {"lastSync", 0}}) {
        const auto where = std::string("/mobile/") + name;
        before[name] = config.get(where, none);
        config.set(where, after.value(name, none));
    }
    kept[now] = before;
    kept.erase(dir);
    config.set(kKept, kept);
    config.set(kShown, dir);
    return true;
}

} // namespace on::mobile::accounts
