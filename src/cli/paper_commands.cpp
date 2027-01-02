#include "cli/paper.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <regex>
#include <set>

#include "core/ascii.h"
#include "core/fulltext.h"
#include "core/hash.h"
#include "core/links.h"
#include "core/note_markdown.h"
#include "core/passages.h"
#include "core/schema.h"
#include "formats/latex_source.h"
#include "formats/metadata.h"
#include "pdf/document.h"
#include "pdf/paper.h"

using namespace on;

namespace {

constexpr int kOutlineForm = 2;  // counted up when outlines are read otherwise: those kept are made anew

fs::path papersDir(Library& lib) { return lib.dataDir() / "papers"; }

bool isHere(Library& lib, int64_t id, const Json& pdf)
{
    std::error_code ec;
    auto file = lib.attachmentFile(id, pdf);
    return !file.empty() && fs::is_regular_file(file, ec);
}

// Which file it is, whether it is here or on the server only
std::string contentOf(Library& lib, int64_t id, const Json& pdf)
{
    if (isHere(lib, id, pdf))
        return lib.fileMd5(id, jstr(pdf, "key"), lib.attachmentFile(id, pdf));
    return jstr(pdf, "md5");
}

fs::path outlineFile(Library& lib, const std::string& md5)
{
    return papersDir(lib) / u8path("outline-" + md5 + ".json");
}

std::string rounded(double v)
{
    char s[32];
    std::snprintf(s, sizeof s, "%g", std::round(v));
    return s;
}

Json outlineJson(pdf::Document& doc)
{
    auto o = pdf::paperOutline(doc);
    Json sections = Json::array(), figures = Json::array(), references = Json::array();
    for (auto& s : o.sections)
        sections.push_back(Json{{"number", s.number}, {"title", s.title}, {"level", s.level}, {"page", s.page + 1}, {"line", s.line}});
    for (auto& f : o.figures) {
        Json j{{"name", f.name}, {"caption", f.caption}, {"page", f.page + 1}};
        if (!f.area.isEmpty())
            j["area"] = Json::array({std::floor(f.area.x0), std::floor(f.area.y0), std::ceil(f.area.x1), std::ceil(f.area.y1)});
        figures.push_back(std::move(j));
    }
    for (auto& r : pdf::referenceSections(doc))
        references.push_back(Json::array({r.page + 1, r.line, r.endPage + 1, r.endLine}));
    return Json{{"form", kOutlineForm}, {"pages", doc.pageCount()}, {"sections", sections}, {"figures", figures}, {"references", references}};
}

std::optional<Json> keptOutline(Library& lib, const std::string& md5)
{
    if (md5.empty())
        return std::nullopt;
    std::error_code ec;
    auto file = outlineFile(lib, md5);
    if (!fs::is_regular_file(file, ec))
        return std::nullopt;
    auto j = Json::parse(readFile(file), nullptr, false);
    return j.is_object() && jint(j, "form") == kOutlineForm ? std::make_optional(j) : std::nullopt;
}

// A paper as it is read here: each page's text (its lines as PageText has them), and its outline
struct Paper {
    int64_t library = 0;
    Json pdf;
    std::string md5;
    std::vector<std::string> pages;
    Json outline;
};

std::vector<std::string> pagesOfText(const std::string& text)
{
    std::vector<std::string> out;
    for (size_t at = 0;;) {
        auto end = text.find("\n\f\n", at);
        if (end == std::string::npos)
            break;
        out.push_back(text.substr(at, end - at));
        at = end + 3;
    }
    return out;
}

Paper openPaper(Library& lib, int64_t id, const Json& pdf, bool withOutline)
{
    Paper p;
    p.library = id;
    p.pdf = pdf;
    p.md5 = contentOf(lib, id, pdf);
    auto key = jstr(pdf, "key");
    if (!p.md5.empty() && lib.fulltext().isIndexed(id, key, p.md5))
        p.pages = pagesOfText(lib.fulltext().text(id, key));
    if (auto o = keptOutline(lib, p.md5))
        p.outline = *o;
    if (p.pages.empty() || (withOutline && p.outline.is_null())) {
        requireFile(lib, id, pdf);
        readPaper(lib, id, pdf);
        auto doc = pdf::Document::open(lib.attachmentFile(id, pdf));
        if (p.pages.empty())
            for (int i = 0; i < doc->pageCount(); ++i) {
                try {
                    p.pages.push_back(doc->pageText(i));
                } catch (const std::exception&) {
                    p.pages.emplace_back();
                }
            }
        if (withOutline && p.outline.is_null()) {
            auto o = keptOutline(lib, p.md5);
            p.outline = o ? *o : outlineJson(*doc);
        }
    }
    return p;
}

std::pair<int64_t, Json> pdfUnder(Library& lib, int64_t id, const Json& item)
{
    if (jstr(item, "itemType") == "attachment")
        return {id, item};
    auto best = lib.bestAttachment(id, jstr(item, "key"));
    if (!best)
        throw Error("item " + jstr(item, "key") + " has no PDF");
    return {id, *best};
}

// --- sections -------------------------------------------------------------------------------------

std::vector<formats::LatexSection> sectionsOf(const Json& outline)
{
    std::vector<formats::LatexSection> out;
    for (auto& s : outline["sections"])
        out.push_back({jstr(s, "number"), jstr(s, "title"), (int)jint(s, "level"), 0, 0});
    return out;
}

std::string sectionName(const std::string& number, const std::string& title) { return number.empty() ? title : number + " " + title; }

std::string sectionNames(const std::vector<formats::LatexSection>& sections)
{
    std::string out;
    for (auto& s : sections)
        if (s.level == 1)
            out += (out.empty() ? "" : "; ") + sectionName(s.number, s.title);
    return out;
}

// From a page's line to before another's; pages and lines from 0
struct Range {
    int page = 0, line = 0, endPage = 0, endLine = 0;
};

Range rangeOf(const Json& outline, size_t n)
{
    auto& all = outline["sections"];
    Range r{(int)jint(all[n], "page") - 1, (int)jint(all[n], "line"), (int)jint(outline, "pages"), 0};
    for (size_t k = n + 1; k < all.size(); ++k)
        if (jint(all[k], "level") <= jint(all[n], "level")) {
            r.endPage = (int)jint(all[k], "page") - 1;
            r.endLine = (int)jint(all[k], "line");
            break;
        }
    return r;
}

std::vector<std::string> linesOf(const std::string& page) { return split(page, '\n', false); }

// The text from one place to another, "[page N]" before each page's; without the lists of references,
// where that is asked for, and said there
std::string textBetween(const Paper& p, const Range& r, bool withoutReferences, size_t most, int* stoppedAt)
{
    std::string out;
    if (stoppedAt)
        *stoppedAt = -1;
    for (int n = r.page; n < (int)p.pages.size() && (n < r.endPage || (n == r.endPage && r.endLine > 0)); ++n) {
        auto lines = linesOf(p.pages[(size_t)n]);
        const int from = n == r.page ? r.line : 0, to = n == r.endPage ? std::min(r.endLine, (int)lines.size()) : (int)lines.size();
        std::string page;
        bool left = false;
        for (int l = from; l < to; ++l) {
            bool reference = false;
            if (withoutReferences)
                for (auto& x : p.outline["references"]) {
                    const int fp = x[0].get<int>() - 1, fl = x[1].get<int>(), tp = x[2].get<int>() - 1, tl = x[3].get<int>();
                    if ((n > fp || (n == fp && l >= fl)) && (n < tp || (n == tp && l < tl))) {
                        reference = true;
                        if (n == fp && l == fl) {
                            const int lastPage = tl > 0 ? tp + 1 : tp;
                            page += "[the list of references, " +
                                    (lastPage > fp + 1 ? "pages " + std::to_string(fp + 1) + "-" + std::to_string(lastPage) : "page " + std::to_string(fp + 1)) +
                                    ", is left out]\n";
                        }
                    }
                }
            left = left || reference;
            if (!reference)
                page += lines[(size_t)l] + "\n";
        }
        if (left && trim(page).empty())  // (all of it is references)
            continue;
        page = "[page " + std::to_string(n + 1) + "]\n" + page;
        if (most && n > r.page && out.size() + page.size() > most) {
            if (stoppedAt)
                *stoppedAt = n;
            break;
        }
        out += page;
    }
    return out;
}

// --- LaTeX ----------------------------------------------------------------------------------------

std::string lettersOnly(const std::string& s)
{
    std::string out;
    for (char c : normalize(s))
        if (ascii::isalnum((unsigned char)c) || ((unsigned char)c & 0x80))
            out += c;
    return out;
}

// On which pages the sections of the LaTeX are in the PDF: by their titles in its outline, or else as a
// line of its text; 0: not found
std::vector<int> pagesOfSections(const std::vector<formats::LatexSection>& sections, const Paper& paper)
{
    const auto& outline = paper.outline;
    std::vector<std::vector<std::string>> lines;  // of each page, as letters
    for (auto& page : paper.pages) {
        lines.emplace_back();
        for (auto& line : linesOf(page))
            if (line.size() < 200)
                lines.back().push_back(lettersOnly(line));
    }
    auto inText = [&](const std::string& title, size_t from) {
        for (size_t p = from; p < lines.size() && title.size() >= 4; ++p)
            for (size_t l = 0; l < lines[p].size(); ++l) {
                auto& line = lines[p][l];
                // (its number before it; a long one goes on in the next line)
                if (line.size() >= title.size() ? line.size() <= title.size() + 4 && endsWith(line, title)
                                                : line.size() >= 16 && l + 1 < lines[p].size() && endsWith(line + lines[p][l + 1], title) &&
                                                      line.size() + lines[p][l + 1].size() <= title.size() + 4)
                    return (int)p + 1;
            }
        return 0;
    };
    std::vector<int> out;
    int last = 1;
    for (auto& s : sections) {
        const auto title = lettersOnly(s.title);
        int page = 0;
        for (auto& o : outline["sections"]) {
            const auto other = lettersOnly(jstr(o, "title"));
            const int at = (int)jint(o, "page");
            if (at >= last && !title.empty() && (other == title || (title.size() > 12 && other.size() > 12 && (startsWith(title, other) || startsWith(other, title))))) {
                page = at;
                break;
            }
        }
        if (!page)
            page = inText(title, (size_t)last - 1);
        if (page)
            last = page;
        out.push_back(page);
    }
    return out;
}

int printLatex(Library& lib, Args& args, int64_t id, const Json& item, const Json& pdf)
{
    const auto spec = trim(args.option("--section"));
    std::string why;
    formats::LatexPaper paper;
    std::string arxiv = arxivIdOf(lib, id, item);
    if (arxiv.empty()) {
        why = "the item has no arXiv ID";
    } else {
        try {
            paper = formats::readLatex(formats::arxivSource(arxiv, arxivCache(lib)));
            if (paper.sections.empty() && paper.body.size() < 2000)
                why = "arXiv has no LaTeX of it that can be read";
        } catch (const Error& e) {
            why = e.what();
        }
    }
    if (!why.empty()) {  // the PDF's text instead, and that is said
        std::cout << "(no LaTeX: " << why << ". This is the PDF's text" << (spec.empty() ? "'s outline; read its sections with section" : "") << ".)\n";
        args.options.erase("--source");
        if (spec.empty())
            args.options["--outline"] = "1";
        return printPaper(lib, args, id, item, pdf);
    }
    std::vector<int> pages(paper.sections.size(), 0);
    try {
        pages = pagesOfSections(paper.sections, openPaper(lib, id, pdf, true));
    } catch (const std::exception&) {  // (the PDF is not here: without its pages)
    }
    auto pageOf = [&](size_t n) { return pages[n] ? "p. " + std::to_string(pages[n]) : std::string(); };
    if (spec.empty()) {
        std::cout << "LaTeX of arXiv " << arxiv << ": say which section to read (its number or title), or all.\n";
        for (size_t n = 0; n < paper.sections.size(); ++n) {
            auto& s = paper.sections[n];
            std::cout << std::string((size_t)std::max(0, s.level - 1) * 2, ' ') << sectionName(s.number, s.title) << "  (" << pageOf(n) << (pages[n] ? ", " : "")
                      << s.to - s.from << " characters)\n";
        }
        return 0;
    }
    std::string text, about = "arXiv " + arxiv;
    if (lettersOnly(spec) == "all") {
        text = paper.body;
    } else {
        const int n = formats::findSection(paper.sections, spec);
        if (n < 0)
            throw Error("no section \"" + spec + "\" in its LaTeX. It has: " + sectionNames(paper.sections));
        auto& s = paper.sections[(size_t)n];
        text = paper.body.substr(s.from, s.to - s.from);
        about += ", section " + sectionName(s.number, s.title);
        std::string inside;
        for (size_t k = (size_t)n; k < paper.sections.size() && paper.sections[k].from < s.to; ++k)
            if (pages[k])
                inside += (inside.empty() ? "" : ", ") + (k == (size_t)n ? std::string() : (paper.sections[k].number.empty() ? "\"" + paper.sections[k].title + "\"" : paper.sections[k].number) + " ") +
                          pageOf(k);
        if (!inside.empty())
            about += " (in the PDF: " + inside + ")";
    }
    const auto [from, to] = partOfText(text, args);
    const auto shown = text.substr(from, to - from);
    std::cout << "% " << about << "\n";
    if (to < text.size())
        std::cout << "% characters " << from << "-" << to << " of " << text.size() << "; next_offset: " << to << "\n";
    if (auto macros = formats::macrosFor(paper, shown); !macros.empty())
        std::cout << "% the paper's own commands used here:\n" << macros;
    std::cout << "\n" << shown << "\n";
    return 0;
}

} // namespace

