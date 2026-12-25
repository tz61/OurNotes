#include "cli/kept_changes.h"

#include <algorithm>
#include <functional>
#include <iostream>
#include <map>
#include <set>

using namespace on;

namespace {

constexpr const char* kFile = "changes.json";
constexpr size_t kMost = 200;
constexpr size_t kMostBytes = 6u << 20;
constexpr size_t kShown = 300;  // of a text, in the list

Json load(const fs::path& file)
{
    std::error_code ec;
    auto j = fs::exists(file, ec) ? Json::parse(readFile(file), nullptr, false) : Json();
    if (!j.is_object() || !j.contains("changes") || !j["changes"].is_array())
        j = Json{{"last", 0}, {"changes", Json::array()}};
    return j;
}

void save(const fs::path& file, Json& all)
{
    auto& changes = all["changes"];
    while (changes.size() > kMost)
        changes.erase(changes.begin());
    auto text = all.dump(-1, ' ', false, Json::error_handler_t::replace);
    while (text.size() > kMostBytes && changes.size() > 1) {
        changes.erase(changes.begin());
        text = all.dump(-1, ' ', false, Json::error_handler_t::replace);
    }
    writeFileAtomic(file, text);
}

// An object's own content; null when there is none
Json content(const std::optional<Json>& item)
{
    if (!item)
        return nullptr;
    Json d = *item;
    d.erase("version");
    d.erase("dateModified");
    return d;
}

std::vector<std::string> stringsOf(const Json& args, const char* name)
{
    std::vector<std::string> out;
    if (!args.contains(name))
        return out;
    if (args[name].is_string())
        out.push_back(args[name].get<std::string>());
    else if (args[name].is_array())
        for (auto& v : args[name])
            if (v.is_string())
                out.push_back(v.get<std::string>());
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

Json* numbered(Json& all, int64_t number)
{
    for (auto& c : all["changes"])
        if (jint(c, "number") == number)
            return &c;
    return nullptr;
}

std::optional<Json> objectNow(Library& lib, const Json& object)
{
    auto l = lib.libraryByUid(jstr(object, "library"));
    return l ? lib.item(l->id, jstr(object, "key")) : std::nullopt;
}

// What became of the objects of a change begun; those that are as they were are left out
void finish(Library& lib, Json& change)
{
    Json objects = Json::array();
    for (auto& o : change["objects"]) {
        o["after"] = content(objectNow(lib, o));
        if (o["after"] != o["before"])
            objects.push_back(o);
    }
    change["objects"] = std::move(objects);
    change.erase("begun");
}

// The fields that a change made different
std::set<std::string> fieldsChanged(const Json& before, const Json& after)
{
    std::set<std::string> out;
    for (auto* j : {&before, &after})
        if (j->is_object())
            for (auto& [name, value] : j->items())
                if (before.value(name, Json()) != after.value(name, Json()))
                    out.insert(name);
    return out;
}

std::string shown(const std::string& field, const Json& value)
{
    if (value.is_null())
        return {};
    auto s = value.is_string() ? value.get<std::string>() : value.dump(-1, ' ', false, Json::error_handler_t::replace);
    if (field == "note")
        s = trim(htmlToText(s));
    if (s.size() <= kShown)
        return s;
    size_t n = kShown;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
        --n;
    return s.substr(0, n) + "...";
}

std::string nameOf(const Json& d)
{
    auto type = jstr(d, "itemType");
    if (type == "note")
        return shown("title", trim(htmlToText(jstr(d, "note"))).substr(0, 80));
    if (type == "annotation")
        return shown("title", jstr(d, "annotationText").empty() ? jstr(d, "annotationComment") : jstr(d, "annotationText"));
    return jstr(d, "title");
}

int cmdChanges(Library& lib, Args& args)
{
    auto all = load(lib.dataDir() / kFile);
    int left = (int)numberOption(args, "--limit", 20, 1, (double)kMost);
    Json out = Json::array();
    auto& changes = all["changes"];
    for (auto it = changes.rbegin(); it != changes.rend() && left > 0; ++it) {
        if (it->contains("begun"))
            continue;
        Json objects = Json::array();
        for (auto& o : (*it)["objects"]) {
            const Json &before = o["before"], &after = o["after"];
            const Json& any = before.is_null() ? after : before;
            Json shownObject{{"key", jstr(o, "key")}, {"type", jstr(any, "itemType")}, {"name", nameOf(any)}};
            if (after.is_null()) {
                shownObject["deleted"] = true;
                for (auto name : {"annotationType", "annotationPageLabel", "annotationComment"})
                    if (!jstr(before, name).empty())
                        shownObject[name] = shown(name, before[name]);
            } else if (before.is_null()) {
                shownObject["putBack"] = true;
            } else {
                Json fields = Json::object();
                for (auto& f : fieldsChanged(before, after))
                    fields[f] = Json{{"before", shown(f, before.value(f, Json()))}, {"after", shown(f, after.value(f, Json()))}};
                shownObject["fields"] = fields;
            }
            objects.push_back(std::move(shownObject));
        }
        Json c{{"change", jint(*it, "number")}, {"time", jstr(*it, "time")}, {"tool", jstr(*it, "tool")}, {"objects", objects}};
        if (it->contains("undoneBy"))
            c["undoneBy"] = (*it)["undoneBy"];
        out.push_back(std::move(c));
        --left;
    }
    std::cout << out.dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
    return 0;
}

int cmdUndo(Library& lib, Args& args)
{
    requirePositionals(args, 1);
    int64_t number = 0;
    try {
        number = std::stoll(args.positional(0));
    } catch (const std::exception&) {
    }
    auto file = lib.dataDir() / kFile;
    auto all = load(file);
    auto* change = numbered(all, number);
    if (!change || change->contains("begun"))
        throw Error("no change " + args.positional(0) + " is kept (see list_changes)");
    const bool anyway = args.flag("--anyway");
    // First all is looked at, then all is done
    std::vector<std::function<void()>> steps;
    std::vector<std::string> keys;
    for (auto& o : (*change)["objects"]) {
        auto key = jstr(o, "key");
        auto l = lib.libraryByUid(jstr(o, "library"));
        if (!l)
            throw Error("the library that " + key + " is in is not there any more");
        auto id = l->id;
        requireEditable(lib, id);
        const Json before = o["before"], after = o["after"];
        auto now = lib.item(id, key);
        if (after.is_null()) {  // it was deleted
            if (now)
                continue;
            if (auto parent = jstr(before, "parentItem"); !parent.empty() && !lib.item(id, parent))
                throw Error(key + " cannot be put back: what it was in (" + parent + ") is not in the library any more");
            steps.push_back([&lib, id, before] { lib.createItem(id, before); });
        } else if (before.is_null()) {  // it was put back after a deletion: deleted again
            if (!now)
                continue;
            if (jstr(*now, "itemType") != "annotation")
                throw Error(key + " is not deleted from here");
            if (content(now) != after && !anyway)
                throw Error(key + " was changed again since: with anyway it is deleted all the same");
            steps.push_back([&lib, id, key] { lib.eraseItems(id, {key}); });
        } else {
            if (!now)
                throw Error(key + " was deleted since");
            std::vector<std::pair<std::string, Json>> values;
            std::string again;
            for (auto& f : fieldsChanged(before, after)) {
                auto was = before.value(f, Json()), is = now->value(f, Json());
                if (is == was)
                    continue;
                if (is != after.value(f, Json()))
                    again += (again.empty() ? "" : ", ") + f;
                values.push_back({f, was});
            }
            if (!again.empty() && !anyway)
                throw Error(key + " was changed again since, by the user or by another tool (" + again +
                            "): nothing was put back. Ask the user; with anyway the earlier text replaces that too");
            if (values.empty())
                continue;
            steps.push_back([&lib, id, key, values] {
                lib.updateItem(id, key, [&](Json& d) {
                    for (auto& [name, value] : values) {
                        if (value.is_null())
                            d.erase(name);
                        else
                            d[name] = value;
                    }
                });
            });
        }
        keys.push_back(key);
    }
    if (steps.empty())
        throw Error("everything is as it was before change " + std::to_string(number) + " already");
    for (auto& step : steps)
        step();
    (*change)["undoneBy"] = jint(all, "last");  // (this one's own, begun by KeptChanges::before)
    save(file, all);
    for (auto& k : keys)
        std::cout << k << "  as it was before change " << number << "\n";
    return 0;
}

} // namespace

KeptChanges::KeptChanges(fs::path dir) : file_(std::move(dir) / kFile) {}

void KeptChanges::before(Library& lib, const std::string& tool, const Json& args)
{
    static const std::map<std::string, const char*> kTools = {
        {"edit_note", "note_key"}, {"set_fields", "key"}, {"edit_annotation", "key"}, {"delete_annotations", "keys"}, {"undo_change", ""}};
    auto it = kTools.find(tool);
    if (it == kTools.end())
        return;
    auto all = load(file_);
    for (auto& c : all["changes"])  // (one that was broken off, as by a power cut)
        if (c.contains("begun"))
            finish(lib, c);
    Json objects = Json::array();
    auto take = [&](const std::string& uid, int64_t id, const std::string& key) {
        objects.push_back(Json{{"library", uid}, {"key", key}, {"before", content(lib.item(id, key))}});
    };
    if (tool == "undo_change") {
        if (auto* c = numbered(all, jint(args, "change")))
            for (auto& o : (*c)["objects"])
                if (auto l = lib.libraryByUid(jstr(o, "library")))
                    take(l->uid, l->id, jstr(o, "key"));
    } else {
        for (auto& key : stringsOf(args, it->second))
            for (auto& l : lib.libraries())
                if (lib.item(l.id, key))
                    take(l.uid, l.id, key);
    }
    if (objects.empty())
        return;  // (the tool says that there is no such thing)
    auto number = jint(all, "last") + 1;
    all["last"] = number;
    all["changes"].push_back(Json{{"number", number}, {"time", nowIso()}, {"tool", tool}, {"objects", objects}, {"begun", true}});
    save(file_, all);
}

int64_t KeptChanges::after(Library& lib)
{
    auto all = load(file_);
    auto& changes = all["changes"];
    if (changes.empty() || !changes.back().contains("begun"))
        return 0;
    finish(lib, changes.back());
    int64_t number = jint(changes.back(), "number");
    if (changes.back()["objects"].empty()) {
        changes.erase(changes.size() - 1);
        all["last"] = number - 1;
        number = 0;
    }
    save(file_, all);
    return number;
}

void registerKeptChangesCommands(CommandMap& commands)
{
    commands["mcp-changes"] = cmdChanges;
    commands["mcp-undo"] = cmdUndo;
}
