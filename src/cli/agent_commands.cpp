// ournotes-cli commands for reading and changing a library, from a shell or an AI agent
// (see docs/agents.md): libraries and collections by name, JSON output, a PDF's text,
// fields, tags, notes, collections and the trash.

#include <cctype>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <functional>
#include <iostream>
#include <iterator>
#include <limits>
#include <optional>
#include <regex>
#include <set>
#include <string_view>
#include <unordered_set>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

#include "cli/agent_guide.h"
#include "cli/commands.h"
#include "cli/mcp_server.h"
#include "cli/paper.h"
#include "core/formula_tag.h"
#include "core/hash.h"
#include "core/ascii.h"
#include "core/links.h"
#include "core/note_markdown.h"
#include "core/reading_log.h"
#include "core/schema.h"
#include "formats/metadata.h"
#include "ournotes/version.h"
#include "pdf/document.h"

using namespace on;

namespace {

std::string lower(std::string s) { return toLower(s); }

// "FA26/CS8803": the names from the top collection down.
std::string collectionPath(const std::map<std::string, Json>& byKey, const Json& c)
{
    std::string path = jstr(c, "name");
    std::set<std::string> seen{jstr(c, "key")};
    for (auto p = c.value("parentCollection", Json()); p.is_string();) {
        auto it = byKey.find(p.get<std::string>());
        if (it == byKey.end() || !seen.insert(it->first).second)
            break;
        path = jstr(it->second, "name") + "/" + path;
        p = it->second.value("parentCollection", Json());
    }
    return path;
}

struct CollectionInfo {
    int64_t library;
    std::string libraryName;
    Json data;
    std::string path;
};

std::vector<CollectionInfo> allCollections(Library& lib, std::optional<int64_t> only = std::nullopt);

std::map<std::string, std::string> collectionPaths(Library& lib, int64_t id)
{
    std::map<std::string, std::string> paths;
    for (auto& c : allCollections(lib, id))
        paths[jstr(c.data, "key")] = c.path;
    return paths;
}

std::vector<CollectionInfo> allCollections(Library& lib, std::optional<int64_t> only)
{
    std::vector<CollectionInfo> out;
    for (auto& l : lib.libraries()) {
        if (only && l.id != *only)
            continue;
        std::map<std::string, Json> byKey;
        auto colls = lib.collections(l.id);
        for (auto& c : colls)
            byKey[jstr(c, "key")] = c;
        for (auto& c : colls)
            out.push_back({l.id, l.name, c, collectionPath(byKey, c)});
    }
    return out;
}

// HTML, unless it begins with a tag Markdown keeps too (<span style="color: …">, <u>...).
bool looksLikeHtml(const std::string& content)
{
    auto t = toLower(trim(content).substr(0, 8));
    if (!startsWith(t, "<"))
        return false;
    for (const char* inlineTag : {"<span ", "<span\t", "<u>", "<s>", "<sub>", "<sup>", "<br"})
        if (startsWith(t, inlineTag))
            return false;
    return true;
}

std::string asNoteHtml(const Args& args, const std::string& content)
{
    if (args.flag("--html") || (!args.flag("--markdown") && !args.flag("--text") && looksLikeHtml(content)))
        return content;
    return args.flag("--text") ? textToNoteHtml(content) : markdownToNoteHtml(content);
}

Json attachmentJson(Library& lib, int64_t id, const Json& a)
{
    Json j{{"key", jstr(a, "key")},
           {"title", jstr(a, "title")},
           {"contentType", jstr(a, "contentType")},
           {"linkMode", jstr(a, "linkMode")}};
    auto path = lib.attachmentFile(id, a);
    if (!path.empty() && !confined()) {
        j["path"] = pathString(path);
        j["exists"] = lib.attachmentFileExists(id, a);
    }
    if (!jstr(a, "url").empty())
        j["url"] = jstr(a, "url");
    j["annotations"] = lib.annotationCount(id, jstr(a, "key"));
    return j;
}

// A note's text as Markdown, in `j`; and what of it that does not show
void addMarkdown(Json& j, const std::string& html)
{
    auto m = noteToMarkdown(html);
    j["markdown"] = m.text;
    if (!m.lost.empty())
        j["not_in_markdown"] = std::vector<std::string>(m.lost.begin(), m.lost.end());
}

// An item with what is under it, for --json. Its notes as HTML and plain text, or as Markdown
// (`paths`: of the library's collections, by their keys)
Json itemJson(Library& lib, int64_t id, const std::string& libraryName, const Json& d, const std::map<std::string, std::string>& paths,
              bool full, bool markdown = false)
{
    Json notes = Json::array(), atts = Json::array();
    for (auto& c : lib.children(id, jstr(d, "key"))) {
        if (jbool(c, "deleted"))
            continue;
        if (jstr(c, "itemType") == "note") {
            Json n{{"key", jstr(c, "key")}, {"title", noteTitle(jstr(c, "note"))}};
            if (full && !jstr(c, "createdBy").empty())
                n["createdBy"] = jstr(c, "createdBy");
            if (full && markdown) {
                addMarkdown(n, jstr(c, "note"));
            } else if (full) {
                n["html"] = jstr(c, "note");
                n["text"] = htmlToText(jstr(c, "note"));
            }
            notes.push_back(std::move(n));
        } else if (jstr(c, "itemType") == "attachment")
            atts.push_back(attachmentJson(lib, id, c));
    }
    Json j{{"library", libraryName}, {"libraryId", id}, {"notes", notes}, {"attachments", atts}};
    if (full) {
        j["item"] = d;
        if (markdown && jstr(d, "itemType") == "note") {
            j["item"].erase("note");
            addMarkdown(j["item"], jstr(d, "note"));
        }
    } else {
        j["key"] = jstr(d, "key");
        j["itemType"] = jstr(d, "itemType");
        j["title"] = jstr(d, "itemType") == "note" ? noteTitle(jstr(d, "note")) : jstr(d, "title");
        j["date"] = jstr(d, "date");
        j["dateAdded"] = jstr(d, "dateAdded");  // (UTC)
        j["creators"] = d.value("creators", Json::array());
        j["tags"] = d.value("tags", Json::array());
        j["collections"] = d.value("collections", Json::array());
    }
    j["collectionPaths"] = Json::array();
    if (auto in = d.value("collections", Json::array()); in.is_array())
        for (auto& key : in)
            if (auto at = key.is_string() ? paths.find(key.get<std::string>()) : paths.end(); at != paths.end())
                j["collectionPaths"].push_back(at->second);
    return j;
}

int cmdLibraries(Library& lib, Args& args)
{
    Json out = Json::array();
    for (auto& l : lib.libraries()) {
        if (args.flag("--json"))
            out.push_back(Json{{"id", l.id}, {"name", l.name}, {"type", l.type}, {"uid", l.uid}});
        else
            std::cout << l.id << "\t" << l.type << "\t" << l.name << "\t" << l.uid << "\n";
    }
    if (args.flag("--json"))
        std::cout << out.dump(2) << "\n";
    return 0;
}

int cmdCollections(Library& lib, Args& args)
{
    auto only = libraryOption(lib, args);
    auto colls = allCollections(lib, only);
    if (auto words = split(normalize(args.option("--search")), ' '); !words.empty())  // all of them in its path, in any case
        colls.erase(std::remove_if(colls.begin(), colls.end(), [&](const CollectionInfo& c) {
            auto path = normalize(c.path);
            return !std::all_of(words.begin(), words.end(), [&](const std::string& w) { return path.find(trim(w)) != std::string::npos; });
        }), colls.end());
    if (args.flag("--json") || !args.option("--search").empty()) {
        if (!args.flag("--json")) {  // (found: not as the tree)
            for (auto& c : colls)
                std::cout << c.path << "  [" << jstr(c.data, "key") << "] (" << lib.collectionItemKeys(c.library, jstr(c.data, "key")).size() << ")\n";
            return 0;
        }
        Json out = Json::array();
        for (auto& c : colls) {
            auto parent = c.data.value("parentCollection", Json());
            out.push_back(Json{{"library", c.libraryName},
                               {"libraryId", c.library},
                               {"key", jstr(c.data, "key")},
                               {"name", jstr(c.data, "name")},
                               {"path", c.path},
                               {"parent", parent.is_string() ? parent : Json()},
                               {"items", lib.collectionItemKeys(c.library, jstr(c.data, "key")).size()}});
        }
        std::cout << out.dump(2) << "\n";
        return 0;
    }
    std::function<void(int64_t, const std::string&, int)> print = [&](int64_t id, const std::string& parent, int depth) {
        for (auto& c : colls) {
            auto p = c.data.value("parentCollection", Json());
            if (c.library != id || (p.is_string() ? p.get<std::string>() : std::string()) != parent)
                continue;
            auto key = jstr(c.data, "key");
            std::cout << std::string(depth * 2, ' ') << jstr(c.data, "name") << "  [" << key << "] ("
                      << lib.collectionItemKeys(id, key).size() << ")\n";
            print(id, key, depth + 1);
        }
    };
    for (auto& l : lib.libraries())
        if (!only || l.id == *only) {
            std::cout << l.name << "  [library " << l.id << "]\n";
            print(l.id, "", 1);
        }
    return 0;
}

int cmdItems(Library& lib, Args& args)
{
    std::vector<int64_t> ids;
    std::set<std::string> inCollection;
    bool byCollection = !args.option("--collection").empty();
    if (byCollection) {
        auto c = findCollection(lib, args.option("--collection"), libraryOption(lib, args));
        ids.push_back(c.library);
        inCollection = lib.collectionItemKeys(c.library, c.key, true);
    } else if (auto only = libraryOption(lib, args)) {
        ids.push_back(*only);
    } else {
        for (auto& l : lib.libraries())
            ids.push_back(l.id);
    }
    auto search = args.option("--search");
    auto mode = args.option("--mode", "all");
    auto m = mode == "quick" ? SearchMode::TitleCreatorYear : mode == "everything" ? SearchMode::Everything : SearchMode::AllFields;
    bool json = args.flag("--json"), trash = args.flag("--trash"), unfiled = args.flag("--unfiled");
    auto tags = commaList(args.option("--tag"));
    const auto sort = args.option("--sort");
    if (!sort.empty() && sort != "added" && sort != "modified" && sort != "date" && sort != "title")
        throw Error("--sort is added, modified, date (each the latest first) or title");
    struct Listed {
        int64_t library;
        std::string name;
        ItemRow row;
    };
    std::vector<Listed> listedItems;
    Json out = Json::array();
    for (auto id : ids) {
        std::set<std::string> found, tagged, inNone;
        if (!search.empty())
            for (auto& k : lib.search(id, search, m)) {  // it, and the item it is under
                found.insert(k);
                found.insert(lib.topLevelKey(id, k));
            }
        if (!tags.empty())  // an item whose tree has every tag: it, a note or an attachment under it
            for (auto& k : lib.itemKeysWithTags(id, tags)) {
                tagged.insert(k);
                tagged.insert(lib.topLevelKey(id, k));
            }
        if (unfiled)
            inNone = lib.unfiledItemKeys(id);
        auto name = libraryName(lib, id);
        auto rows = lib.itemRows(id);
        std::set<std::string> trashed;
        for (auto& r : rows)
            if (r.trashed)
                trashed.insert(r.key);
        for (auto& r : rows) {
            // the trash: its top-level items, and the notes and attachments put there alone
            bool listed = trash ? r.trashed && (r.parentKey.empty() || !trashed.count(r.parentKey))
                                : r.parentKey.empty() && !r.trashed;
            if (!listed || (!search.empty() && !found.count(r.key)) || (byCollection && !inCollection.count(r.key)) ||
                (!tags.empty() && !tagged.count(r.key)) || (unfiled && !inNone.count(r.key)))
                continue;
            listedItems.push_back({id, name, r});
        }
    }
    if (!sort.empty())  // (across the libraries)
        std::stable_sort(listedItems.begin(), listedItems.end(), [&](const Listed& a, const Listed& b) {
            if (sort == "title")
                return normalize(a.row.title) < normalize(b.row.title);
            return sort == "added" ? a.row.dateAdded > b.row.dateAdded : sort == "modified" ? a.row.dateModified > b.row.dateModified : a.row.date > b.row.date;
        });
    std::map<int64_t, std::map<std::string, std::string>> paths;
    if (json)
        for (auto id : ids)
            paths[id] = collectionPaths(lib, id);
    for (auto& [id, name, r] : listedItems) {
        if (json) {
            if (auto d = lib.item(id, r.key)) {
                out.push_back(itemJson(lib, id, name, *d, paths[id], false));
                if (sort == "modified")
                    out.back()["dateModified"] = jstr(*d, "dateModified");
            }
        } else {
            std::cout << r.key << "  " << (r.year.empty() ? "    " : r.year) << "  " << r.creator << (r.creator.empty() ? "" : " - ") << r.title
                      << (ids.size() > 1 ? "  (" + name + ")" : "") << (sort == "added" ? "  added " + r.dateAdded.substr(0, 10) : std::string()) << "\n";
        }
    }
    if (json)
        std::cout << out.dump(2) << "\n";
    return 0;
}

int cmdShow(Library& lib, Args& args)
{
    auto [id, item] = findItem(lib, args.positional(0), libraryOption(lib, args));
    if (args.flag("--json")) {
        std::cout << itemJson(lib, id, libraryName(lib, id), item, collectionPaths(lib, id), true, args.flag("--markdown")).dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
        return 0;
    }
    std::cout << item.dump(2) << "\n";
    for (auto& c : lib.children(id, jstr(item, "key")))
        std::cout << "child " << jstr(c, "itemType") << " " << jstr(c, "key") << ": "
                  << (jstr(c, "itemType") == "note" ? noteTitle(jstr(c, "note")) : jstr(c, "title")) << "\n";
    return 0;
}

// A link that opens an item, a note, a PDF (at --page) or an annotation in the app, as notes
// have them (ournotes://item/...); --markdown, --html: with the words a note shows for it, after
// a --quote.
int cmdLink(Library& lib, Args& args)
{
    requirePositionals(args, 1);
    if (auto pages = commaList(args.option("--page")); pages.size() > 1) {  // a line for each
        if (args.flag("--quote") || args.flag("--json"))
            throw Error("--quote and --json are for one page");
        for (auto& p : pages) {
            Args one = args;
            one.options["--page"] = p;
            cmdLink(lib, one);
        }
        return 0;
    }
    auto [id, item] = findItem(lib, args.positional(0), libraryOption(lib, args));
    int page = 0;
    std::string label;
    if (auto v = args.option("--page"); !v.empty()) {
        if (schema::isRegularType(jstr(item, "itemType"))) {  // its PDF
            auto best = lib.bestAttachment(id, jstr(item, "key"));
            if (!best)
                throw Error("item " + jstr(item, "key") + " has no PDF");
            item = *best;
        }
        if (jstr(item, "itemType") != "attachment")
            throw Error("--page is for a PDF, or the item it is under");
        try {
            page = std::stoi(v);
        } catch (const std::exception&) {
        }
        if (page < 1)
            throw Error("no page " + v);
        int pages = 0;  // (the page as the PDF calls it, when its file is here)
        try {
            auto file = lib.attachmentFile(id, item);
            std::error_code ec;
            if (!file.empty() && fs::exists(file, ec)) {
                auto doc = pdf::Document::open(file);
                pages = doc->pageCount();
                if (page <= pages)
                    label = doc->pageLabel(page - 1);
            }
        } catch (const std::exception&) {
        }
        if (pages > 0 && page > pages)
            throw Error("no page " + v + ": the PDF has " + std::to_string(pages));
    }
    auto ref = referenceTo(lib, id, jstr(item, "key"), page, label);
    auto quote = args.option("--quote");
    if (args.flag("--json"))
        std::cout << Json{{"url", ref.url},
                          {"text", ref.text},
                          {"markdown", referenceMarkdown(ref, quote)},
                          {"html", referenceHtml(ref, quote)}}
                         .dump(2)
                  << "\n";
    else if (args.flag("--markdown"))
        std::cout << referenceMarkdown(ref, quote) << "\n";
    else if (args.flag("--html"))
        std::cout << referenceHtml(ref, quote) << "\n";
    else
        std::cout << ref.url << "\n";
    return 0;
}

// The PDF of an attachment, or an item's best one.
std::pair<int64_t, Json> pdfOf(Library& lib, const Args& args)
{
    auto [id, item] = findItem(lib, args.positional(0), libraryOption(lib, args));
    if (jstr(item, "itemType") != "attachment") {
        auto best = lib.bestAttachment(id, jstr(item, "key"));
        if (!best)
            throw Error("item " + jstr(item, "key") + " has no PDF");
        item = *best;
    }
    return {id, item};
}

bool isWordChar(char c) { return ascii::isalnum((unsigned char)c) || c == '_'; }

// The <img ...> tags of a note's HTML (with `anyCase`, <IMG too): where each begins, its
// length. Read by hand, as the attributes in them: std::regex recurses through each character
// it repeats over, and an <img> with a data: picture of some 20 KB overflowed the stack.
std::vector<std::pair<size_t, size_t>> imgTags(const std::string& html, bool anyCase)
{
    std::vector<std::pair<size_t, size_t>> out;
    for (size_t at = 0; (at = html.find('<', at)) != std::string::npos; ++at) {
        auto name = std::string_view(html).substr(at + 1, 3);
        if (!(anyCase ? iequals(name, "img") : name == "img") || (at + 4 < html.size() && isWordChar(html[at + 4])))
            continue;
        auto close = html.find('>', at);
        if (close == std::string::npos)
            break;
        out.push_back({at, close + 1 - at});
        at = close;
    }
    return out;
}

// `name="value"` or `name='value'` at `at` in a tag (in any case, spaces about the =, not the
// end of a longer word): its value, and in `end` where it ends.
std::optional<std::string> attributeAt(const std::string& t, size_t at, std::string_view name, size_t& end)
{
    if ((at > 0 && isWordChar(t[at - 1])) || !iequals(std::string_view(t).substr(at, name.size()), name))
        return std::nullopt;
    auto i = t.find_first_not_of(" \t\n\v\f\r", at + name.size());
    if (i == std::string::npos || t[i] != '=' || (i = t.find_first_not_of(" \t\n\v\f\r", i + 1)) == std::string::npos ||
        (t[i] != '"' && t[i] != '\''))
        return std::nullopt;
    auto close = t.find(t[i], i + 1);
    if (close == std::string::npos)
        return std::nullopt;
    end = close + 1;
    return t.substr(i + 1, close - i - 1);
}

int cmdText(Library& lib, Args& args)
{
    auto [id, item] = findItem(lib, args.positional(0), libraryOption(lib, args));
    if (jstr(item, "itemType") == "note" && args.flag("--markdown")) {
        const auto text = noteToMarkdown(jstr(item, "note")).text;
        const auto [from, to] = partOfText(text, args);
        std::cout << text.substr(from, to - from) << "\n";
        if (from > 0 || to < text.size())
            std::cout << "\n(characters " << from << "-" << to << " of the note's " << text.size()
                      << (to < text.size() ? ": it goes on; next_offset: " + std::to_string(to) : ": its end") << ")\n";
        return 0;
    }
    if (jstr(item, "itemType") == "note") {
        // its pictures as where their files are, to be looked at
        auto html = jstr(item, "note");
        std::string shown;
        size_t last = 0;
        for (auto [at, length] : imgTags(html, false)) {
            auto t = html.substr(at, length);
            std::string key;  // its first data-attachment-key="..." of letters and digits
            const std::string attr = "data-attachment-key=\"";
            for (auto k = t.find(attr); k != std::string::npos && key.empty(); k = t.find(attr, k + 1)) {
                auto from = k + attr.size();
                auto end = t.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789", from);
                if (end != std::string::npos && end > from && t[end] == '"')
                    key = t.substr(from, end - from);
            }
            if (key.empty())
                continue;
            auto att = lib.item(id, key);
            auto path = att ? lib.attachmentFile(id, *att) : fs::path();
            shown += html.substr(last, at - last) + "<p>[picture: " + htmlEscape(path.empty() || confined() ? key : pathString(path)) +
                     "]</p>";
            last = at + length;
        }
        std::cout << htmlToText(shown + html.substr(last)) << "\n";
        return 0;
    }
    auto [pid, pdf] = pdfOf(lib, args);
    return printPaper(lib, args, pid, item, pdf);
}

int cmdAnnotations(Library& lib, Args& args)
{
    auto [id, item] = findItem(lib, args.positional(0), libraryOption(lib, args));
    std::vector<Json> pdfs;
    if (jstr(item, "itemType") == "attachment")
        pdfs.push_back(item);
    else
        for (auto& c : lib.children(id, jstr(item, "key"), "attachment"))
            pdfs.push_back(c);
    Json out = Json::array();
    for (auto& pdf : pdfs)
        for (auto& a : lib.annotations(id, jstr(pdf, "key"))) {
            if (args.flag("--json")) {
                Json tags = Json::array();
                for (auto& t : a.value("tags", Json::array()))
                    tags.push_back(jstr(t, "tag"));
                out.push_back(Json{{"key", jstr(a, "key")},
                                   {"attachment", jstr(pdf, "key")},
                                   {"type", jstr(a, "annotationType")},
                                   {"page", jstr(a, "annotationPageLabel")},
                                   {"text", jstr(a, "annotationText")},
                                   {"comment", jstr(a, "annotationComment")},
                                   {"color", jstr(a, "annotationColor")},
                                   {"tags", tags}});
                if (!jstr(a, "createdBy").empty())
                    out.back()["createdBy"] = jstr(a, "createdBy");
                if (auto pos = a.value("annotationPosition", Json::object()); jstr(a, "annotationType") == "text" && pos.is_object() && pos.contains("fontSize"))
                    out.back()["textSize"] = pos["fontSize"];
                if (double width = schema::lineWidthOf(a); schema::hasLine(a) && width != schema::kUsualLineWidth)
                    out.back()["line"] = schema::lineWidthNearest(width).value;
                continue;
            }
            std::cout << "p." << jstr(a, "annotationPageLabel", "?") << "  " << jstr(a, "annotationType") << "  "
                      << jstr(a, "annotationColor");
            if (!jstr(a, "annotationText").empty())
                std::cout << "  \"" << jstr(a, "annotationText") << "\"";
            if (!jstr(a, "annotationComment").empty())
                std::cout << "  -- " << jstr(a, "annotationComment");
            std::cout << "\n";
        }
    if (args.flag("--json"))
        std::cout << out.dump(2) << "\n";
    return 0;
}

int cmdSet(Library& lib, Args& args)
{
    auto [id, item] = findItem(lib, args.positional(0), libraryOption(lib, args));
    auto type = jstr(item, "itemType");
    if (type == "note" || type == "annotation")
        throw Error(type == "note" ? "a note's text is changed with edit-note" : "an annotation is changed with: annotation KEY");
    if (confined() && type == "attachment")
        throw Error(jstr(item, "key") + " is a file, not an item: the user changes that in the app");
    requireEditable(lib, id);
    auto changes = fieldValues(args, 1, type);
    if (changes.empty())
        throw Error("nothing to set: give FIELD=VALUE (e.g. title=\"A new title\")");
    lib.updateItem(id, jstr(item, "key"), [&](Json& d) {
        for (auto& [field, value] : changes) {
            if (value.empty())
                d.erase(field);
            else
                d[field] = value;
        }
    });
    for (auto& [field, value] : changes)
        std::cout << jstr(item, "key") << "  " << field << " = " << value << "\n";
    return 0;
}

int cmdTag(Library& lib, Args& args)
{
    auto add = commaList(args.option("--add")), remove = commaList(args.option("--remove"));
    if (add.empty() && remove.empty())
        throw Error("give --add TAG[,TAG...] and/or --remove TAG[,TAG...]");
    auto only = libraryOption(lib, args);
    std::vector<std::pair<int64_t, std::string>> items;  // all looked at before any is changed
    for (auto& key : keysFrom(args)) {
        auto [id, item] = findItem(lib, key, only);
        requireEditable(lib, id);
        items.push_back({id, key});
    }
    for (auto& [id, key] : items) {
        lib.updateItem(id, key, [&](Json& d) {
            Json tags = Json::array();
            std::set<std::string> have;
            for (auto& t : d.value("tags", Json::array()))
                if (std::find(remove.begin(), remove.end(), jstr(t, "tag")) == remove.end() && have.insert(jstr(t, "tag")).second)
                    tags.push_back(t);
            for (auto& t : add)
                if (have.insert(t).second)
                    tags.push_back(Json{{"tag", t}});
            d["tags"] = tags;
        });
        std::cout << key << "\n";
    }
    return 0;
}

// --- pictures in notes ----------------------------------------------------------------

std::string base64Decode(const std::string& in)
{
    static const std::string digits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int bits = 0, value = 0;
    for (char c : in) {
        if (c == '=' || ascii::isspace((unsigned char)c))
            continue;
        auto d = c == '-' ? 62 : c == '_' ? 63 : digits.find(c);  // (URL-safe too)
        if (d == std::string::npos)
            throw Error("a data: picture that is not base64");
        value = ((value & 0xff) << 6) | (int)d;  // (only the bits not yet out count)
        if ((bits += 6) >= 8) {
            bits -= 8;
            out += (char)((value >> bits) & 0xff);
        }
    }
    return out;
}

// What a note can show, by the file's first bytes: ".png", ".jpg", ".gif", ".svg"; or "".
std::string pictureKind(const std::string& head)
{
    if (head.rfind("\x89PNG", 0) == 0)
        return ".png";
    if (head.rfind("\xff\xd8\xff", 0) == 0)
        return ".jpg";
    if (head.rfind("GIF8", 0) == 0)
        return ".gif";
    if (head.find("<svg") != std::string::npos)
        return ".svg";
    return {};
}

// A folder of its own for files fetched for a moment, gone with it.
struct ScratchFolder {
    fs::path path = fs::temp_directory_path() / ("ournotes-" + randomToken(6));
    ScratchFolder() { fs::create_directories(path); }
    ~ScratchFolder()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

// A picture a note's HTML shows by its file (<img src>, as Markdown's ![what](file) makes):
// a file here, a data: URI, or a picture on the web (fetched into `scratch`); or one stored
// for another note (<img data-attachment-key>, as a note's HTML has it), its file copied as
// the app copies one pasted: a note shows only its own, which go with it (deleted, copied).
struct NotePicture {
    size_t at = 0, length = 0;  // its <img> in the HTML
    fs::path file;
    std::string attrs;  // its width, height and alt, kept
};

std::vector<NotePicture> notePictures(Library& lib, const std::string& html, const fs::path& scratch,
                                      const std::set<std::string>& own)
{
    std::vector<NotePicture> out;
    int n = 0;
    for (auto [at, length] : imgTags(html, true)) {
        auto t = html.substr(at, length);
        std::optional<std::string> source, stored;
        size_t end = 0;
        for (size_t i = 0; i < t.size() && !source; ++i)
            source = attributeAt(t, i, "src", end);
        for (size_t i = 0; i < t.size() && !stored; ++i)
            stored = attributeAt(t, i, "data-attachment-key", end);
        if (stored ? own.count(htmlUnescape(*stored)) > 0 : !source)
            continue;  // the note's own already, or showing nothing
        NotePicture p{at, length, {}, {}};
        for (size_t i = 0; i < t.size(); ++i)
            for (auto attr : {"width", "height", "alt"})
                if (attributeAt(t, i, attr, end)) {
                    p.attrs += " " + t.substr(i, end - i);
                    i = end - 1;
                    break;
                }
        if (stored) {  // another note's
            auto key = htmlUnescape(*stored);
            fs::path file;
            try {
                auto [where, d] = findItem(lib, key, std::nullopt);
                file = lib.attachmentFile(where, d);
            } catch (const Error&) {
            }
            std::error_code ec;
            if (file.empty() || !fs::is_regular_file(file, ec))
                throw Error("the picture " + key + " is not on this computer: a note's pictures are its own, copied from here");
            p.file = file;
            out.push_back(p);
            continue;
        }
        auto src = htmlUnescape(*source);
        auto name = scratch / ("picture-" + std::to_string(++n));
        if (startsWith(src, "data:")) {
            auto comma = src.find(',');
            if (comma == std::string::npos || src.substr(0, comma).find(";base64") == std::string::npos)
                throw Error("a data: picture is given in base64 (data:image/png;base64,...)");
            auto bytes = base64Decode(src.substr(comma + 1));
            auto kind = pictureKind(bytes.substr(0, 512));
            if (kind.empty())
                throw Error("a note shows PNG, JPEG, GIF and SVG pictures: the data: one is none");
            p.file = name.concat(kind);
            writeFileAtomic(p.file, bytes);
        } else if (startsWith(src, "pdf:")) {
            p.file = name.concat(".png");
            int width = pictureOfPage(lib, src.substr(4), p.file);
            if (p.attrs.find(" width=") == std::string::npos && p.attrs.find(" height=") == std::string::npos)
                p.attrs += " width=\"" + std::to_string(width) + "\"";
        } else if (confined()) {
            throw Error("a picture cannot be put in from a file or an address here: give a link to it, its data "
                        "(data:image/png;base64,...), or a place in one of the library's PDFs (pdf:KEY?page=N&area=X0,Y0,X1,Y1)");
        } else if (startsWith(src, "http://") || startsWith(src, "https://")) {
            formats::downloadFile(src, name, false);
            auto kind = pictureKind(readFile(name).substr(0, 512));
            if (kind.empty())
                throw Error(src + " is no PNG, JPEG, GIF or SVG picture");
            p.file = fs::path(name).concat(kind);
            fs::rename(name, p.file);
        } else {
            auto path = u8path(startsWith(src, "file://") ? src.substr(7) : src);
            std::error_code ec;
            if (!fs::is_regular_file(path, ec))
                throw Error("no picture " + src);
            auto type = guessContentType(path);
            if (type != "image/png" && type != "image/jpeg" && type != "image/gif" && type != "image/svg+xml")
                throw Error("a note shows PNG, JPEG, GIF and SVG pictures, not " + src);
            p.file = fs::absolute(path, ec);
        }
        out.push_back(p);
    }
    return out;
}

// The keys of a note's own pictures.
std::set<std::string> ownPictures(Library& lib, int64_t id, const std::string& noteKey)
{
    std::set<std::string> out;
    for (auto& d : lib.children(id, noteKey, "attachment"))
        if (jstr(d, "linkMode") == "embedded_image")
            out.insert(jstr(d, "key"));
    return out;
}

// The pictures stored under the note, as the app keeps pasted ones; the HTML showing them
// by their keys.
std::string storeNotePictures(Library& lib, int64_t id, const std::string& noteKey, const std::string& html,
                              const std::vector<NotePicture>& pictures)
{
    std::string out;
    size_t last = 0;
    for (auto& p : pictures) {
        auto att = lib.importNoteImage(id, p.file, noteKey);
        out += html.substr(last, p.at - last) + "<img data-attachment-key=\"" + jstr(att, "key") + "\"" + p.attrs + ">";
        last = p.at + p.length;
    }
    return out + html.substr(last);
}

// A note's HTML without the <div data-schema-version> around it.
std::string noteBody(std::string h)
{
    if (h.find("<div data-schema-version") == 0) {
        h = h.substr(h.find('>') + 1);
        auto end = h.rfind("</div>");
        if (end != std::string::npos)
            h.resize(end);
    }
    return h;
}

// What became of a note's text, for one who cannot look at it: how many formulas and pictures it has,
// and what the app will not show as it was meant.
// was: how long its text was before (0: it is new)
void checkNote(Library& lib, int64_t id, const std::string& key, const std::string& html, size_t was = 0)
{
    std::cout << referenceMarkdown(referenceTo(lib, id, key)) << "\n";
    int formulas = 0;
    auto problems = formulaProblems(html, &formulas);
    int pictures = 0;
    const auto own = ownPictures(lib, id, key);
    for (auto [at, length] : imgTags(html, true)) {
        auto t = html.substr(at, length);
        std::optional<std::string> stored;
        size_t end = 0;
        for (size_t i = 0; i < t.size() && !stored; ++i)
            stored = attributeAt(t, i, "data-attachment-key", end);
        if (stored && own.count(*stored))
            ++pictures;
        else
            problems.push_back("a picture that is not stored in the note: " + t.substr(0, 120));
    }
    // (a $ in the text that begins no formula: "$ x $", or one not closed)
    const auto text = htmlToText(html);
    std::string outside;
    {
        auto rest = html;
        for (size_t at = 0; (at = rest.find("class=\"math\"", at)) != std::string::npos;) {
            auto from = rest.find('>', at), to = rest.find("</", at);
            if (from == std::string::npos || to == std::string::npos || to < from)
                break;
            rest.erase(from + 1, to - from - 1);
            at = from;
        }
        outside = htmlToText(rest);
    }
    if (std::count(outside.begin(), outside.end(), '$') >= 2)
        problems.push_back("$ signs that are text, not formulas (a formula's $ has no blank inside it: $x$, not $ x $)");
    if (outside.find("\\(") != std::string::npos || outside.find("\\[") != std::string::npos || outside.find("\\begin{") != std::string::npos)
        problems.push_back("LaTeX that is text, not a formula: formulas are written $...$ or $$...$$");
    std::cout << text.size() << " bytes of text" << (was ? " (it had " + std::to_string(was) + ")" : std::string()) << ", " << formulas << (formulas == 1 ? " formula, " : " formulas, ") << pictures
              << (pictures == 1 ? " picture" : " pictures") << (problems.empty() ? "; nothing wrong was found" : "; to be mended:") << "\n";
    for (auto& p : problems)
        std::cout << "- " << p << "\n";
}

// Its formulas counted, and what refers to them set right
std::string settled(Library& lib, int64_t id, const std::string& key, const std::string& html)
{
    auto info = lib.library(id);
    ItemLink self;
    self.library = info ? info->uid : std::string();
    self.key = key;
    return settleNoteFormulas(html, itemLinkUrl(self));
}

int cmdAddNote(Library& lib, Args& args)
{
    auto spec = args.option("--collection");
    std::string parent;
    int64_t id = 0;
    size_t contentAt = 0;
    bool standalone = args.flag("--standalone") || !spec.empty();
    if (!standalone) {  // a child note of an item
        auto [lid, item] = findItem(lib, args.positional(0), libraryOption(lib, args));
        if (!schema::isRegularType(jstr(item, "itemType")))
            throw Error("notes go under a regular item (a paper, a book...), not a " + jstr(item, "itemType"));
        id = lid;
        parent = jstr(item, "key");
        contentAt = 1;
    }
    std::optional<CollectionRef> into;
    if (!spec.empty()) {
        into = findCollection(lib, spec, libraryOption(lib, args));
        id = into->library;
    } else if (standalone) {  // in the library, in no collection
        id = args.libraryId(lib);
    }
    requireEditable(lib, id);
    auto html = asNoteHtml(args, contentFrom(args, contentAt));
    ScratchFolder scratch;
    auto pictures = notePictures(lib, html, scratch.path, {});  // all there before the note is made
    if (trim(htmlToText(html)).empty() && html.find("<img") == std::string::npos)
        throw Error("the note is empty");
    Json data{{"itemType", "note"}, {"note", html}};
    if (!author().empty())
        data["createdBy"] = author();
    if (!parent.empty())
        data["parentItem"] = parent;
    if (into)
        data["collections"] = Json::array({into->key});
    auto key = jstr(lib.createItem(id, data), "key");
    const auto given = html;
    if (!pictures.empty())
        html = storeNotePictures(lib, id, key, html, pictures);
    html = settled(lib, id, key, html);
    if (html != given)
        lib.updateItem(id, key, [&](Json& d) { d["note"] = html; });
    std::cout << key << "\n";
    if (args.flag("--check"))
        checkNote(lib, id, key, html);
    return 0;
}

// "2026-12-24" (or without the dashes) as YYYYMMDD
std::string dayOption(const Args& args, const char* name)
{
    std::string digits;
    for (char c : args.option(name))
        if (ascii::isdigit((unsigned char)c))
            digits += c;
        else if (c != '-')
            digits += "x";
    if (digits.empty())
        return {};
    if (digits.size() != 8 || digits.find('x') != std::string::npos)
        throw Error(std::string(name) + " is a date: YYYY-MM-DD");
    return digits;
}

std::string dayFromNow(int days)
{
    std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    tm.tm_mday += days;
    tm.tm_hour = 12;  // (no day is skipped where the clocks change)
    tm.tm_isdst = -1;
    std::mktime(&tm);
    char out[16];
    std::strftime(out, sizeof out, "%Y%m%d", &tm);
    return out;
}

std::string duration(int64_t seconds)
{
    const int64_t minutes = (seconds + 30) / 60;
    char out[32];
    if (seconds < 60) {
        std::snprintf(out, sizeof out, "   %3llds", (long long)seconds);
        return out;
    }
    std::snprintf(out, sizeof out, "%2lldh %02lldm", (long long)(minutes / 60), (long long)(minutes % 60));
    return out;
}

// What was read when, and how long, as the app counted it (core/reading_log.h)
int cmdReading(Library& lib, Args& args)
{
    requirePositionals(args, 1);
    auto log = readingLogLibrary(lib);  // (none, without a library of one's own: nothing is counted)
    const auto key = args.positional(0);
    // (dates are those where it was read: a day ahead of a server's far away, or a day behind)
    std::string from = dayOption(args, "--from"), to = dayOption(args, "--to");
    if (to.empty())
        to = dayFromNow(1);
    if (from.empty())
        from = !key.empty() && args.option("--days").empty() ? std::string("00000101") : dayFromNow((confined() ? 0 : 1) - (int)numberOption(args, "--days", 7, 1, 36500));
    constexpr int64_t always = std::numeric_limits<int64_t>::max();
    auto paper = [&](const PaperRead& p) {
        auto title = p.latest.title;
        if (auto l = lib.libraryByUid(p.latest.library))
            if (auto item = lib.item(l->id, p.latest.item)) {  // (as it is called now)
                auto now = jstr(*item, "itemType") == "note" ? noteTitle(jstr(*item, "note")) : jstr(*item, "title");
                if (!now.empty())
                    title = now;
            }
        Json j{{"key", p.latest.item}, {"title", title}, {"seconds", p.seconds}, {"sessions", p.sessions}, {"last", epochToIso(p.last)}};
        if (p.notes)  // of these, in its notes; all, where it is a note itself
            j["note_seconds"] = p.notes;
        return j;
    };
    std::vector<ReadingSession> all;
    Json days = Json::array();
    auto kept = log ? readingByDay(lib, *log, from, to) : std::vector<std::pair<std::string, std::vector<ReadingSession>>>();
    for (auto& [day, sessions] : kept) {
        if (!key.empty())
            sessions.erase(std::remove_if(sessions.begin(), sessions.end(), [&](auto& s) { return s.item != key && s.attachment != key; }), sessions.end());
        if (sessions.empty())
            continue;
        Json papers = Json::array(), spans = Json::array();
        for (auto& p : papersRead(sessions, 0, always))
            papers.push_back(paper(p));
        for (auto& s : sessions)
            spans.push_back(Json{{"start", epochToIso(s.start)}, {"end", epochToIso(s.end)}, {"key", s.item}, {"device", s.device}});
        days.push_back(Json{{"date", day.substr(0, 4) + "-" + day.substr(4, 2) + "-" + day.substr(6, 2)},
                            {"seconds", readingSeconds(sessions, 0, always)}, {"papers", papers}, {"sessions", spans}});
        all.insert(all.end(), sessions.begin(), sessions.end());
    }
    const auto total = readingSeconds(all, 0, always);
    auto papers = papersRead(all, 0, always);
    if (args.flag("--json")) {
        Json list = Json::array();
        for (auto& p : papers)
            list.push_back(paper(p));
        std::cout << Json{{"seconds", total}, {"papers", list}, {"days", days}}.dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
        return 0;
    }
    if (all.empty()) {
        std::cout << "nothing read" << (key.empty() ? "" : " of it") << " in that time\n";
        return 0;
    }
    for (auto& d : days) {
        std::cout << jstr(d, "date") << "  " << duration(jint(d, "seconds")) << "\n";
        for (auto& p : d["papers"])
            std::cout << "    " << duration(jint(p, "seconds")) << "  " << jstr(p, "key") << "  " << jstr(p, "title") << "\n";
    }
    std::cout << "in all      " << duration(total) << ", " << papers.size() << (papers.size() == 1 ? " paper" : " papers") << "\n";
    return 0;
}

// --- a note written anew that is not all there: a chat that saw some of it, or wrote "(the rest unchanged)"

constexpr const char* kPartly = "To change some of it give those words as old_text, and what they become as text: all else stays as it is.";

struct LeftOut {
    size_t paragraphs = 0, of = 0;
    double share = 0;         // of the text
    std::string first;        // the first one that is not there
    std::string placeholder;  // what stands in place of text
};

// Only letters and digits, small: a paragraph in bold, or as a heading, is the same one
std::string lettersOf(const std::string& s)
{
    std::string out;
    for (unsigned char c : s)
        if (c >= 0x80 || ascii::isalnum(c))
            out += (char)ascii::tolower(c);
    return out;
}

LeftOut leftOut(const std::string& was, const std::string& now)
{
    constexpr size_t k = 12;  // (bytes: four Chinese characters)
    const auto all = lettersOf(now);
    std::unordered_set<size_t> pieces;
    const std::string_view view(all);
    for (size_t i = 0; i + k <= view.size(); ++i)
        pieces.insert(std::hash<std::string_view>{}(view.substr(i, k)));
    LeftOut out;
    size_t bytes = 0;
    double lost = 0;
    // (much alike in it, as a table's rows: then by the lines themselves, and how much shorter it is)
    std::unordered_set<std::string> lines;
    for (auto& line : split(now, '\n'))
        lines.insert(lettersOf(line));
    size_t gone = 0, goneBytes = 0;
    std::string firstGone;
    for (auto& line : split(was, '\n')) {
        const auto letters = lettersOf(line);
        if (letters.empty())
            continue;
        ++out.of;
        bytes += letters.size();
        if (!lines.count(letters)) {
            ++gone;
            goneBytes += letters.size();
            if (firstGone.empty())
                firstGone = trim(line);
        }
        double there = 0;
        if (letters.size() < k) {
            there = all.find(letters) != std::string::npos;
        } else {
            const std::string_view l(letters);
            size_t found = 0;
            for (size_t i = 0; i + k <= l.size(); ++i)
                found += pieces.count(std::hash<std::string_view>{}(l.substr(i, k)));
            there = double(found) / double(l.size() - k + 1);
        }
        if (there >= 0.4)  // (a word of it changed: it is there)
            continue;
        ++out.paragraphs;
        lost += double(letters.size());
        if (out.first.empty())
            out.first = trim(line);
    }
    out.share = bytes ? lost / double(bytes) : 0;
    if (const double shorter = bytes ? std::min(1 - double(all.size()) / double(bytes), double(goneBytes) / double(bytes)) : 0; shorter > out.share) {
        out.share = shorter;
        out.paragraphs = gone;
        out.first = firstGone;
    }
    static const std::regex instead(
        R"((^|[^a-z])(rest|remaining|remainder|other (parts|sections|paragraphs)|everything else|previous content|existing content).{0,40}(unchanged|the same|as (it )?(was|is|before)|as-is|omitted|stays?|remains?|kept|here|goes here)|\[cut here|)"
        R"((其余|剩下|其他|后面|以下|此处|中间|原文).{0,24}(不变|省略|保持|同上|略|照旧|未改))",
        std::regex::icase);
    for (auto& line : split(now, '\n'))
        if (line.size() <= 200 && std::regex_search(line, instead) && was.find(trim(line)) == std::string::npos) {
            out.placeholder = trim(line);
            break;
        }
    return out;
}

std::string startOf(const std::string& s, size_t most)
{
    if (s.size() <= most)
        return s;
    while (most > 0 && ((unsigned char)s[most] & 0xC0) == 0x80)
        --most;
    return s.substr(0, most) + "...";
}

// Throws where the new text of a note is not to be taken for all of it (anew: what is left out is meant)
void requireWhole(const std::string& was, const std::string& now, bool anew)
{
    const auto before = noteToMarkdown(was).text;
    const auto left = leftOut(before, noteToMarkdown(now).text);
    if (!left.placeholder.empty() && left.share >= 0.01)
        throw Error("nothing was changed: \"" + startOf(left.placeholder, 120) + "\" would stand in the note in place of its text. " + kPartly);
    if (anew || before.size() < 1000 || left.share < 0.25)
        return;
    throw Error("nothing was changed: the new text leaves out " + std::to_string(left.paragraphs) + " of the note's " + std::to_string(left.of) +
                " paragraphs (" + std::to_string((int)std::lround(left.share * 100)) + "% of its " + std::to_string(before.size()) +
                " bytes), the first of them \"" + startOf(left.first, 100) + "\". " + kPartly +
                " Only when the user wants the note written anew, without what it has now: the same with replace_all true.");
}

int cmdEditNote(Library& lib, Args& args)
{
    auto [id, note] = findItem(lib, args.positional(0), libraryOption(lib, args));
    if (jstr(note, "itemType") != "note")
        throw Error(jstr(note, "key") + " is not a note");
    requireEditable(lib, id);
    const auto old = args.option("--old");
    if (args.flag("--old") && args.flag("--append"))
        throw Error("words to replace, or a text to append: not both");
    const auto had = jstr(note, "note");
    std::string html;
    if (args.flag("--old")) {  // words of it by others (or by none)
        const auto was = jstr(note, "note");
        const auto given = contentFrom(args, 1);
        if (args.flag("--html") || (!args.flag("--markdown") && looksLikeHtml(old))) {
            const auto at = old.empty() ? std::string::npos : was.find(old);
            if (at == std::string::npos)
                throw Error("the note's HTML does not have that: give it to the letter, as the note has it");
            if (was.find(old, at + 1) != std::string::npos)
                throw Error("the note's HTML has that more than once: give more of what is around it, so that it is one place");
            html = was.substr(0, at) + given + was.substr(at + old.size());
        } else {
            html = replaceInNote(was, old, given);
        }
    } else {
        html = asNoteHtml(args, contentFrom(args, 1));
    }
    if (trim(htmlToText(html)).empty() && html.find("<img") == std::string::npos)
        throw Error("the text is empty: the note is left as it was (to delete it: delete " + jstr(note, "key") +
                    " --yes)");
    if (args.flag("--careful") && !args.flag("--append"))
        requireWhole(had, html, args.flag("--old") || args.flag("--anew"));
    ScratchFolder scratch;
    auto pictures = notePictures(lib, html, scratch.path, ownPictures(lib, id, jstr(note, "key")));
    html = storeNotePictures(lib, id, jstr(note, "key"), html, pictures);
    if (args.flag("--append"))
        html = "<div data-schema-version=\"9\">" + noteBody(jstr(note, "note")) + noteBody(html) + "</div>";
    html = settled(lib, id, jstr(note, "key"), html);
    lib.updateItem(id, jstr(note, "key"), [&](Json& d) { d["note"] = html; });
    std::cout << jstr(note, "key") << "\n";
    if (args.flag("--check"))
        checkNote(lib, id, jstr(note, "key"), html, had.empty() ? 0 : htmlToText(had).size());
    return 0;
}

int cmdNumberFormulas(Library& lib, Args& args)
{
    auto [id, note] = findItem(lib, args.positional(0), libraryOption(lib, args));
    const auto key = jstr(note, "key");
    if (jstr(note, "itemType") != "note")
        throw Error(key + " is not a note");
    requireEditable(lib, id);
    const bool on = !args.flag("--off");
    int changed = 0;
    const auto html = settled(lib, id, key, numberNoteFormulas(jstr(note, "note"), on, &changed));
    if (html != jstr(note, "note"))
        lib.updateItem(id, key, [&](Json& d) { d["note"] = html; });
    std::cout << key << "\n" << changed << (changed == 1 ? " formula" : " formulas") << (on ? " got a number" : " lost the number") << "\n";
    return 0;
}

int cmdAddImage(Library& lib, Args& args)
{
    auto [id, note] = findItem(lib, args.positional(0), libraryOption(lib, args));
    if (jstr(note, "itemType") != "note")
        throw Error(jstr(note, "key") + " is not a note: pictures go into notes (a file under an item: attach)");
    if (args.positionals.size() < 2)
        throw Error("give the pictures: files, web addresses or data: URIs");
    requireEditable(lib, id);
    int width = (int)numberOption(args, "--width", 0, 1, 10000);
    int height = (int)numberOption(args, "--height", 0, 1, 10000);
    bool row = args.flag("--row");  // side by side, as high as each other (as in the app)
    std::string html;
    for (size_t i = 1; i < args.positionals.size(); ++i) {
        auto img = "<img src=\"" + htmlEscape(args.positionals[i]) + "\"" +
                   (width ? " width=\"" + std::to_string(width) + "\"" : std::string()) +
                   (height ? " height=\"" + std::to_string(height) + "\"" : std::string()) + ">";
        html += row ? img : "<p>" + img + "</p>";
    }
    if (row)
        html = "<p>" + html + "</p>";
    if (auto caption = trim(args.option("--caption")); !caption.empty())  // under them
        html += "<p class=\"caption\">" + htmlEscape(caption) + "</p>";
    ScratchFolder scratch;
    auto pictures = notePictures(lib, html, scratch.path, ownPictures(lib, id, jstr(note, "key")));
    html = storeNotePictures(lib, id, jstr(note, "key"), html, pictures);
    lib.updateItem(id, jstr(note, "key"), [&](Json& d) {
        d["note"] = "<div data-schema-version=\"9\">" + noteBody(jstr(d, "note")) + html + "</div>";
    });
    std::cout << jstr(note, "key") << "\n";
    return 0;
}

int cmdNewCollection(Library& lib, Args& args)
{
    auto name = trim(args.positional(0));
    if (name.empty())
        throw Error("a collection needs a name");
    int64_t id = 0;
    std::string parent;
    if (auto p = args.option("--parent"); !p.empty()) {
        auto c = findCollection(lib, p, libraryOption(lib, args));
        id = c.library;
        parent = c.key;
    } else {
        id = args.libraryId(lib);
    }
    requireEditable(lib, id);
    std::cout << jstr(lib.createCollection(id, name, parent), "key") << "\n";
    return 0;
}

int fileOrUnfile(Library& lib, Args& args, bool file)
{
    if (args.option("--collection").empty())
        throw Error("say which collection with --collection");
    auto c = findCollection(lib, args.option("--collection"), libraryOption(lib, args));
    requireEditable(lib, c.library);
    std::vector<std::string> keys;
    for (auto& key : keysFrom(args)) {
        auto [id, item] = findItem(lib, key, c.library);
        if (!jstr(item, "parentItem").empty())
            throw Error(key + " is under another item: it goes with it");
        keys.push_back(key);
    }
    if (file)
        lib.addToCollection(c.library, c.key, keys);
    else
        lib.removeFromCollection(c.library, c.key, keys);
    for (auto& k : keys)
        std::cout << k << "\n";
    return 0;
}

// This program's own file.
fs::path executablePath()
{
#if defined(_WIN32)
    std::wstring buf(32768, L'\0');
    buf.resize(GetModuleFileNameW(nullptr, buf.data(), (DWORD)buf.size()));
    return fs::path(buf);
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buf(size, '\0');
    if (_NSGetExecutablePath(buf.data(), &size) != 0)
        return {};
    std::error_code ec;
    auto path = fs::canonical(buf.c_str(), ec);
    return ec ? fs::path(buf.c_str()) : path;
#else
    std::error_code ec;
    auto path = fs::read_symlink("/proc/self/exe", ec);
    return ec ? fs::path() : path;
#endif
}

// Where this installation keeps its programs, this guide, the library and the settings.
std::string whereText(Library& lib, Config& config)
{
    auto exe = executablePath();
    auto bin = exe.parent_path();
#if defined(__APPLE__)
    auto guide = bin.parent_path() / "Resources" / "AGENTS.md";  // OurNotes.app/Contents/
#else
    auto guide = bin.parent_path() / "AGENTS.md";
#endif
#if defined(_WIN32)
    auto app = bin / "ournotes.exe";
#else
    auto app = bin / "ournotes";
#endif
    std::error_code ec;
    auto show = [&](const fs::path& p) { return fs::exists(p, ec) ? pathString(p) : pathString(p) + "  (not there)"; };
    std::string out = "OurNotes " OURNOTES_VERSION "\n";
    out += "ournotes-cli:  " + pathString(exe) + "\n";
    out += "the app:       " + show(app) + "\n";
    out += "this guide:    " + show(guide) + "\n";
    out += "data folder:   " + pathString(lib.dataDir()) + "  (the library: ournotes.sqlite; files in storage/)\n";
    out += "settings:      " + pathString(config.path()) + "\n";
    if (auto t = config.activeTarget())
        out += "sync:          " + t->name + ", " + (t->kind == "local" ? "a folder, " + t->path : "a server, " + t->url) + "\n";
    else
        out += "sync:          none set up (the library stays on this computer)\n";
    std::string names;
    for (auto& l : lib.libraries())
        names += (names.empty() ? "" : ", ") + l.name;
    out += "libraries:     " + names + "\n";
    return out;
}

int trashOrRestore(Library& lib, Args& args, bool trash)
{
    auto only = libraryOption(lib, args);
    std::vector<std::pair<int64_t, std::string>> items;  // all looked at before any is changed
    for (auto& key : keysFrom(args)) {
        auto [id, item] = findItem(lib, key, only);
        if (jstr(item, "itemType") == "annotation")
            throw Error(key + " is an annotation: it goes with delete KEY --yes, as in the app");
        requireEditable(lib, id);
        items.push_back({id, key});
    }
    for (auto& [id, key] : items) {
        lib.trashItems(id, {key}, trash);
        std::cout << key << "\n";
    }
    return 0;
}

} // namespace

std::optional<int64_t> libraryOption(Library& lib, const Args& args)
{
    auto v = args.option("--library");
    if (v.empty())
        return std::nullopt;
    return findLibrary(lib, v);
}

std::pair<int64_t, Json> findItem(Library& lib, const std::string& key, std::optional<int64_t> only)
{
    if (key.empty())
        throw Error("an item key is needed");
    std::vector<std::pair<int64_t, Json>> found;
    for (auto& l : lib.libraries())
        if (!only || l.id == *only)
            if (auto d = lib.item(l.id, key))
                found.push_back({l.id, *d});
    if (found.empty())
        throw Error("no item " + key + " (see: ournotes-cli items)");
    if (found.size() > 1)
        throw Error("item " + key + " is in several libraries: say which with --library");
    return found[0];
}

std::vector<std::string> keysFrom(const Args& args, size_t from)
{
    std::vector<std::string> keys(args.positionals.begin() + std::min(from, args.positionals.size()),
                                  args.positionals.end());
    if (keys.empty())
        throw Error("no item keys given");
    return keys;
}

std::string contentFrom(const Args& args, size_t at)
{
    // given, even empty (as "$TEXT" is with TEXT unset): as it is; "-" or none: standard input
    if (at < args.positionals.size() && args.positionals[at] != "-")
        return args.positionals[at];
    return std::string(std::istreambuf_iterator<char>(std::cin), std::istreambuf_iterator<char>());
}

std::string libraryName(Library& lib, int64_t id)
{
    auto l = lib.library(id);
    return l ? l->name : std::string();
}

std::vector<std::string> commaList(const std::string& s)
{
    std::vector<std::string> out;
    for (auto& t : split(s, ','))
        if (!trim(t).empty())
            out.push_back(trim(t));
    return out;
}

std::vector<std::pair<std::string, std::string>> fieldValues(const Args& args, size_t from, const std::string& itemType)
{
    std::vector<std::pair<std::string, std::string>> out;
    for (size_t i = from; i < args.positionals.size(); ++i) {
        auto& a = args.positionals[i];
        auto eq = a.find('=');
        if (eq == std::string::npos || eq == 0)
            throw Error("expected FIELD=VALUE, got \"" + a + "\"");
        auto field = a.substr(0, eq);
        if (!schema::hasField(itemType, field)) {
            std::string valid;
            for (auto& f : schema::fieldsFor(itemType))
                valid += (valid.empty() ? "" : ", ") + f;
            throw Error("a " + itemType + " has no field \"" + field + "\"; it has: " + valid +
                        (field == "creators"   ? " (authors are changed with: creators KEY)"
                         : field == "itemType" ? " (the type is changed with: set-type KEY TYPE)"
                                               : ""));
        }
        out.push_back({field, a.substr(eq + 1)});
    }
    return out;
}

double numberOption(const Args& args, const std::string& name, double def, double min, double max)
{
    auto v = args.option(name);
    if (v.empty())
        return def;
    double n = 0;
    try {
        size_t used = 0;
        n = std::stod(v, &used);
        if (used != v.size())
            throw Error("");
    } catch (const std::exception&) {
        n = min - 1;
    }
    if (!(n >= min && n <= max)) {
        auto text = [](double x) { return x == std::floor(x) ? std::to_string((long long)x) : std::to_string(x); };
        throw Error(name + " is a number from " + text(min) + " to " + text(max));
    }
    return n;
}

void requirePositionals(const Args& args, size_t most)
{
    if (args.positionals.size() > most)
        throw Error("what is \"" + args.positionals[most] + "\" for? (see: ournotes-cli help)");
}

static bool g_confined = false;
bool confined() { return g_confined; }
void setConfined(bool on) { g_confined = on; }

static std::string g_author;
const std::string& author() { return g_author; }
void setAuthor(std::string name) { g_author = std::move(name); }

void requireFile(Library& lib, int64_t id, const Json& att)
{
    if (lib.attachmentFileExists(id, att))
        return;
    if (confined())
        throw Error(jstr(att, "linkMode") == "linked_file" ? "the PDF is a link to a file on one of the user's computers, not in the library"
                                                           : "the PDF's file is not on the server (not uploaded yet, or never was)");
    if (jstr(att, "linkMode") == "linked_file")
        throw Error("the file " + jstr(att, "key") + " links to is not at " + pathString(lib.attachmentFile(id, att)));
    throw Error("the file of " + jstr(att, "key") + " is not on this computer (not downloaded)");
}

void requireEditable(Library& lib, int64_t id)
{
    auto l = lib.library(id);
    if (l && !l->editable)
        throw Error("the library \"" + l->name + "\" can only be read here");
}

void requireYes(const Args& args, const std::string& what)
{
    if (!args.flag("--yes"))
        throw Error(what + ". It cannot be undone: add --yes to do it");
}

int64_t findLibrary(Library& lib, const std::string& spec)
{
    auto libs = lib.libraries();
    bool numeric = !spec.empty() && std::all_of(spec.begin(), spec.end(), [](char c) { return ascii::isdigit((unsigned char)c); });
    for (auto& l : libs)
        if ((numeric && std::to_string(l.id) == spec) || l.name == spec)
            return l.id;
    std::vector<int64_t> loose;
    for (auto& l : libs)
        if (lower(l.name) == lower(spec))
            loose.push_back(l.id);
    if (loose.size() == 1)
        return loose[0];
    std::string names;
    for (auto& l : libs)
        names += (names.empty() ? "" : ", ") + l.name;
    throw Error("no library \"" + spec + "\"; there are: " + names);
}

int64_t findItemLibrary(Library& lib, const std::string& key) { return findItem(lib, key, std::nullopt).first; }

CollectionRef findCollection(Library& lib, const std::string& spec, std::optional<int64_t> inLibrary)
{
    if (spec.empty())
        throw Error("no collection given");
    auto colls = allCollections(lib, inLibrary);
    auto pick = [&](const std::function<bool(const CollectionInfo&)>& match) {
        std::vector<CollectionInfo> found;
        for (auto& c : colls)
            if (match(c))
                found.push_back(c);
        return found;
    };
    // its key; its path; the library's name and its path; then the same in any case
    auto found = pick([&](auto& c) { return jstr(c.data, "key") == spec; });
    if (found.empty())
        found = pick([&](auto& c) { return c.path == spec || c.libraryName + "/" + c.path == spec; });
    if (found.empty())
        found = pick([&](auto& c) {
            return lower(c.path) == lower(spec) || lower(c.libraryName + "/" + c.path) == lower(spec);
        });
    if (found.size() == 1)
        return {found[0].library, jstr(found[0].data, "key")};
    if (found.empty())
        throw Error("no collection \"" + spec + "\" (see: ournotes-cli collections)");
    std::string which;
    for (auto& c : found)
        which += "\n  " + c.libraryName + "/" + c.path + "  [" + jstr(c.data, "key") + "]";
    throw Error("\"" + spec + "\" could be any of these; give its key, or the library's name first:" + which);
}

void registerAllCommands(CommandMap& commands, Config& config)
{
    registerAgentCommands(commands, config);
    registerExtraCommands(commands, config);
    registerEditCommands(commands, config);
    registerAnnotationCommands(commands, config);
    registerPaperCommands(commands);
    registerMcpCommand(commands);
}

void registerAgentCommands(CommandMap& commands, Config& config)
{
    commands["guide"] = [&config](Library& lib, Args&) {
        std::cout << kAgentGuide << "\n## This installation (`ournotes-cli where`)\n\n```text\n"
                  << whereText(lib, config) << "```\n";
        return 0;
    };
    commands["where"] = [&config](Library& lib, Args&) {
        std::cout << whereText(lib, config);
        return 0;
    };
    commands["libraries"] = cmdLibraries;
    commands["collections"] = cmdCollections;
    commands["items"] = cmdItems;
    commands["show"] = cmdShow;
    commands["link"] = cmdLink;
    commands["text"] = cmdText;
    commands["annotations"] = cmdAnnotations;
    commands["set"] = cmdSet;
    commands["reading"] = cmdReading;
    commands["tag"] = cmdTag;
    commands["add-note"] = cmdAddNote;
    commands["edit-note"] = cmdEditNote;
    commands["number-formulas"] = cmdNumberFormulas;
    commands["add-image"] = cmdAddImage;
    commands["new-collection"] = cmdNewCollection;
    commands["file"] = [](Library& lib, Args& args) { return fileOrUnfile(lib, args, true); };
    commands["unfile"] = [](Library& lib, Args& args) { return fileOrUnfile(lib, args, false); };
    commands["trash"] = [](Library& lib, Args& args) { return trashOrRestore(lib, args, true); };
    commands["restore"] = [](Library& lib, Args& args) { return trashOrRestore(lib, args, false); };
}