// From --offset on, --most bytes at most, in whole paragraphs where there are such
std::pair<size_t, size_t> partOfText(const std::string& text, Args& args)
{
    const auto most = (size_t)numberOption(args, "--most", 0, 1000, 1e9);
    auto from = std::min((size_t)numberOption(args, "--offset", 0, 0, 1e9), text.size());
    while (from > 0 && from < text.size() && ((unsigned char)text[from] & 0xC0) == 0x80)
        --from;
    size_t to = text.size();
    if (most && to - from > most) {
        to = text.rfind("\n\n", from + most);
        if (to == std::string::npos || to <= from)
            to = text.rfind('\n', from + most);
        if (to == std::string::npos || to <= from)
            to = from + most;
        while (to > from && ((unsigned char)text[to] & 0xC0) == 0x80)
            --to;
    }
    return {from, to};
}

namespace {

// --- the commands ----------------------------------------------------------------------------------

std::string shortened(const std::string& s, size_t most)
{
    if (s.size() <= most)
        return s;
    size_t n = most;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80)
        --n;
    if (auto blank = s.rfind(' ', n); blank != std::string::npos && blank > n * 3 / 4)
        n = blank;
    return s.substr(0, n) + "...";
}

void printOutline(const Json& o, size_t caption)
{
    std::cout << jint(o, "pages") << " pages\n";
    if (o["sections"].empty())
        std::cout << "(no sections found in it)\n";
    for (auto& s : o["sections"])
        std::cout << std::string((size_t)std::max<int64_t>(0, jint(s, "level") - 1) * 2, ' ') << sectionName(jstr(s, "number"), jstr(s, "title")) << "  p. " << jint(s, "page") << "\n";
    if (!o["figures"].empty())
        std::cout << "\nFigures and tables: page, area\n";
    for (auto& f : o["figures"]) {
        std::cout << jstr(f, "name") << "  p. " << jint(f, "page");
        if (f.contains("area")) {
            std::cout << ", ";
            for (size_t k = 0; k < 4; ++k)
                std::cout << (k ? "," : "") << rounded(f["area"][k].get<double>());
        }
        auto words = jstr(f, "caption");
        std::cout << (words.empty() ? "" : ": " + shortened(words, caption)) << "\n";
    }
}

