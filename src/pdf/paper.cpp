#include "pdf/paper.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <optional>
#include <regex>
#include <set>

#include "core/ascii.h"
#include "core/passages.h"

namespace on::pdf {

namespace {

std::string textOf(const PageText& text, const TextLine& line)
{
    std::string out;
    for (int i = line.first; i < line.first + line.count; ++i)
        appendUtf8(out, text.chars[i].c);
    return trim(out);
}

float sizeOf(const PageText& text, const TextLine& line)
{
    std::map<int, int> sizes;
    for (int i = line.first; i < line.first + line.count; ++i)
        if (text.chars[i].c != ' ')
            ++sizes[(int)std::lround(text.chars[i].size * 4)];
    // ("I. INTRODUCTION" in small capitals: as large as its first letters)
    if (std::none_of(text.chars.begin() + line.first, text.chars.begin() + line.first + line.count,
                     [](const TextChar& c) { return c.c < 0x80 && ascii::islower((int)c.c); }) &&
        sizes.size() > 1)
        return sizes.rbegin()->first / 4.f;
    int best = 0, most = 0;
    for (auto& [size, n] : sizes)
        if (n >= most)
            most = n, best = size;
    return best / 4.f;
}

// How many lines of the text, from l on, are one as it is seen: some fall apart at wide blanks
int partsOfLine(const PageText& text, int l)
{
    int n = 1;
    for (; l + n < (int)text.lines.size(); ++n) {
        auto &a = text.lines[l + n - 1].box, &b = text.lines[l + n].box;
        const float high = std::min(a.height(), b.height());
        if (std::min(a.y1, b.y1) - std::max(a.y0, b.y0) < 0.5f * high || b.x0 < a.x1 - 2 || b.x0 - a.x1 > 3 * high)
            break;
    }
    return n;
}

std::string textOf(const PageText& text, int l, int parts)
{
    auto out = textOf(text, text.lines[l]);
    for (int k = 1; k < parts; ++k)
        out += " " + textOf(text, text.lines[l + k]);
    return out;
}

// --- references ----------------------------------------------------------------------------------

// A line as an entry of a list of references has: a year, where it appeared, its number
bool isOfReference(const std::string& s)
{
    static const std::regex re(R"((\b(19|20)\d\d[a-z]?\b)|arXiv|Proceedings|\bProc\.|Conference|\bIn [A-Z]|Journal|Trans\.|Transactions|\bpp\. ?\d|\bvol\. ?\d|\bdoi\b|https?:|\bet al\.|^\[\d+\]|^\[[A-Z][A-Za-z+]*\d\d[a-z]?\]|Press\b|Advances in|preprint|Workshop|\bURL\b)");
    return s.size() > 2000 || std::regex_search(s, re);
}

// "Rohan Anil, Sebastian Borgeaud, Yonghui Wu,": some entries have dozens of authors
bool isOfNames(const std::string& s)
{
    int capitals = 0, words = 0;
    for (auto& w : split(s, ' ')) {
        ++words;
        capitals += ascii::isupper((unsigned char)w[0]) || ((unsigned char)w[0] & 0x80) || w == "and" || w == "de" || w == "van";
    }
    return words >= 3 && capitals * 10 >= words * 8 && std::count(s.begin(), s.end(), ',') >= 2;
}

// "A IMPLEMENTATION DETAILS", "Appendix", "B. Proofs", "Supplementary Material": what follows the references
bool isAppendixHeading(const std::string& s)
{
    static const std::regex named(R"(^(APPENDIX|Appendix|APPENDICES|Appendices|SUPPLEMENT|Supplement|S ?UPPLEMENT|A ?PPENDIX|CONTENTS|Contents|NeurIPS Paper Checklist|ACKNOWLEDG|Acknowledg).{0,80}$)");
    if (s.size() > 100)
        return false;
    if (std::regex_match(s, named))
        return true;
    // "A. More Experimental Details", but not "A. Cooperative inverse reinforcement learning" of an entry
    const size_t at = startsWith(s, "A.1 ") ? 4 : startsWith(s, "A. ") ? 3 : startsWith(s, "A ") ? 2 : 0;
    if (!at || s.find_first_of(",:") != std::string::npos || s.back() == '.')
        return false;
    int words = 0;
    for (auto& w : split(s.substr(at), ' ')) {
        static const std::set<std::string> little = {"of", "and", "the", "for", "in", "with", "on", "to", "from", "by", "a", "an", "vs.", "via"};
        if (!ascii::isupper((unsigned char)w[0]) && !ascii::isdigit((unsigned char)w[0]) && !little.count(w))
            return false;
        words += (int)w.size() > 2;
    }
    return words > 0;
}

// A page's number, a running head
bool isBesideText(const PageText& text, const TextLine& line, Size page, const std::string& s)
{
    if (line.box.y1 > 0.09f * page.height && line.box.y0 < 0.92f * page.height)
        return false;
    return s.size() < 90 && !isOfReference(s);
}

} // namespace

std::vector<ReferenceSection> referenceSections(Document& doc)
{
    std::vector<ReferenceSection> out;
    std::optional<ReferenceSection> open;
    int entries = 0, others = 0, sinceHeading = 0;
    int lastPage = 0, lastLine = 0;  // the last line that is of an entry
    constexpr int kFew = 9;          // so many lines in a row that are of none: it has ended
    auto close = [&] {
        if (open && entries >= 4) {
            open->endPage = lastPage;
            open->endLine = lastLine + 1;
            out.push_back(*open);
        }
        open.reset();
    };
    for (int p = 0; p < doc.pageCount(); ++p) {
        const PageText* text = nullptr;
        try {
            text = &doc.text(p);
        } catch (const std::exception&) {
            continue;
        }
        const auto size = doc.pageSize(p);
        for (int l = 0; l < (int)text->lines.size(); ++l) {
            auto& line = text->lines[l];
            if (isReferencesHeading(*text, line)) {
                if (open && entries < 4)
                    open.reset();  // (that of a table of contents)
                if (!open) {
                    open = ReferenceSection{p, l, 0, 0};
                    entries = others = sinceHeading = 0;
                    lastPage = p;
                    lastLine = l;
                }
                continue;
            }
            if (!open)
                continue;
            const int parts = partsOfLine(*text, l);
            const auto s = textOf(*text, l, parts);
            l += parts - 1;
            if (s.empty() || isBesideText(*text, line, size, s))
                continue;
            ++sinceHeading;
            if (isOfReference(s)) {
                ++entries;
                others = 0;
                lastPage = p;
                lastLine = l;
            } else if (isOfNames(s)) {
                continue;
            } else if (++others >= kFew || (entries >= 4 && isAppendixHeading(s))) {
                // (its last entry may go on for a line without any sign: then up to that heading)
                if (others < 3 && entries >= 4 && isAppendixHeading(s) && lastPage == p)
                    lastLine = l - parts;
                close();
            }
        }
    }
    if (open && entries >= 4 && others < 3) {  // to the end of it all
        open->endPage = doc.pageCount();
        open->endLine = 0;
        out.push_back(*open);
        open.reset();
    }
    close();
    return out;
}

// --- sections ------------------------------------------------------------------------------------

namespace {

void flatten(const std::vector<OutlineEntry>& entries, int level, std::vector<PaperSection>& out)
{
    for (auto& e : entries) {
        if (e.page >= 0 && !trim(e.title).empty())
            out.push_back({"", trim(joinLines(e.title)), level, e.page, 0, e.y});
        flatten(e.children, level + 1, out);
    }
}

int roman(const std::string& s)
{
    int total = 0, last = 0;
    for (auto c = s.rbegin(); c != s.rend(); ++c) {
        const int v = *c == 'I' ? 1 : *c == 'V' ? 5 : *c == 'X' ? 10 : 0;
        if (!v)
            return 0;
        total += v < last ? -v : v;
        last = std::max(last, v);
    }
    return total;
}

// Headings found in the text: numbered on from one another ("3", "3.1", "IV.", "A.2"), with a few that
// have no number
std::vector<PaperSection> sectionsInText(Document& doc)
{
    static const std::regex numbered(R"(^((\d{1,2}|[A-Z])((\.\d{1,2}){0,3})|([IVX]{1,5}))[.:]?\s+(\S.{1,110})$)");
    static const std::regex bare(R"(^(Abstract|ABSTRACT|References|REFERENCES|R EFERENCES|Bibliography|Appendix|APPENDIX|Acknowledge?ments?|ACKNOWLEDGE?MENTS?|Conclusions?|CONCLUSIONS?|Introduction|INTRODUCTION|Limitations)[.:]?$)");
    static const std::regex onlyNumber(R"(^(\d{1,2}|[A-Z])((\.\d{1,2}){0,3})\.?$)");
    std::vector<PaperSection> out;
    std::map<int, long> sizes;  // of the text's letters
    for (int p = 0; p < std::min(doc.pageCount(), 12); ++p)
        for (auto& c : doc.text(p).chars)
            ++sizes[(int)std::lround(c.size * 4)];
    int body = 0;
    long most = 0;
    for (auto& [s, n] : sizes)
        if (n > most)
            most = n, body = s;
    const float bodySize = body / 4.f;
    int top = 0;               // the last number at the first level
    bool lettered = false, romans = false;
    std::vector<int> under;    // of those below it
    const auto refs = referenceSections(doc);
    for (int p = 0; p < doc.pageCount(); ++p) {
        auto& text = doc.text(p);
        for (int l = 0; l < (int)text.lines.size(); ++l) {
            if (std::any_of(refs.begin(), refs.end(), [&](auto& r) { return r.has(p, l) && !(p == r.page && l == r.line); }))
                continue;
            auto& line = text.lines[l];
            const int at = l;
            if (line.vertical || line.count > 130)
                continue;
            auto s = textOf(text, line);
            float size = sizeOf(text, line);
            // the number and its words may be two lines of the text, side by side
            int under0 = l + 1;  // the line under it
            if (std::regex_match(s, onlyNumber) && l + 1 < (int)text.lines.size() &&
                std::fabs(text.lines[l + 1].box.y1 - line.box.y1) < 3 && text.lines[l + 1].box.x0 > line.box.x1 && text.lines[l + 1].box.x0 - line.box.x1 < 40) {
                s += " " + textOf(text, text.lines[l + 1]);
                size = std::max(size, sizeOf(text, text.lines[l + 1]));
                ++under0;
                ++l;  // (it is no heading of its own)
            }
            std::smatch m;
            if (s.size() > 400)
                continue;
            if (std::regex_match(s, bare)) {
                if (size >= bodySize * 0.95f && (out.empty() || !iequals(out.back().title, s)))
                    out.push_back({"", s, 1, p, at, line.box.y0});
                continue;
            }
            if (!std::regex_match(s, m, numbered))
                continue;
            const auto words = trim(m[6].str());
            // (a heading: begins with a capital, is no sentence, and larger or bolder, which is not told, or alone)
            const unsigned char first = (unsigned char)words[0];
            if (ascii::islower(first) || ascii::isdigit(first) || words.back() == ',' || words.back() == ';' || size < bodySize * 0.93f ||
                std::count_if(words.begin(), words.end(), [](char c) { return ascii::isalpha((unsigned char)c) || ((unsigned char)c & 0x80); }) < 3)
                continue;
            const bool alone = under0 >= (int)text.lines.size() || text.lines[under0].block != line.block || text.lines[under0].box.y0 > line.box.y1 - 2;
            const bool capitals = std::none_of(words.begin(), words.end(), [](char c) { return ascii::islower((unsigned char)c); });
            const bool marked = size > bodySize * 1.04f || capitals;
            if (!alone)
                continue;
            std::vector<int> sub;
            for (auto& n : split(m[3].str(), '.'))
                sub.push_back(std::stoi(n));
            int number = 0;
            bool letter = false, isRoman = false;
            if (m[5].matched && m[5].length()) {
                number = roman(m[5].str());
                isRoman = true;
            } else if (ascii::isdigit((unsigned char)m[2].str()[0])) {
                number = std::stoi(m[2].str());
            } else {
                letter = true;
                number = m[2].str()[0] - 'A' + 1;
                if (romans && !lettered && sub.empty() && (m[2].str() == "I" || m[2].str() == "V" || m[2].str() == "X")) {
                    number = roman(m[2].str());
                    letter = false;
                    isRoman = true;
                } else if (top == 0 && out.size() < 3 && m[2].str() == "I" && capitals) {
                    number = 1;
                    letter = false;
                    isRoman = true;
                }
            }
            if (isRoman) {
                if (number != top + 1 || (top > 0 && !romans) || !capitals)
                    continue;
                romans = true;
                top = number;
                under.clear();
                out.push_back({"", s, 1, p, at, line.box.y0});
                continue;
            }
            if (letter && romans && sub.empty()) {  // "A. Method" under "III."
                const int next = under.empty() ? 1 : under[0] + 1;
                if (number != next || words.back() == '.')
                    continue;
                under = {number};
                out.push_back({"", s, 2, p, at, line.box.y0});
                continue;
            }
            if (sub.empty()) {
                if (letter != lettered ? !(letter && number == 1 && top > 0) : number != top + 1)
                    continue;
                if ((!marked && !(top > 0 && alone && words.size() < 60)) || words.back() == '.')
                    continue;
                lettered = letter;
                top = number;
                under.clear();
                out.push_back({"", s, 1, p, at, line.box.y0});
                continue;
            }
            if (letter != lettered || number != top || words.back() == '.')
                continue;
            const size_t depth = sub.size();
            if (depth > under.size() + 1 || !std::equal(sub.begin(), sub.end() - 1, under.begin()))
                continue;
            if (sub.back() != (depth <= under.size() ? under[depth - 1] : 0) + 1)
                continue;
            under = sub;
            out.push_back({"", s, (int)depth + 1, p, at, line.box.y0});
        }
    }
    return out;
}

// --- figures and tables --------------------------------------------------------------------------

struct Caption {
    std::string name, words;
    bool table = false;
    bool sure = true;  // ("Table 3 of ..." at a block's beginning may be a sentence, or a cell)
    Rect box;
    std::vector<int> lines;
};

std::vector<Caption> captionsOn(const PageText& text)
{
    static const std::regex re(
        R"(^((Extended Data |Supplementary )?(Figure|FIGURE|Fig\.?|FIG\.?|Table|TABLE|Tab\.|Algorithm|ALGORITHM|Listing|图|表)\s*([A-Z]?\.?\d{1,3}(\.\d{1,3})?|[IVX]{1,5}))\s*([:.|]|$)?\s*(.*)$)");
    // (the pattern is of bytes: other dashes, blanks and colons as those of ASCII)
    auto asPlain = [](std::string s) {
        for (auto& [from, to] : {std::pair("\u00A0", " "), std::pair("\u2013", ":"), std::pair("\u2014", ":"), std::pair("\uFF1A", ":")})
            s = replaceAll(std::move(s), from, to);
        return s;
    };
    std::vector<Caption> out;
    const int size = (int)text.lines.size();
    for (int l = 0; l < size; ++l) {
        auto& line = text.lines[l];
        if (line.count > 400 || line.vertical)
            continue;
        auto s = asPlain(textOf(text, line));
        std::smatch m;
        if (!std::regex_match(s, m, re))
            continue;
        const bool firstOfBlock = l == 0 || text.lines[l - 1].block != line.block;
        const auto after = m[6].str(), words = trim(m[7].str());
        // ("Figure 3 shows": of a sentence; "Figure 3. We" at a line's beginning may be, too)
        if (after.empty() && !(words.empty() && firstOfBlock) && !(firstOfBlock && !words.empty() && ascii::isupper((unsigned char)words[0])))
            continue;
        if (after == "." && !firstOfBlock && l > 0 && text.lines[l - 1].box.y1 > line.box.y0 - 1.5f && text.lines[l - 1].box.x0 < line.box.x1 &&
            text.lines[l - 1].box.x1 > line.box.x0 && sizeOf(text, text.lines[l - 1]) == sizeOf(text, line))
            continue;
        Caption c;
        c.name = m[1].str();
        c.table = m[3].str()[0] == 'T' || m[3].str() == "表";
        c.sure = !after.empty();
        c.words = words;
        c.box = line.box;
        c.lines = {l};
        // its other lines: of the same block, or right under it as large
        for (int k = l + 1; k < size && (int)c.lines.size() < 14; ++k) {
            auto& next = text.lines[k];
            const float gap = next.box.y0 - c.box.y1, high = line.box.y1 - line.box.y0;
            const bool same = next.block == line.block;
            const bool beside = next.box.y0 < c.box.y1 - 0.5f * high;  // (more of the last line)
            const bool titleUnder = words.empty() && c.lines.size() == 1 && gap < 1.2f * high;  // "TABLE I", and its title
            if (!titleUnder && (gap > 0.7f * high || (!same && !beside && std::fabs(sizeOf(text, next) - sizeOf(text, line)) > 0.3f) ||
                                next.box.x1 < line.box.x0 || next.box.x0 > std::max(c.box.x1, line.box.x0 + 200)))
                break;
            if (!same && !titleUnder && !beside && (endsWith(c.words, ".") || (next.count < 400 && std::regex_match(asPlain(textOf(text, next)), re))))
                break;
            if (!same && gap < -2 * high)
                break;
            c.words += (c.words.empty() ? "" : "\n") + textOf(text, next);
            c.box = c.box.united(next.box);
            c.lines.push_back(k);
        }
        c.words = joinLines(c.words);
        out.push_back(std::move(c));
    }
    return out;
}

struct Column {
    float x0, x1;
};

struct FigureFound {
    PaperFigure figure;
    bool sure = true, above = true;
};

std::vector<FigureFound> figuresOn(Document& doc, int p)
{
    std::vector<FigureFound> out;
    auto& text = doc.text(p);
    auto captions = captionsOn(text);
    if (captions.empty())
        return out;
    const auto page = doc.pageSize(p);
    // the text's lines that are sentences, by their blocks: what no figure goes over
    std::vector<char> ofCaption(text.lines.size(), 0);
    for (auto& c : captions)
        for (int l : c.lines)
            ofCaption[(size_t)l] = 1;
    std::map<int, long> sizes;
    float left = page.width, right = 0;
    for (size_t l = 0; l < text.lines.size(); ++l) {
        auto& line = text.lines[l];
        for (int i = line.first; i < line.first + line.count; ++i)
            ++sizes[(int)std::lround(text.chars[i].size * 2)];
        if (line.count > 25) {
            left = std::min(left, line.box.x0);
            right = std::max(right, line.box.x1);
        }
    }
    int body = 0;
    long most = 0;
    for (auto& [s, n] : sizes)
        if (n > most)
            most = n, body = s;
    if (right <= left)
        left = 0.1f * page.width, right = 0.9f * page.width;
    struct Block {
        Rect box;
        long letters = 0;
        int lines = 0, longLines = 0;
        float size = 0;
    };
    std::map<int, Block> blocks;
    for (size_t l = 0; l < text.lines.size(); ++l) {
        if (ofCaption[l])
            continue;
        auto& line = text.lines[l];
        auto& b = blocks[line.block];
        b.box = b.lines ? b.box.united(line.box) : line.box;
        ++b.lines;
        long letters = 0;
        for (int i = line.first; i < line.first + line.count; ++i)
            letters += text.chars[i].c < 0x80 && ascii::isalpha((int)text.chars[i].c);
        b.letters += letters;
        b.longLines += letters > 28 && line.box.width() > 0.3f * (right - left);
        b.size = std::max(b.size, sizeOf(text, line));
    }
    std::vector<Rect> walls;  // paragraphs, headings, other captions, running heads
    std::vector<Rect> small;  // the other text: a figure's labels, a table's cells
    for (auto& [n, b] : blocks) {
        const bool paragraph = b.longLines >= 1 && b.longLines * 2 >= b.lines && b.size >= body / 2.f * 0.93f;
        const bool margin = b.box.y1 < 0.075f * page.height || b.box.y0 > 0.93f * page.height;
        (paragraph || margin ? walls : small).push_back(b.box);
    }
    std::vector<Rect> drawn = doc.imageRects(p);
    for (auto& r : doc.drawnRects(p))
        drawn.push_back(r);
    const float all = page.width * page.height;
    drawn.erase(std::remove_if(drawn.begin(), drawn.end(),
                               [&](const Rect& r) {
                                   // (the page's own colour; the rule under a running head)
                                   return r.width() * r.height() > 0.8f * all ||
                                          (r.height() < 2.5f && (r.y1 < 0.08f * page.height || r.y0 > 0.93f * page.height));
                               }),
                drawn.end());

    for (size_t n = 0; n < captions.size(); ++n) {
        auto& c = captions[n];
        PaperFigure f;
        f.name = c.name;
        f.caption = c.words;
        f.page = p;
        // across the whole text, or a column of it
        const float width = right - left, middle = (left + right) / 2;
        Column col{left - 4, right + 4};
        const bool twoColumns = std::count_if(walls.begin(), walls.end(), [&](const Rect& w) {
                                    return w.width() < 0.56f * width && (w.x1 < middle + 8 || w.x0 > middle - 8);
                                }) >= 2 &&
                                std::none_of(walls.begin(), walls.end(), [&](const Rect& w) {
                                    return w.width() > 0.7f * width && std::fabs(w.y0 - c.box.y0) < 0.2f * page.height;
                                });
        if (c.box.x1 < middle + 6 && (twoColumns || c.box.x0 - left < 12))
            col.x1 = middle + 4;
        else if (c.box.x0 > middle - 6)
            col.x0 = middle - 4;
        auto beside = [&](const Rect& r) { return std::min(r.x1, col.x1) - std::max(r.x0, col.x0) > 0.35f * std::min(r.width() + 0.1f, col.x1 - col.x0); };
        // Another caption beside it (two figures in a row): each has its own part
        for (size_t k = 0; k < captions.size(); ++k) {
            auto& o = captions[k].box;
            if (k == n || std::min(o.y1, c.box.y1) - std::max(o.y0, c.box.y0) <= 0)
                continue;
            if (o.x0 >= c.box.x1 - 2)
                col.x1 = std::min(col.x1, (o.x0 + c.box.x1) / 2);
            else if (o.x1 <= c.box.x0 + 2)
                col.x0 = std::max(col.x0, (o.x1 + c.box.x0) / 2);
        }
        // text that goes round it, where the caption is narrower than its column
        for (auto& w : walls)
            if (std::min(w.y1, c.box.y1) - std::max(w.y0, c.box.y0) > 4) {
                if (w.x0 >= c.box.x1 - 2)
                    col.x1 = std::min(col.x1, w.x0 - 1);
                else if (w.x1 <= c.box.x0 + 2)
                    col.x0 = std::max(col.x0, w.x1 + 1);
            }
        // what there is between the caption and the next text, over it and under it
        auto look = [&](bool above) {
            float edge = above ? 0 : page.height;
            auto wall = [&](const Rect& w) {
                if (!beside(w))
                    return;
                if (above && w.y1 <= c.box.y0 + 3)
                    edge = std::max(edge, w.y1);
                else if (!above && w.y0 >= c.box.y1 - 3)
                    edge = std::min(edge, w.y0);
            };
            for (auto& w : walls)
                wall(w);
            for (size_t k = 0; k < captions.size(); ++k)
                if (k != n)
                    wall(captions[k].box);
            if (c.table) {
                // rules as long as its first one, up to the last of them, are its own whatever is between
                // them (a cell with a sentence in it looks like a paragraph)
                const Rect* first = nullptr;
                auto isRule = [](const Rect& r) { return r.height() < 2.5f && r.width() > 40; };
                auto away = [&](const Rect& r) { return above ? c.box.y0 - r.y1 : r.y0 - c.box.y1; };
                for (auto& r : drawn)
                    if (isRule(r) && away(r) > -3 && away(r) < 30 && r.x1 > col.x0 && r.x0 < col.x1 && (!first || away(r) < away(*first)))
                        first = &r;
                float next = 1e9f;  // the caption after it
                for (size_t k = 0; k < captions.size(); ++k)
                    if (k != n && beside(captions[k].box) && away(captions[k].box) > 0)
                        next = std::min(next, away(captions[k].box));
                if (first)
                    for (auto& r : drawn)
                        if (isRule(r) && std::fabs(r.x0 - first->x0) < 2 && std::fabs(r.x1 - first->x1) < 2 && away(r) < next)
                            edge = above ? std::min(edge, r.y0 - 2) : std::max(edge, r.y1 + 2);
            }
            const float y0 = above ? edge : c.box.y1, y1 = above ? c.box.y0 : edge;
            Rect area;
            bool any = false;
            float ink = 0;  // how much of it is drawn
            auto add = [&](const Rect& r, bool isDrawn) {
                const float cy = (r.y0 + r.y1) / 2, cx = (r.x0 + r.x1) / 2;
                if (cy <= y0 || cy >= y1 || cx <= col.x0 - 2 || cx >= col.x1 + 2)
                    return;
                Rect cut{std::max(r.x0, col.x0 - 6), std::max(r.y0, y0 - 1), std::min(r.x1, col.x1 + 6), std::min(r.y1, y1 + 1)};
                if (isDrawn)
                    ink += std::max(cut.width(), 1.f) * std::max(cut.height(), 1.f);
                area = any ? area.united(cut) : cut;
                any = true;
            };
            for (auto& r : drawn)
                add(r, true);
            const bool drawing = any;
            // the other text, from the caption away: past the last thing drawn, only what follows closely
            // (the next heading does not)
            std::vector<Rect> near = small;
            std::sort(near.begin(), near.end(), [&](const Rect& a, const Rect& b) { return above ? a.y1 > b.y1 : a.y0 < b.y0; });
            for (auto& r : near)
                if (!drawing || (above ? area.y0 - r.y1 : r.y0 - area.y1) < 9)
                    add(r, false);
            struct Found {
                Rect area;
                float ink = 0;
                bool drawing = false;
                float gap = 1e9f;
            } found{area, ink, drawing, any ? (above ? c.box.y0 - area.y1 : area.y0 - c.box.y1) : 1e9f};
            return found;
        };
        auto over = look(true), under = look(false);
        auto good = [&](const auto& s) { return s.area.height() > 14 && s.area.width() > 25 && (s.drawing || c.table) && s.gap < 90; };
        bool above = !c.table;  // where it is mostly
        if (good(over) && good(under)) {
            if (c.table && over.gap + 4 < under.gap)
                above = true;
            else if (!c.table && under.gap + 25 < over.gap)
                above = false;
        } else {
            above = good(over) || !good(under);
        }
        auto& s = above ? over : under;
        if (good(s)) {
            auto r = s.area;
            f.area = {std::max(0.f, r.x0 - 3), std::max(0.f, r.y0 - 3), std::min(page.width, r.x1 + 3), std::min(page.height, r.y1 + 3)};
            // (not into its caption)
            if (above)
                f.area.y1 = std::min(f.area.y1, c.box.y0);
            else
                f.area.y0 = std::max(f.area.y0, c.box.y1);
        }
        out.push_back({std::move(f), c.sure, above});
    }
    // A table under its caption and a figure over its own, one after the other: each has taken both.
    // They are parted where the widest gap is
    for (auto& a : out)
        for (auto& b : out) {
            auto &r = a.figure.area, &o = b.figure.area;
            if (&a == &b || a.above || !b.above || r.isEmpty() || o.isEmpty() || std::min(r.x1, o.x1) - std::max(r.x0, o.x0) < 20 ||
                std::fabs(r.y0 - o.y0) > 12 || std::fabs(r.y1 - o.y1) > 12)
                continue;
            std::vector<std::pair<float, float>> spans;
            for (auto* list : {&drawn, &small})
                for (auto& x : *list)
                    if (x.y0 >= r.y0 - 2 && x.y1 <= r.y1 + 2 && std::min(x.x1, r.x1) > std::max(x.x0, r.x0))
                        spans.push_back({x.y0, x.y1});
            std::sort(spans.begin(), spans.end());
            float end = r.y0, widest = 0, at = 0;
            for (auto& [y0, y1] : spans) {
                if (y0 - end > widest && end > r.y0 + 8)
                    widest = y0 - end, at = (y0 + end) / 2;
                end = std::max(end, y1);
            }
            if (widest > 4) {
                r.y1 = at;
                o.y0 = at;
            }
        }
    return out;
}

} // namespace

namespace {

std::string lettersOnly(const std::string& s)
{
    std::string out;
    for (char c : normalize(s))
        if (ascii::isalnum((unsigned char)c) || ((unsigned char)c & 0x80))
            out += c;
    return out;
}

// "3.1 Tracking" as "3.1" and "Tracking"
std::pair<std::string, std::string> numberAndTitle(const std::string& s)
{
    static const std::regex re(R"(^((?:\d{1,2}|[A-Z])(?:\.\d{1,2}){0,3}|[IVX]{1,5})[.:]?\s+(\S.*)$)");
    std::smatch m;
    // (std::regex goes deeper with each letter: not for a page's worth of them)
    if (s.size() > 400 || !std::regex_match(s, m, re) || (m[1].str() == "A" && ascii::islower((unsigned char)m[2].str()[0])))
        return {{}, s};
    return {m[1].str(), m[2].str()};
}

// The line of a section's heading, and its number, which the file's outline often leaves out
void findHeading(Document& doc, PaperSection& s)
{
    auto [number, title] = numberAndTitle(s.title);
    s.number = number;
    s.title = title;
    const auto wanted = lettersOnly(title);
    if (wanted.empty())
        return;
    auto& text = doc.text(s.page);
    float best = 1e9f;
    std::string numberThere;
    int first = -1;  // the first line at that height or under it
    for (int l = 0; l < (int)text.lines.size();) {
        const int parts = partsOfLine(text, l);
        auto& box = text.lines[(size_t)l].box;
        if (first < 0 && box.y0 >= s.y - 3)
            first = l;
        const auto row = textOf(text, l, parts);
        auto [n, words] = numberAndTitle(row);
        const auto letters = lettersOnly(words);
        const bool same = letters == wanted || lettersOnly(row) == wanted || (letters.size() >= 8 && startsWith(wanted, letters));  // (a long one goes on in the next line)
        if (same && std::fabs(box.y0 - s.y) < best) {
            best = std::fabs(box.y0 - s.y);
            s.line = l;
            numberThere = n;
        }
        l += parts;
    }
    if (s.number.empty())
        s.number = numberThere;
    if (best == 1e9f && first > 0 && s.y > 0)
        s.line = first;
}

} // namespace

PaperOutline paperOutline(Document& doc)
{
    PaperOutline out;
    flatten(doc.outline(), 1, out.sections);
    out.fromFile = out.sections.size() >= 3;
    if (!out.fromFile)
        out.sections = sectionsInText(doc);
    for (auto& s : out.sections) {
        try {
            const int line = s.line;
            findHeading(doc, s);
            if (!out.fromFile)
                s.line = line;
        } catch (const std::exception&) {
        }
    }
    std::vector<FigureFound> found;
    for (int p = 0; p < doc.pageCount(); ++p) {
        try {
            for (auto& f : figuresOn(doc, p))
                found.push_back(std::move(f));
        } catch (const std::exception&) {  // (a page that cannot be read)
        }
    }
    for (auto& f : found) {
        const bool another = std::any_of(found.begin(), found.end(), [&](const FigureFound& o) {
            return &o != &f && o.figure.name == f.figure.name && (o.sure > f.sure || (o.sure == f.sure && &o < &f && !f.sure));
        });
        if (!another)
            out.figures.push_back(f.figure);
    }
    return out;
}

} // namespace on::pdf