int cmdOutline(Library& lib, Args& args)
{
    requirePositionals(args, 1);
    auto [id, item] = findItem(lib, args.positional(0), libraryOption(lib, args));
    auto [pid, pdf] = pdfUnder(lib, id, item);
    auto md5 = contentOf(lib, pid, pdf);
    auto o = keptOutline(lib, md5);
    if (!o)
        o = openPaper(lib, pid, pdf, true).outline;
    if (args.flag("--json")) {
        for (auto& s : (*o)["sections"])
            s.erase("line");
        std::cout << Json{{"pages", (*o)["pages"]}, {"sections", (*o)["sections"]}, {"figures", (*o)["figures"]}}.dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
    } else {
        printOutline(*o, args.flag("--whole-captions") ? std::string::npos : 160);
    }
    return 0;
}

// "The Paper (Smith, 2025)"
std::string nameOf(const Json& item)
{
    if (jstr(item, "itemType") == "note")
        return noteTitle(jstr(item, "note"));
    auto by = creatorSummary(item.value("creators", Json::array()));
    auto year = yearOf(jstr(item, "date"));
    return jstr(item, "title") + (by.empty() && year.empty() ? "" : " (" + by + (by.empty() || year.empty() ? "" : ", ") + year + ")");
}

// Words in the PDFs' text (or a note's), with what is around them
int cmdFind(Library& lib, Args& args)
{
    requirePositionals(args, 1);
    const auto words = args.positional(0);
    if (searchTokens(words).empty())
        throw Error("say which words to look for");
    const auto key = args.option("--in");
    const auto offset = (size_t)numberOption(args, "--offset", 0, 0, 1e9);
    const bool json = args.flag("--json");
    Json out = Json::array();

    if (!key.empty()) {  // in one PDF, or a note
        const auto limit = (size_t)numberOption(args, "--limit", 12, 1, 500);
        auto [id, item] = findItem(lib, key, libraryOption(lib, args));
        std::vector<std::string> pages;
        const bool note = jstr(item, "itemType") == "note";
        if (note) {
            pages = {htmlToText(jstr(item, "note"))};
        } else {
            auto [pid, pdf] = pdfUnder(lib, id, item);
            pages = openPaper(lib, pid, pdf, false).pages;
            if (std::all_of(pages.begin(), pages.end(), [](auto& p) { return trim(p).empty(); }))
                throw Error("the PDF has no text to look in (its pages are pictures)");
        }
        auto r = findPassages(pages, words);
        const size_t end = std::min(r.found.size(), offset + limit);
        if (json) {
            for (size_t n = std::min(offset, end); n < end; ++n)
                out.push_back(note ? Json{{"text", r.found[n].text}} : Json{{"page", r.found[n].page + 1}, {"text", r.found[n].text}});
            std::cout << Json{{"total", r.found.size()}, {"together", r.together}, {"places", out}}.dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
            return 0;
        }
        if (r.found.empty()) {
            std::cout << "not found: \"" << words << "\"";
            if (r.alone.size() > 1) {
                std::cout << "; by themselves:";
                for (auto& [w, n] : r.alone)
                    std::cout << " " << w << " (" << n << ")";
            }
            std::cout << "\n";
            return 0;
        }
        std::cout << r.found.size() << (r.found.size() == 1 ? " place" : " places");
        if (!r.together)
            std::cout << " with these words near each other (nowhere just as given)";
        if (offset || end < r.found.size())
            std::cout << "; " << offset + 1 << "-" << end << " here" << (end < r.found.size() ? ", next_offset: " + std::to_string(end) : "");
        std::cout << "\n";
        for (size_t n = std::min(offset, end); n < end; ++n)
            std::cout << (note ? std::string() : "[page " + std::to_string(r.found[n].page + 1) + "] ") << r.found[n].text << "\n";
        return 0;
    }

    // in all of them, or a collection's
    const auto limit = (size_t)numberOption(args, "--limit", 10, 1, 200);
    std::vector<int64_t> ids;
    std::set<std::string> in;
    const bool byCollection = !args.option("--collection").empty();
    if (byCollection) {
        auto c = findCollection(lib, args.option("--collection"), libraryOption(lib, args));
        ids.push_back(c.library);
        in = lib.collectionItemKeys(c.library, c.key, true);
    } else if (auto only = libraryOption(lib, args)) {
        ids.push_back(*only);
    } else {
        for (auto& l : lib.libraries())
            ids.push_back(l.id);
    }
    struct Hit {
        std::string item, pdf, title;
        Passages passages;
    };
    std::vector<Hit> hits, scattered;  // (that have all the words, but nowhere near each other)
    int unread = 0, all = 0;
    const auto tokens = searchTokens(words);
    for (auto id : ids) {
        const auto found = lib.fulltext().search(id, tokens), read = lib.fulltext().keys(id);
        for (auto& r : lib.itemRows(id)) {
            if (r.itemType != "attachment" || r.trashed || r.contentType != "application/pdf")
                continue;
            const auto top = lib.topLevelKey(id, r.key);
            if (byCollection && !in.count(top))
                continue;
            ++all;
            if (!found.count(r.key)) {
                unread += !read.count(r.key);
                continue;
            }
            auto parent = lib.item(id, top);
            if (!parent || jbool(*parent, "deleted"))
                continue;
            Hit h{top, r.key, {}, findPassages(pagesOfText(lib.fulltext().text(id, r.key)), words, 280)};
            h.title = nameOf(*parent);
            (h.passages.found.empty() ? scattered : hits).push_back(std::move(h));
        }
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit& a, const Hit& b) {
        return a.passages.together != b.passages.together ? a.passages.together : a.passages.found.size() > b.passages.found.size();
    });
    const size_t end = std::min(hits.size(), offset + limit);
    constexpr size_t kOfEach = 3;
    if (json) {
        for (size_t n = std::min(offset, end); n < end; ++n) {
            Json places = Json::array();
            for (auto& p : hits[n].passages.found)
                places.push_back(Json{{"page", p.page + 1}, {"text", p.text}});
            out.push_back(Json{{"key", hits[n].item}, {"pdf", hits[n].pdf}, {"title", hits[n].title}, {"together", hits[n].passages.together}, {"places", places}});
        }
        std::cout << Json{{"total", hits.size()}, {"pdfs", all}, {"unread", unread}, {"papers", out}}.dump(2, ' ', false, Json::error_handler_t::replace) << "\n";
        return 0;
    }
    std::cout << hits.size() << " of " << all << " PDFs have \"" << words << "\"";
    if (offset || end < hits.size())
        std::cout << "; " << std::min(offset + 1, end) << "-" << end << " here" << (end < hits.size() ? ", next_offset: " + std::to_string(end) : "");
    std::cout << "\n";
    if (unread)
        std::cout << "(" << unread << " of them have not been read yet, and may have it too" << (confined() ? ": they are being read now)" : ": ournotes-cli index)") << "\n";
    if (hits.empty() && !scattered.empty()) {
        std::cout << scattered.size() << (scattered.size() == 1 ? " has" : " have") << " all of these words, but not near each other (fewer words find more):\n";
        for (size_t n = 0; n < std::min<size_t>(scattered.size(), 15); ++n)
            std::cout << scattered[n].item << "  " << scattered[n].title << "\n";
    }
    bool apart = false;
    for (size_t n = std::min(offset, end); n < end; ++n) {
        auto& h = hits[n];
        if (!h.passages.together && !apart) {
            std::cout << "\n(from here on: the words near each other, not just as given)\n";
            apart = true;
        }
        std::cout << "\n" << h.item << "  " << h.title << ": " << h.passages.found.size() << (h.passages.found.size() == 1 ? " place" : " places") << "\n";
        for (size_t k = 0; k < std::min(kOfEach, h.passages.found.size()); ++k)
            std::cout << "[page " << h.passages.found[k].page + 1 << "] " << h.passages.found[k].text << "\n";
    }
    return 0;
}

int cmdChatSearch(Library& lib, Args& args)
{
    const auto words = args.positional(0);
    if (searchTokens(words).empty())
        throw Error("say what to look for");
    constexpr size_t kMost = 20;
    Json results = Json::array();
    std::set<std::string> seen;
    auto add = [&](int64_t id, const std::string& key, const std::string& text) {
        auto item = lib.item(id, key);
        if (!item || jbool(*item, "deleted") || results.size() >= kMost || !seen.insert(key).second)
            return;
        Json r{{"id", key}, {"title", nameOf(*item)}, {"url", referenceTo(lib, id, key).url}};
        if (!text.empty())
            r["text"] = text;
        results.push_back(std::move(r));
    };
    for (auto& l : lib.libraries())
        for (auto& key : lib.search(l.id, words, SearchMode::AllFields))
            add(l.id, lib.topLevelKey(l.id, key), {});
    for (auto& l : lib.libraries())
        for (auto& key : lib.fulltext().search(l.id, searchTokens(words))) {
            const auto top = lib.topLevelKey(l.id, key);
            if (results.size() >= kMost || seen.count(top))
                continue;
            auto found = findPassages(pagesOfText(lib.fulltext().text(l.id, key)), words, 280).found;
            add(l.id, top, found.empty() ? std::string() : "[page " + std::to_string(found[0].page + 1) + "] " + found[0].text);
        }
    std::cout << Json{{"results", results}}.dump(-1, ' ', false, Json::error_handler_t::replace) << "\n";
    return 0;
}

int cmdChatFetch(Library& lib, Args& args)
{
    auto [id, item] = findItem(lib, args.positional(0), std::nullopt);
    constexpr size_t kMost = 60000;
    std::string text;
    Json about{{"itemType", jstr(item, "itemType")}};
    if (jstr(item, "itemType") == "note") {
        text = noteToMarkdown(jstr(item, "note")).text;
    } else {
        for (auto name : {"date", "publicationTitle", "DOI", "url"})
            if (!jstr(item, name).empty())
                about[name] = jstr(item, name);
        if (auto abstract = jstr(item, "abstractNote"); !abstract.empty())
            text += "# Abstract\n\n" + abstract + "\n\n";
        for (auto& n : lib.children(id, jstr(item, "key"), "note"))
            if (auto note = noteToMarkdown(jstr(n, "note")).text; !jbool(n, "deleted") && text.size() + note.size() < kMost / 2)
                text += "# A note of the user's (" + jstr(n, "key") + ")\n\n" + note + "\n\n";
        const bool pdf = jstr(item, "itemType") == "attachment" || lib.bestAttachment(id, jstr(item, "key"));
        if (pdf) {
            try {
                auto [pid, att] = pdfUnder(lib, id, item);
                auto p = openPaper(lib, pid, att, true);
                int stopped = -1;
                text += "# The PDF\n\n" + textBetween(p, {0, 0, (int)p.pages.size(), 0}, true, kMost - std::min(kMost, text.size()), &stopped);
                about["pages"] = p.pages.size();
                if (stopped >= 0)
                    about["more"] = "read_text with from_page " + std::to_string(stopped + 1) + " goes on";
            } catch (const std::exception& e) {
                about["pdf"] = e.what();
            }
        }
    }
    std::cout << Json{{"id", jstr(item, "key")}, {"title", nameOf(item)}, {"text", text}, {"url", referenceTo(lib, id, jstr(item, "key")).url}, {"metadata", about}}.dump(
                     -1, ' ', false, Json::error_handler_t::replace)
              << "\n";
    return 0;
}

} // namespace

fs::path arxivCache(Library& lib) { return papersDir(lib) / "arxiv"; }

bool paperIsRead(Library& lib, int64_t id, const Json& pdf)
{
    auto md5 = contentOf(lib, id, pdf);
    return !md5.empty() && lib.fulltext().isIndexed(id, jstr(pdf, "key"), md5) && keptOutline(lib, md5);  // (one of this form)
}

bool readPaper(Library& lib, int64_t id, const Json& pdf)
{
    if (!isHere(lib, id, pdf))
        return false;
    const auto path = lib.attachmentFile(id, pdf);
    const auto key = jstr(pdf, "key"), md5 = contentOf(lib, id, pdf);
    auto& index = lib.fulltext();
    const bool indexed = index.isIndexed(id, key, md5), outlined = keptOutline(lib, md5).has_value();
    if (indexed && outlined)
        return true;
    if (!indexed && !index.begin(id, key, md5))
        return false;  // (it ended the program more than once)
    std::string text;
    int pages = 0;
    bool good = true;
    Json outline{{"form", kOutlineForm}, {"pages", 0}, {"sections", Json::array()}, {"figures", Json::array()}, {"references", Json::array()}};
    try {
        auto doc = pdf::Document::open(path, 16 << 20);
        pages = doc->pageCount();
        if (!outlined && pages <= 600)  // (a longer one is a book)
            outline = outlineJson(*doc);
        outline["pages"] = pages;
        if (!indexed)
            text = doc->fullText();
    } catch (const std::exception&) {
        good = false;
    }
    if (!indexed)
        index.store(id, key, md5, text, pages);
    if (!outlined && good) {
        std::error_code ec;
        fs::create_directories(papersDir(lib), ec);
        writeFileAtomic(outlineFile(lib, md5), outline.dump(-1, ' ', false, Json::error_handler_t::replace));
    }
    return good;
}

std::string arxivIdOf(Library& lib, int64_t id, const Json& given)
{
    static const std::regex address(R"(arxiv\.org/(?:abs|pdf|html|e-print|src)/((?:\d{4}\.\d{4,5}|[a-z-]+(?:\.[A-Z]{2})?/\d{7})(?:v\d+)?))", std::regex::icase);
    Json item = given;
    if (auto parent = jstr(given, "parentItem"); !parent.empty())
        if (auto d = lib.item(id, parent))
            item = *d;
    std::smatch m;
    std::string found;
    // its PDF's address, which may say the version
    for (auto& a : lib.children(id, jstr(item, "key"), "attachment")) {
        auto url = jstr(a, "url");
        if (std::regex_search(url, m, address)) {
            found = m[1].str();
            if (found.find('v') != std::string::npos)
                return found;
        }
    }
    if (!found.empty())
        return found;
    auto url = jstr(item, "url");
    if (std::regex_search(url, m, address))
        return m[1].str();
    for (auto name : {"archiveID", "DOI", "extra", "reportNumber", "number"}) {
        auto value = jstr(item, name);
        static const std::regex named(R"(arxiv[:.\s]\s*((?:\d{4}\.\d{4,5}|[a-z-]+(?:\.[A-Z]{2})?/\d{7})(?:v\d+)?))", std::regex::icase);
        if (std::regex_search(value, m, named))
            return m[1].str();
    }
    return {};
}

std::vector<std::pair<int64_t, std::string>> arxivPapers(Library& lib)
{
    std::vector<std::pair<int64_t, std::string>> out;
    std::set<std::string> seen;
    for (auto& l : lib.libraries())
        for (auto& d : lib.allItems(l.id)) {
            if (!schema::isRegularType(jstr(d, "itemType")) || !lib.bestAttachment(l.id, jstr(d, "key")))
                continue;
            if (auto id = arxivIdOf(lib, l.id, d); !id.empty() && seen.insert(id).second)
                out.push_back({l.id, id});
        }
    return out;
}

int printPaper(Library& lib, Args& args, int64_t id, const Json& item, const Json& pdf)
{
    if (auto source = args.option("--source"); source == "latex")
        return printLatex(lib, args, id, item, pdf);
    else if (!source.empty() && source != "pdf")
        throw Error("--source is latex or pdf");
    const auto spec = trim(args.option("--section"));
    const bool without = args.flag("--no-references");
    auto p = openPaper(lib, id, pdf, !spec.empty() || without || args.flag("--outline"));
    if (args.flag("--outline")) {
        printOutline(p.outline, 160);
        return 0;
    }
    const auto most = (size_t)numberOption(args, "--most", 0, 1000, 1e9);  // bytes, in whole pages (0: all)
    const int total = (int)p.pages.size();
    Range r{(int)numberOption(args, "--from", 1, 1, std::max(1, total)) - 1, 0, total, 0};
    if (!spec.empty()) {
        auto sections = sectionsOf(p.outline);
        const int n = formats::findSection(sections, spec);
        if (n < 0)
            throw Error("no section \"" + spec + "\" was found in the PDF. " +
                        (sections.empty() ? "None was: read it by pages." : "It has: " + sectionNames(sections)));
        r = rangeOf(p.outline, (size_t)n);
        const int from = (int)numberOption(args, "--from", 1, 1, std::max(1, total)) - 1;  // (to go on in a long one)
        if (from > r.page) {
            r.page = from;
            r.line = 0;
        }
    } else if (!args.option("--pages").empty()) {
        r.endPage = std::min(total, r.page + (int)numberOption(args, "--pages", 1, 1, 1e6));
    }
    int stopped = -1;
    std::cout << textBetween(p, r, without, most, &stopped);
    const int end = stopped >= 0 ? stopped : r.endLine > 0 ? r.endPage + 1 : r.endPage;
    if (!spec.empty()) {
        if (stopped >= 0)
            std::cout << "[the section goes on: from_page " << stopped + 1 << "]\n";
    } else if (r.page > 0 || end < total) {  // (a part: where it is in the whole)
        std::cout << "[pages " << (r.page + 1) << "-" << end << " of " << total << "]\n";
    }
    return 0;
}

void registerPaperCommands(CommandMap& commands)
{
    commands["outline"] = cmdOutline;
    commands["find"] = cmdFind;
}

void registerChatCommands(CommandMap& commands)
{
    commands["chat-search"] = cmdChatSearch;
    commands["chat-fetch"] = cmdChatFetch;
}
