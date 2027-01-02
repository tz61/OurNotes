#include "pdf/document.h"

#include "core/ascii.h"

#include <cctype>
#include <cstdlib>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <list>
#include <map>
#include <mutex>
#include <optional>

extern "C" {
#include <mupdf/fitz.h>
#include <mupdf/pdf.h>
}

// MuPDF reports errors with setjmp/longjmp (fz_try/fz_catch). Inside those blocks
// we only call C functions and assign to variables declared outside, then turn
// failures into C++ exceptions after the block.

namespace on::pdf {

namespace {

constexpr size_t kPageCache = 12;
constexpr size_t kDrawingsKept = 3;

Rect toRect(const fz_rect& r) { return {r.x0, r.y0, r.x1, r.y1}; }
fz_rect toFz(const Rect& r) { return fz_make_rect(r.x0, r.y0, r.x1, r.y1); }

bool isWordChar(uint32_t c)
{
    if (c < 0x80)
        return ascii::isalnum((int)c) || c == '_' || c == '\'' || c == '-';
    return c != 0xA0 && c != 0x2013 && c != 0x2014 && c != 0x201C && c != 0x201D;
}

void silence(void*, const char*) {}

// MuPDF keeps some state for the whole process, e.g. the allocator context HarfBuzz uses
// while shaping text for HTML and EPUB layout, which is set and cleared around each call.
// It guards that with these locks, which only work if every context shares them:
// documents are used on several threads at once (the window, page rendering, the
// full-text indexer). Without them, one thread cleared the context under another and
// MuPDF crashed in fz_free.
std::mutex g_mupdfLocks[FZ_LOCK_MAX];
void lockMupdf(void*, int lock) { g_mupdfLocks[lock].lock(); }
void unlockMupdf(void*, int lock) { g_mupdfLocks[lock].unlock(); }
fz_locks_context g_mupdfLockContext{nullptr, lockMupdf, unlockMupdf};

// Map Unicode mathematical alphanumerics (𝑧, 𝜙, ℰ, 𝟙 ...) to plain letters, as
// NFKC does in pdf.js, so selections and searches read like the visible text.
uint32_t foldMathChar(uint32_t c)
{
    if (c >= 0x1D400 && c <= 0x1D6A3) {
        uint32_t i = (c - 0x1D400) % 52;
        return i < 26 ? 'A' + i : 'a' + (i - 26);
    }
    if (c >= 0x1D6A8 && c <= 0x1D7C9) {
        static const uint32_t variants[] = {0x3B5, 0x3B8, 0x3BA, 0x3C6, 0x3C1, 0x3C0};
        uint32_t i = (c - 0x1D6A8) % 58;
        if (i < 25)
            return i == 17 ? 0x398 : 0x391 + i;
        if (i == 25)
            return 0x2207;
        if (i < 51)
            return 0x3B1 + (i - 26);
        if (i == 51)
            return 0x2202;
        return variants[i - 52];
    }
    if (c >= 0x1D7CE && c <= 0x1D7FF)
        return '0' + (c - 0x1D7CE) % 10;
    if (c >= 0x2100 && c <= 0x2134) {
        static const std::pair<uint32_t, char> letterlike[] = {
            {0x2102, 'C'}, {0x210A, 'g'}, {0x210B, 'H'}, {0x210C, 'H'}, {0x210D, 'H'}, {0x210E, 'h'},
            {0x2110, 'I'}, {0x2111, 'I'}, {0x2112, 'L'}, {0x2113, 'l'}, {0x2115, 'N'}, {0x2119, 'P'},
            {0x211A, 'Q'}, {0x211B, 'R'}, {0x211C, 'R'}, {0x211D, 'R'}, {0x2124, 'Z'}, {0x2128, 'Z'},
            {0x212C, 'B'}, {0x212D, 'C'}, {0x212F, 'e'}, {0x2130, 'E'}, {0x2131, 'F'}, {0x2133, 'M'},
            {0x2134, 'o'}};
        for (auto& [from, to] : letterlike)
            if (c == from)
                return (uint32_t)to;
    }
    return c;
}

std::string colorHex(int n, const float* c)
{
    float r = 1, g = 0.83f, b = 0;
    if (n == 1)
        r = g = b = c[0];
    else if (n == 3) {
        r = c[0];
        g = c[1];
        b = c[2];
    } else if (n == 4) {
        r = (1 - c[0]) * (1 - c[3]);
        g = (1 - c[1]) * (1 - c[3]);
        b = (1 - c[2]) * (1 - c[3]);
    }
    char buf[8];
    std::snprintf(buf, sizeof buf, "#%02x%02x%02x", (int)std::lround(r * 255), (int)std::lround(g * 255),
                  (int)std::lround(b * 255));
    return buf;
}

void parseColor(const std::string& hex, float rgb[3])
{
    unsigned v = 0xffd400;
    if (hex.size() == 7 && hex[0] == '#')
        v = (unsigned)std::strtoul(hex.c_str() + 1, nullptr, 16);
    rgb[0] = ((v >> 16) & 0xff) / 255.f;
    rgb[1] = ((v >> 8) & 0xff) / 255.f;
    rgb[2] = (v & 0xff) / 255.f;
}

} // namespace

// --- geometry ------------------------------------------------------------------------

Rect Rect::united(const Rect& o) const
{
    if (isEmpty())
        return o;
    if (o.isEmpty())
        return *this;
    return {std::min(x0, o.x0), std::min(y0, o.y0), std::max(x1, o.x1), std::max(y1, o.y1)};
}

Rect Rect::normalized() const { return {std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)}; }

std::string sortIndex(int pageIndex, int charOffset, float top)
{
    char buf[64];
    std::snprintf(buf, sizeof buf, "%05d|%06d|%05d", std::max(0, pageIndex), std::max(0, charOffset),
                  std::max(0, (int)std::floor(top)));
    return buf;
}

// --- PageText ------------------------------------------------------------------------

int PageText::hitTest(Point p, bool nearest) const
{
    for (size_t i = 0; i < chars.size(); ++i)
        if (chars[i].box.contains(p))
            return (int)i;
    if (!nearest || lines.empty())
        return -1;
    // Closest line (vertical distance first, then horizontal), then closest char in it.
    int bestLine = -1;
    float best = 1e9f;
    for (size_t l = 0; l < lines.size(); ++l) {
        auto& b = lines[l].box;
        float dy = p.y < b.y0 ? b.y0 - p.y : p.y > b.y1 ? p.y - b.y1 : 0;
        float dx = p.x < b.x0 ? b.x0 - p.x : p.x > b.x1 ? p.x - b.x1 : 0;
        float d = dy * 4 + dx;
        if (d < best) {
            best = d;
            bestLine = (int)l;
        }
    }
    auto& line = lines[bestLine];
    int bestChar = line.first;
    best = 1e9f;
    for (int i = line.first; i < line.first + line.count; ++i) {
        auto& b = chars[i].box;
        float cx = (b.x0 + b.x1) / 2;
        float d = std::fabs(cx - p.x);
        if (d < best) {
            best = d;
            bestChar = i;
        }
    }
    return bestChar;
}

Rect PageText::column(Point p) const
{
    std::vector<const TextLine*> near;
    for (auto& l : lines)
        if (!l.vertical && l.box.width() > 20 && l.box.x0 - 6 <= p.x && l.box.x1 + 6 >= p.x && std::abs((l.box.y0 + l.box.y1) / 2 - p.y) < 240)
            near.push_back(&l);
    if (near.empty())
        return {};
    // Where most of them begin (the more of it, the longer it is); a title over two columns is one of few
    std::map<int, float> begins;
    for (auto* l : near)
        begins[(int)std::lround(l->box.x0 / 4)] += l->box.width();
    const auto most = std::max_element(begins.begin(), begins.end(), [](auto& a, auto& b) { return a.second < b.second; });
    const float left = most->first * 4.0f - 2;
    std::vector<float> ends;
    for (auto* l : near)
        if (std::abs(l->box.x0 - left) < 24)
            ends.push_back(l->box.x1);
    std::sort(ends.begin(), ends.end());
    Rect out{left, p.y, ends[(ends.size() - 1) * 9 / 10], p.y};
    for (auto& l : lines)  // its other lines, also short ones, set in, or far from there
        if (!l.vertical && l.box.x0 > out.x0 - 24 && l.box.x1 < out.x1 + 24) {
            out.y0 = std::min(out.y0, l.box.y0);
            out.y1 = std::max(out.y1, l.box.y1);
        }
    return out;
}

std::string PageText::textOf(int from, int to) const
{
    if (from > to)
        std::swap(from, to);
    from = std::max(from, 0);
    to = std::min(to, (int)chars.size() - 1);
    std::string out;
    for (int i = from; i <= to; ++i) {
        if (i > from && chars[i].line != chars[i - 1].line) {
            uint32_t prev = chars[i - 1].c;
            uint32_t next = chars[i].c;
            bool hyphen = (prev == '-' || prev == 0xAD) && next < 0x80 && ascii::islower((int)next);
            if (hyphen) {
                while (!out.empty() && (out.back() == '-'))
                    out.pop_back();
                if (prev == 0xAD && out.size() >= 2)
                    out.erase(out.size() - 2);  // U+00AD is two bytes in UTF-8
            } else if (!out.empty() && out.back() != ' ') {
                out += ' ';
            }
        }
        if (chars[i].c == 0xAD && i < to && chars[i + 1].line == chars[i].line)
            continue;
        appendUtf8(out, chars[i].c);
    }
    return trim(out);
}

std::vector<Rect> PageText::rectsOf(int from, int to) const
{
    if (from > to)
        std::swap(from, to);
    std::vector<Rect> out;
    int curLine = -1;
    for (int i = std::max(from, 0); i <= to && i < (int)chars.size(); ++i) {
        auto& ch = chars[i];
        if (ch.line != curLine) {
            out.push_back(ch.box);
            curLine = ch.line;
        } else {
            out.back() = out.back().united(ch.box);
        }
    }
    return out;
}

std::pair<int, int> PageText::wordAt(int index) const
{
    if (index < 0 || index >= (int)chars.size())
        return {-1, -1};
    int line = chars[index].line;
    int a = index, b = index;
    if (!isWordChar(chars[index].c) || chars[index].c == ' ')
        return {index, index};
    while (a > 0 && chars[a - 1].line == line && isWordChar(chars[a - 1].c) && chars[a - 1].c != ' ')
        --a;
    while (b + 1 < (int)chars.size() && chars[b + 1].line == line && isWordChar(chars[b + 1].c) &&
           chars[b + 1].c != ' ')
        ++b;
    return {a, b};
}

std::pair<int, int> PageText::wordNear(Point p) const
{
    int index = hitTest(p, false);
    if (index < 0) {
        // (the characters' boxes leave a quarter of a paragraph uncovered, in some PDFs more
        // than half: between the lines, above and below the letters)
        index = hitTest(p, true);
        if (index < 0)
            return {-1, -1};
        auto& box = chars[index].box;
        float dx = p.x < box.x0 ? box.x0 - p.x : p.x > box.x1 ? p.x - box.x1 : 0;
        float dy = p.y < box.y0 ? box.y0 - p.y : p.y > box.y1 ? p.y - box.y1 : 0;
        if (dx > 5 || dy > std::max(5.f, 0.6f * box.height()))
            return {-1, -1};
    }
    auto inWord = [&](int i) {
        return i >= 0 && i < (int)chars.size() && chars[i].line == chars[index].line && chars[i].c != ' ' &&
               isWordChar(chars[i].c);
    };
    if (inWord(index))
        return wordAt(index);
    bool leftFirst = p.x < (chars[index].box.x0 + chars[index].box.x1) / 2;
    int first = leftFirst ? index - 1 : index + 1, second = leftFirst ? index + 1 : index - 1;
    if (inWord(first))
        return wordAt(first);
    if (inWord(second))
        return wordAt(second);
    return {-1, -1};
}

std::pair<int, int> PageText::lineAt(int index) const
{
    if (index < 0 || index >= (int)chars.size())
        return {-1, -1};
    auto& l = lines[chars[index].line];
    return {l.first, l.first + l.count - 1};
}

std::string PageText::utf8() const
{
    std::string out;
    for (size_t i = 0; i < chars.size(); ++i) {
        if (i > 0 && chars[i].line != chars[i - 1].line)
            out += '\n';
        appendUtf8(out, chars[i].c);
    }
    return out;
}

// --- Document ---------------------------------------------------------------------------

namespace {

// A document's numbered references: where each entry's line is, and where the list is
struct ReferenceList {
    struct Entry {
        int page = 0;
        Point at;
    };
    std::map<int, Entry> entries;
    int page = 0, at = 0;  // its first entry: the page, and its first character there
    int lastPage = 0, lastAt = 0;  // its last entry
};

} // namespace

// The letters of a page's links. A letter is a link's when its middle is in the link's box, or
// when it stands in line with such ones, within the box's length: some boxes are not as high as
// the text (arXiv's, of the line up the side of a paper's first page, covers half of it).
struct LinkText {
    struct Line {  // letters on one base line: its direction, its distance from the origin, their size
        float dx = 1, dy = 0, off = 0, size = 0;
    };
    struct One {
        Rect box;
        std::vector<Line> lines;
        Rect letters;           // where they are; empty: it has none (a picture's)
        bool coloured = false;  // letters of it have a colour of their own
    };
    std::vector<One> links;
};

struct Document::Impl {
    fz_context* ctx = nullptr;
    size_t cache = 0;  // the most of its store
    fz_document* doc = nullptr;
    pdf_document* pdf = nullptr;
    std::map<int, fz_page*> pages;
    std::list<int> lru;
    std::list<std::pair<int, fz_display_list*>> drawings;  // the last used first
    std::map<int, PageText> texts;
    std::map<int, fz_matrix> pdfToPage;
    std::optional<std::vector<ReferenceList>> references;  // (found once, see citationLinks)
    std::map<int, LinkText> linkTexts;                     // of pages rendered with their links marked

    ~Impl()
    {
        if (!ctx)
            return;
        dropDrawings();
        for (auto& [n, p] : pages)
            fz_drop_page(ctx, p);
        fz_drop_document(ctx, doc);
        fz_drop_context(ctx);
    }

    void dropDrawings()
    {
        for (auto& [n, list] : drawings)
            fz_drop_display_list(ctx, list);
        drawings.clear();
    }

    [[noreturn]] void fail(const std::string& what)
    {
        throw Error(what + ": " + fz_caught_message(ctx));
    }
};

std::unique_ptr<Document> Document::open(const fs::path& path, size_t cache)
{
    std::unique_ptr<Document> d(new Document);
    d->path_ = path;
    d->d_ = std::make_unique<Impl>();
    auto& im = *d->d_;
    im.ctx = fz_new_context(nullptr, &g_mupdfLockContext, cache);
    im.cache = cache;
    if (!im.ctx)
        throw Error("cannot initialise MuPDF");
    fz_set_warning_callback(im.ctx, silence, nullptr);
    fz_set_error_callback(im.ctx, silence, nullptr);
    std::string file = pathString(path);
    fz_document* doc = nullptr;
    int pages = 0;
    bool failed = false;
    fz_var(doc);
    fz_var(pages);
    fz_try(im.ctx)
    {
        fz_register_document_handlers(im.ctx);
        doc = fz_open_document(im.ctx, file.c_str());
        if (!fz_needs_password(im.ctx, doc))
            pages = fz_count_pages(im.ctx, doc);
    }
    fz_catch(im.ctx)
    {
        failed = true;
    }
    if (failed) {
        if (doc)
            fz_drop_document(im.ctx, doc);
        im.fail("cannot open " + file);
    }
    im.doc = doc;
    im.pdf = pdf_specifics(im.ctx, doc);
    d->pageCount_ = pages;
    return d;
}

Document::~Document() = default;

bool Document::isPdf() const { return d_->pdf != nullptr; }

bool Document::needsPassword() const { return fz_needs_password(d_->ctx, d_->doc) && pageCount_ == 0; }

bool Document::authenticate(const std::string& password)
{
    if (!fz_authenticate_password(d_->ctx, d_->doc, password.c_str()))
        return false;
    int pages = 0;
    fz_var(pages);
    fz_try(d_->ctx) { pages = fz_count_pages(d_->ctx, d_->doc); }
    fz_catch(d_->ctx) { pages = 0; }
    pageCount_ = pages;
    return true;
}

void* Document::loadPage(int n)
{
    auto& im = *d_;
    if (n < 0 || n >= pageCount_)
        throw Error("page out of range");
    auto it = im.pages.find(n);
    if (it != im.pages.end()) {
        im.lru.remove(n);
        im.lru.push_front(n);
        return it->second;
    }
    fz_page* page = nullptr;
    bool failed = false;
    fz_var(page);
    fz_try(im.ctx) { page = fz_load_page(im.ctx, im.doc, n); }
    fz_catch(im.ctx) { failed = true; }
    if (failed)
        im.fail("cannot load page " + std::to_string(n + 1));
    im.pages[n] = page;
    im.lru.push_front(n);
    while (im.lru.size() > kPageCache) {
        int old = im.lru.back();
        im.lru.pop_back();
        fz_drop_page(im.ctx, im.pages[old]);
        im.pages.erase(old);
    }
    return page;
}

void Document::releaseMemory()
{
    auto& im = *d_;
    im.dropDrawings();
    for (auto& [n, p] : im.pages)
        fz_drop_page(im.ctx, p);
    im.pages.clear();
    im.lru.clear();
    im.texts.clear();
    im.linkTexts.clear();
    fz_empty_store(im.ctx);
}

Size Document::pageSize(int n)
{
    auto* page = (fz_page*)loadPage(n);
    fz_rect r = fz_empty_rect;
    fz_try(d_->ctx) { r = fz_bound_page(d_->ctx, page); }
    fz_catch(d_->ctx) { r = fz_make_rect(0, 0, 612, 792); }
    return {r.x1 - r.x0, r.y1 - r.y0};
}

std::string Document::pageLabel(int n)
{
    auto* page = (fz_page*)loadPage(n);
    char buf[64] = {0};
    fz_try(d_->ctx) { fz_page_label(d_->ctx, page, buf, sizeof buf); }
    fz_catch(d_->ctx) { buf[0] = 0; }
    return buf[0] ? std::string(buf) : std::to_string(n + 1);
}

std::string Document::metadata(const std::string& key)
{
    char buf[1024] = {0};
    int n = -1;
    fz_var(n);
    fz_try(d_->ctx) { n = fz_lookup_metadata(d_->ctx, d_->doc, key.c_str(), buf, sizeof buf); }
    fz_catch(d_->ctx) { n = -1; }
    return n > 0 ? std::string(buf) : std::string();
}

// --- the text of links -----------------------------------------------------------------------

namespace {

// (seen beside black, and quiet: 5.9 to 1 on white)
constexpr float kLinkBlue[3] = {38 / 255.f, 101 / 255.f, 171 / 255.f};

// What marks the links while a page is drawn: the draw device's own functions, called with the
// text of links apart from the rest. MuPDF's callbacks have no pointer to pass: one a thread.
struct LinkPainter {
    LinkText* text = nullptr;
    fz_pixmap* darkenOn = nullptr;  // text in light colours darkened, where this is white
    float scale = 1;
    bool looking = false;    // only which letters are links', and whether they are coloured
    bool measuring = false;  // then: where all of each link's letters are
    void (*fill)(fz_context*, fz_device*, const fz_text*, fz_matrix, fz_colorspace*, const float*, float, fz_color_params) = nullptr;
    void (*stroke)(fz_context*, fz_device*, const fz_text*, const fz_stroke_state*, fz_matrix, fz_colorspace*, const float*, float,
                   fz_color_params) = nullptr;
};
thread_local LinkPainter* t_links = nullptr;

LinkText::One* linkOf(fz_context* ctx, const fz_text_span* span, const fz_text_item& item, fz_matrix ctm)
{
    if (item.gid < 0)
        return nullptr;
    auto& p = *t_links;
    fz_matrix trm = span->trm;
    trm.e = item.x;
    trm.f = item.y;
    trm = fz_concat(trm, ctm);
    fz_rect r = fz_bound_glyph(ctx, span->font, item.gid, trm);
    if (fz_is_empty_rect(r))
        r = fz_make_rect(trm.e, trm.f, trm.e, trm.f);  // (a space)
    Point middle{(r.x0 + r.x1) / 2 / p.scale, (r.y0 + r.y1) / 2 / p.scale};
    LinkText::Line line;
    float length = std::hypot(trm.a, trm.b);
    if (length > 0) {
        line.dx = trm.a / length;
        line.dy = trm.b / length;
    }
    line.off = (trm.f * line.dx - trm.e * line.dy) / p.scale;
    line.size = fz_matrix_expansion(trm) / p.scale;
    auto alike = [&](const LinkText::Line& l) {
        return std::abs(l.dx - line.dx) + std::abs(l.dy - line.dy) < 0.02f && std::abs(l.off - line.off) < 0.1f * l.size &&
               std::abs(l.size - line.size) < 0.35f * l.size;
    };
    for (auto& link : p.text->links)
        if (link.box.contains(middle)) {
            if (p.looking && std::none_of(link.lines.begin(), link.lines.end(), alike))
                link.lines.push_back(line);
            return &link;
        }
    if (p.looking && !p.measuring)
        return nullptr;
    for (auto& link : p.text->links)
        if (std::any_of(link.lines.begin(), link.lines.end(), alike)) {
            auto& b = link.box;
            auto along = [&](float x, float y) { return x * line.dx + y * line.dy; };
            float ends[] = {along(b.x0, b.y0), along(b.x1, b.y0), along(b.x0, b.y1), along(b.x1, b.y1)};
            float at = along(middle.x, middle.y);
            if (at >= *std::min_element(ends, ends + 4) && at <= *std::max_element(ends, ends + 4))
                return &link;
        }
    return nullptr;
}

bool isColoured(const float* rgb) { return std::max({rgb[0], rgb[1], rgb[2]}) - std::min({rgb[0], rgb[1], rgb[2]}) > 0.24f; }

// (white or light text, as on a dark box, stays as it is: blue it would not be read there)
bool isLight(const float* rgb) { return 0.299f * rgb[0] + 0.587f * rgb[1] + 0.114f * rgb[2] > 0.62f; }

// `rgb` as dark as it takes to be read on white (3.6 to 1), its hue kept
void darkened(float* rgb)
{
    auto linear = [](float v) { return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); };
    auto shine = [&](float by) { return 0.2126f * linear(rgb[0] * by) + 0.7152f * linear(rgb[1] * by) + 0.0722f * linear(rgb[2] * by); };
    constexpr float most = 1.05f / 3.6f - 0.05f;
    if (shine(1) <= most)
        return;
    float low = 0, high = 1;
    for (int i = 0; i < 10; ++i) {
        float mid = (low + high) / 2;
        (shine(mid) > most ? high : low) = mid;
    }
    for (int i = 0; i < 3; ++i)
        rgb[i] *= low;
}

// Whether the first letter of a text is on white (as far as the page is drawn yet)
bool onWhite(fz_context* ctx, const fz_text* text, fz_matrix ctm, fz_pixmap* pix)
{
    fz_rect r = fz_bound_text(ctx, text, nullptr, ctm);
    int x = (int)std::floor(r.x0) - 1 - pix->x, y = (int)((r.y0 + r.y1) / 2) - pix->y;
    if (r.x1 < pix->x || r.y1 < pix->y || r.x0 >= pix->x + pix->w || r.y0 >= pix->y + pix->h || pix->n < 3 || pix->w < 1 || pix->h < 1)
        return true;
    x = std::clamp(x, 0, pix->w - 1);  // (a part of the page: what of it is there)
    y = std::clamp(y, 0, pix->h - 1);
    auto* px = pix->samples + (ptrdiff_t)y * pix->stride + (ptrdiff_t)x * pix->n;
    return std::min({px[0], px[1], px[2]}) > 200;
}

void drawLinkedText(fz_context* ctx, fz_device* dev, const fz_text* text, const fz_stroke_state* pen, fz_matrix ctm, fz_colorspace* cs,
                    const float* color, float alpha, fz_color_params params)
{
    auto& p = *t_links;
    auto draw = [&](const fz_text* t, fz_colorspace* space, const float* c) {
        if (pen)
            p.stroke(ctx, dev, t, pen, ctm, space, c, alpha, params);
        else
            p.fill(ctx, dev, t, ctm, space, c, alpha, params);
    };
    float rgb[3] = {0, 0, 0};
    if (cs)
        fz_convert_color(ctx, cs, color, fz_device_rgb(ctx), rgb, nullptr, params);
    const bool coloured = isColoured(rgb), light = !coloured && isLight(rgb);
    if (p.looking) {
        for (auto* span = text->head; span; span = span->next)
            for (int i = 0; i < span->len; ++i) {
                auto* link = linkOf(ctx, span, span->items[i], ctm);
                if (link && coloured)
                    link->coloured = true;
                if (!link || !p.measuring || span->items[i].gid < 0)
                    continue;
                fz_matrix trm = span->trm;
                trm.e = span->items[i].x;
                trm.f = span->items[i].y;
                fz_rect r = fz_bound_glyph(ctx, span->font, span->items[i].gid, fz_concat(trm, ctm));
                if (!fz_is_empty_rect(r))
                    link->letters = link->letters.isEmpty() ? toRect(r) : toRect(fz_union_rect(toFz(link->letters), r));
            }
        return;
    }
    if (coloured && p.darkenOn && onWhite(ctx, text, ctm, p.darkenOn)) {
        darkened(rgb);
        draw(text, fz_device_rgb(ctx), rgb);
        return;
    }
    if (coloured || light || !p.text) {
        draw(text, cs, color);
        return;
    }
    // the letters of links in blue, and the others (a link with coloured letters keeps its colours)
    fz_text* parts[2] = {nullptr, nullptr};
    enum { Other, Blue };
    fz_try(ctx)
    {
        for (auto& part : parts)
            part = fz_new_text(ctx);
        for (auto* span = text->head; span; span = span->next)
            for (int i = 0; i < span->len; ++i) {
                auto& item = span->items[i];
                auto* link = linkOf(ctx, span, item, ctm);
                fz_matrix trm = span->trm;
                trm.e = item.x;
                trm.f = item.y;
                fz_show_glyph_aux(ctx, parts[link && !link->coloured ? Blue : Other], span->font, trm, item.adv, item.gid, item.ucs,
                                  item.cid, span->wmode, span->bidi_level, (fz_bidi_direction)span->markup_dir,
                                  (fz_text_language)span->language);
            }
        if (!parts[Blue]->head) {
            draw(text, cs, color);
        } else {
            if (parts[Other]->head)
                draw(parts[Other], cs, color);
            draw(parts[Blue], fz_device_rgb(ctx), kLinkBlue);
        }
    }
    fz_always(ctx)
    {
        for (auto* part : parts)
            fz_drop_text(ctx, part);
    }
    fz_catch(ctx) { fz_rethrow(ctx); }
}

void linkedFillText(fz_context* ctx, fz_device* dev, const fz_text* text, fz_matrix ctm, fz_colorspace* cs, const float* color,
                    float alpha, fz_color_params params)
{
    drawLinkedText(ctx, dev, text, nullptr, ctm, cs, color, alpha, params);
}

void linkedStrokeText(fz_context* ctx, fz_device* dev, const fz_text* text, const fz_stroke_state* pen, fz_matrix ctm,
                      fz_colorspace* cs, const float* color, float alpha, fz_color_params params)
{
    drawLinkedText(ctx, dev, text, pen, ctm, cs, color, alpha, params);
}

} // namespace

// Which letters of a page are its links', found once.
LinkText* Document::linkText(int n)
{
    if (auto it = d_->linkTexts.find(n); it != d_->linkTexts.end())
        return &it->second;
    LinkText found;
    for (auto& link : links(n))
        if (!link.rect.isEmpty())
            found.links.push_back({link.rect, {}, {}, false});
    if (!found.links.empty()) {
        auto* page = (fz_page*)loadPage(n);
        auto ctx = d_->ctx;
        LinkPainter painter;
        painter.text = &found;
        painter.looking = true;
        fz_device* dev = nullptr;
        fz_var(dev);
        t_links = &painter;
        fz_try(ctx)
        {
            for (bool measuring : {false, true}) {
                painter.measuring = measuring;
                dev = fz_new_derived_device(ctx, fz_device);  // (of all there is on the page, the text)
                dev->fill_text = linkedFillText;
                dev->stroke_text = linkedStrokeText;
                fz_run_page_contents(ctx, page, dev, fz_identity, nullptr);
                fz_close_device(ctx, dev);
                fz_drop_device(ctx, dev);
                dev = nullptr;
            }
        }
        fz_always(ctx)
        {
            t_links = nullptr;
            fz_drop_device(ctx, dev);
        }
        fz_catch(ctx) { found.links.clear(); }  // (a damaged page: its links as they are)
    }
    return &(d_->linkTexts[n] = std::move(found));
}

Rect Document::linkLetters(int n, const Rect& box)
{
    for (auto& link : linkText(n)->links)
        if (link.box.x0 == box.x0 && link.box.y0 == box.y0 && link.box.x1 == box.x1 && link.box.y1 == box.y1)
            return link.letters.isEmpty() ? box : link.letters;
    return box;
}

void* Document::drawingOf(int n)
{
    auto& im = *d_;
    for (auto it = im.drawings.begin(); it != im.drawings.end(); ++it)
        if (it->first == n) {
            im.drawings.splice(im.drawings.begin(), im.drawings, it);
            return it->second;
        }
    auto* page = (fz_page*)loadPage(n);
    auto ctx = im.ctx;
    fz_display_list* list = nullptr;
    fz_device* dev = nullptr;
    fz_var(list);
    fz_var(dev);
    fz_try(ctx)
    {
        list = fz_new_display_list(ctx, fz_bound_page(ctx, page));
        dev = fz_new_list_device(ctx, list);
        fz_run_page_contents(ctx, page, dev, fz_identity, nullptr);
        fz_run_page_widgets(ctx, page, dev, fz_identity, nullptr);
        fz_close_device(ctx, dev);
    }
    fz_always(ctx) { fz_drop_device(ctx, dev); }
    fz_catch(ctx)
    {
        fz_drop_display_list(ctx, list);
        return nullptr;  // (a damaged page: as far as it is drawn from the page itself)
    }
    im.drawings.emplace_front(n, list);
    while (im.drawings.size() > kDrawingsKept) {
        fz_drop_display_list(ctx, im.drawings.back().second);
        im.drawings.pop_back();
    }
    return list;
}

Image Document::renderClip(int n, float scale, const Rect& clip, bool markLinks, bool darkenText)
{
    auto* page = (fz_page*)loadPage(n);
    auto ctx = d_->ctx;
    fz_irect box = fz_empty_irect;
    fz_var(box);
    fz_try(ctx) { box = fz_round_rect(fz_transform_rect(clip.isEmpty() ? fz_bound_page(ctx, page) : toFz(clip), fz_scale(scale, scale))); }
    fz_catch(ctx) { d_->fail("cannot render page " + std::to_string(n + 1)); }
    LinkText* links = markLinks ? linkText(n) : nullptr;
    loadPage(n);  // (kept, as draw() needs it)
    return draw(ctx, *d_, n, scale, {box.x0, box.y0, box.x1, box.y1}, nullptr, links, darkenText);
}

namespace {

// A picture on a page that is drawn in parts is decoded whole, once, and MuPDF's store has it for the
// next part: for a part it decodes only what is in that (of a PNG, all that is before it) and keeps
// only that, 60 ms each time for a large one.
thread_local double t_mostWhole = 0;  // bytes
thread_local void (*t_fillImage)(fz_context*, fz_device*, fz_image*, fz_matrix, float, fz_color_params) = nullptr;

void fillWholeImage(fz_context* ctx, fz_device* dev, fz_image* image, fz_matrix ctm, float alpha, fz_color_params params)
{
    // (as large as MuPDF decodes it for that size: halved while it stays larger)
    const double across = std::hypot(ctm.a, ctm.b), down = std::hypot(ctm.c, ctm.d);
    int halved = 0;
    while (halved < 6 && (image->w >> (halved + 1)) >= int(across) + 2 && (image->h >> (halved + 1)) >= int(down) + 2)
        ++halved;
    if (!image->scalable && !image->decoded && double(image->w >> halved) * (image->h >> halved) * image->n < t_mostWhole) {
        static std::mutex one;  // (the threads that draw the page's parts: the first decodes it)
        std::lock_guard lock(one);
        fz_matrix size = ctm;
        fz_pixmap* whole = nullptr;
        fz_var(whole);
        fz_try(ctx) { whole = fz_get_pixmap_from_image(ctx, image, nullptr, &size, nullptr, nullptr); }
        fz_always(ctx) { fz_drop_pixmap(ctx, whole); }
        fz_catch(ctx) { fz_report_error(ctx); }  // (then as it does it)
    }
    t_fillImage(ctx, dev, image, ctm, alpha, params);
}

} // namespace

Image Document::renderPart(int n, float scale, int x0, int y0, int x1, int y1, bool markLinks, bool darkenText)
{
    auto* drawing = drawingOf(n);
    return draw(d_->ctx, *d_, n, scale, {x0, y0, x1, y1}, drawing, markLinks ? linkText(n) : nullptr, darkenText);
}

bool Document::prepareParts(int n, bool markLinks)
{
    if (markLinks)
        linkText(n);
    return drawingOf(n) != nullptr;
}

Image Document::renderPrepared(int n, float scale, int x0, int y0, int x1, int y1, bool markLinks, bool darkenText) const
{
    auto& im = *d_;
    if (im.drawings.empty() || im.drawings.front().first != n)
        throw Error("page not prepared");
    LinkText* links = nullptr;
    if (markLinks)
        if (auto it = im.linkTexts.find(n); it != im.linkTexts.end())
            links = &it->second;
    // (a context of its own; what it shares with the document's is behind g_mupdfLocks)
    struct Context {
        fz_context* ctx;
        ~Context() { fz_drop_context(ctx); }
    } own{fz_clone_context(im.ctx)};
    if (!own.ctx)
        throw Error("cannot initialise MuPDF");
    return draw(own.ctx, im, n, scale, {x0, y0, x1, y1}, im.drawings.front().second, links, darkenText);
}

Image Document::draw(void* context, Impl& im, int n, float scale, const int (&box)[4], void* drawing, LinkText* links, bool darkenText)
{
    LinkPainter painter;
    if (links && !links->links.empty())
        painter.text = links;
    painter.scale = scale;
    auto ctx = (fz_context*)context;
    Image img;  // (drawn right into it)
    img.width = std::max(0, box[2] - box[0]);
    img.height = std::max(0, box[3] - box[1]);
    img.stride = img.width * 3;
    img.pixels.resize(size_t(img.stride) * img.height);
    fz_pixmap* pix = nullptr;
    fz_device* dev = nullptr;
    bool failed = false;
    fz_var(pix);
    fz_var(dev);
    fz_try(ctx)
    {
        fz_matrix ctm = fz_scale(scale, scale);
        fz_irect bbox = fz_make_irect(box[0], box[1], box[2], box[3]);
        pix = fz_new_pixmap_with_bbox_and_data(ctx, fz_device_rgb(ctx), bbox, nullptr, 0, img.pixels.data());
        fz_clear_pixmap_with_value(ctx, pix, 0xff);
        dev = fz_new_draw_device(ctx, fz_identity, pix);
        if (darkenText)
            painter.darkenOn = pix;
        if (painter.text || painter.darkenOn) {
            painter.fill = dev->fill_text;
            painter.stroke = dev->stroke_text;
            dev->fill_text = linkedFillText;
            dev->stroke_text = linkedStrokeText;
            t_links = &painter;
        }
        if (drawing) {
            t_mostWhole = double(im.cache) * 0.75;
            t_fillImage = dev->fill_image;
            dev->fill_image = fillWholeImage;
            fz_run_display_list(ctx, (fz_display_list*)drawing, dev, ctm, fz_rect_from_irect(bbox), nullptr);
        } else {
            auto* page = im.pages.at(n);
            fz_run_page_contents(ctx, page, dev, ctm, nullptr);
            fz_run_page_widgets(ctx, page, dev, ctm, nullptr);
        }
        fz_close_device(ctx, dev);
    }
    fz_always(ctx)
    {
        t_links = nullptr;
        fz_drop_device(ctx, dev);
    }
    fz_catch(ctx) { failed = true; }
    if (failed) {
        fz_drop_pixmap(ctx, pix);
        throw Error("cannot render page " + std::to_string(n + 1) + ": " + fz_caught_message(ctx));
    }
    fz_drop_pixmap(ctx, pix);
    return img;
}

Image Document::render(int n, float scale, bool markLinks, bool darkenText)
{
    return renderClip(n, scale, Rect{}, markLinks, darkenText);
}

namespace {

// A device that records where images are drawn, cut to the clipping in effect.
// fz_new_derived_device() hands out raw zeroed memory, so the containers live outside.
struct ImageBoxDevice {
    fz_device super;
    std::vector<fz_rect>* boxes;  // of images; of paths, when it is those that are asked for
    std::vector<fz_rect>* clips;  // each entry: the intersection of all clips so far
    int tiles;                    // inside a pattern
    int masking;                  // drawing a soft mask, not the page
};

ImageBoxDevice* ib(fz_device* dev) { return reinterpret_cast<ImageBoxDevice*>(dev); }
fz_rect currentClip(ImageBoxDevice* d) { return d->clips->empty() ? fz_infinite_rect : d->clips->back(); }
void pushClip(fz_device* dev, fz_rect r) { ib(dev)->clips->push_back(fz_intersect_rect(r, currentClip(ib(dev)))); }

void ibClipPath(fz_context* ctx, fz_device* dev, const fz_path* path, int, fz_matrix ctm, fz_rect)
{
    pushClip(dev, fz_bound_path(ctx, path, nullptr, ctm));
}
void ibClipStrokePath(fz_context* ctx, fz_device* dev, const fz_path* path, const fz_stroke_state* stroke,
                      fz_matrix ctm, fz_rect)
{
    pushClip(dev, fz_bound_path(ctx, path, stroke, ctm));
}
void ibClipText(fz_context* ctx, fz_device* dev, const fz_text* text, fz_matrix ctm, fz_rect)
{
    pushClip(dev, fz_bound_text(ctx, text, nullptr, ctm));
}
void ibClipStrokeText(fz_context* ctx, fz_device* dev, const fz_text* text, const fz_stroke_state* stroke,
                      fz_matrix ctm, fz_rect)
{
    pushClip(dev, fz_bound_text(ctx, text, stroke, ctm));
}
void ibClipImageMask(fz_context*, fz_device* dev, fz_image*, fz_matrix ctm, fz_rect)
{
    pushClip(dev, fz_transform_rect(fz_unit_rect, ctm));
}
void ibPopClip(fz_context*, fz_device* dev)
{
    if (!ib(dev)->clips->empty())
        ib(dev)->clips->pop_back();
}
void ibBeginMask(fz_context*, fz_device* dev, fz_rect area, int, fz_colorspace*, const float*, fz_color_params)
{
    pushClip(dev, area);  // popped by the pop_clip that ends the masked content
    ++ib(dev)->masking;
}
void ibEndMask(fz_context*, fz_device* dev, fz_function*) { --ib(dev)->masking; }
int ibBeginTile(fz_context*, fz_device* dev, fz_rect, fz_rect, float, float, fz_matrix, int, int)
{
    ++ib(dev)->tiles;
    return 0;
}
void ibEndTile(fz_context*, fz_device* dev) { --ib(dev)->tiles; }
void ibFillImage(fz_context*, fz_device* dev, fz_image*, fz_matrix ctm, float alpha, fz_color_params)
{
    auto* d = ib(dev);
    if (d->tiles > 0 || d->masking > 0 || alpha < 0.5f)
        return;
    fz_rect r = fz_intersect_rect(fz_transform_rect(fz_unit_rect, ctm), currentClip(d));
    if (!fz_is_empty_rect(r))
        d->boxes->push_back(r);
}

void ibPath(fz_device* dev, fz_rect r)
{
    auto* d = ib(dev);
    if (d->tiles > 0 || d->masking > 0)
        return;
    // (a line has no height or width of its own)
    r = fz_intersect_rect(fz_expand_rect(r, 0.25f), currentClip(d));
    if (!fz_is_empty_rect(r))
        d->boxes->push_back(r);
}
void ibFillPath(fz_context* ctx, fz_device* dev, const fz_path* path, int, fz_matrix ctm, fz_colorspace*, const float*, float alpha, fz_color_params)
{
    if (alpha > 0.02f)
        ibPath(dev, fz_bound_path(ctx, path, nullptr, ctm));
}
void ibStrokePath(fz_context* ctx, fz_device* dev, const fz_path* path, const fz_stroke_state* stroke, fz_matrix ctm, fz_colorspace*, const float*,
                  float alpha, fz_color_params)
{
    if (alpha > 0.02f)
        ibPath(dev, fz_bound_path(ctx, path, stroke, ctm));
}
void ibFillShade(fz_context* ctx, fz_device* dev, fz_shade* shade, fz_matrix ctm, float, fz_color_params)
{
    ibPath(dev, fz_bound_shade(ctx, shade, ctm));
}

} // namespace

std::vector<Rect> Document::imageRects(int n) { return boxesOn(n, false); }
std::vector<Rect> Document::drawnRects(int n) { return boxesOn(n, true); }

std::vector<Rect> Document::boxesOn(int n, bool paths)
{
    auto* page = (fz_page*)loadPage(n);
    auto ctx = d_->ctx;
    std::vector<fz_rect> boxes, clips;
    fz_device* dev = nullptr;
    bool failed = false;
    fz_rect bound = fz_empty_rect;
    fz_var(dev);
    fz_try(ctx)
    {
        bound = fz_bound_page(ctx, page);
        auto* d = fz_new_derived_device(ctx, ImageBoxDevice);
        dev = &d->super;
        d->boxes = &boxes;
        d->clips = &clips;
        dev->clip_path = ibClipPath;
        dev->clip_stroke_path = ibClipStrokePath;
        dev->clip_text = ibClipText;
        dev->clip_stroke_text = ibClipStrokeText;
        dev->clip_image_mask = ibClipImageMask;
        dev->pop_clip = ibPopClip;
        dev->begin_mask = ibBeginMask;
        dev->end_mask = ibEndMask;
        dev->begin_tile = ibBeginTile;
        dev->end_tile = ibEndTile;
        if (paths) {
            dev->fill_path = ibFillPath;
            dev->stroke_path = ibStrokePath;
            dev->fill_shade = ibFillShade;
        } else {
            dev->fill_image = ibFillImage;
        }
        fz_run_page_contents(ctx, page, dev, fz_identity, nullptr);
        fz_close_device(ctx, dev);
    }
    fz_always(ctx) { fz_drop_device(ctx, dev); }
    fz_catch(ctx) { failed = true; }
    std::vector<Rect> out;
    if (failed)
        return out;
    for (auto& b : boxes) {
        fz_rect r = fz_intersect_rect(b, bound);
        if (!fz_is_empty_rect(r))
            out.push_back({r.x0 - bound.x0, r.y0 - bound.y0, r.x1 - bound.x0, r.y1 - bound.y0});
    }
    return out;
}

const PageText& Document::text(int n)
{
    auto it = d_->texts.find(n);
    if (it != d_->texts.end())
        return it->second;
    auto* page = (fz_page*)loadPage(n);
    auto ctx = d_->ctx;
    fz_stext_page* st = nullptr;
    fz_var(st);
    fz_try(ctx)
    {
        fz_stext_options opts;
        fz_init_stext_options(ctx, &opts);
        opts.flags = FZ_STEXT_CLIP;
        st = fz_new_stext_page_from_page(ctx, page, &opts);
    }
    fz_catch(ctx) { st = nullptr; }
    PageText pt;
    if (st) {
        int block = 0;
        for (fz_stext_block* b = st->first_block; b; b = b->next, ++block) {
            if (b->type != FZ_STEXT_BLOCK_TEXT)
                continue;
            for (fz_stext_line* l = b->u.t.first_line; l; l = l->next) {
                TextLine line;
                line.box = toRect(l->bbox);
                line.first = (int)pt.chars.size();
                line.vertical = l->wmode != 0;
                line.block = block;
                int lineIndex = (int)pt.lines.size();
                for (fz_stext_char* c = l->first_char; c; c = c->next)
                    pt.chars.push_back({foldMathChar((uint32_t)c->c), toRect(fz_rect_from_quad(c->quad)), lineIndex, c->size});
                line.count = (int)pt.chars.size() - line.first;
                if (line.count > 0)
                    pt.lines.push_back(line);
            }
        }
        fz_drop_stext_page(ctx, st);
    }
    return d_->texts.emplace(n, std::move(pt)).first->second;
}

std::string Document::pageText(int n) { return text(n).utf8(); }

std::string Document::fullText(int maxPages, const std::atomic<bool>* stop)
{
    std::string out;
    int count = maxPages > 0 ? std::min(maxPages, pageCount_) : pageCount_;
    for (int i = 0; i < count && !(stop && *stop); ++i) {
        try {
            out += pageText(i);
        } catch (const std::exception&) {
        }
        out += "\n\f\n";  // (after each, one that cannot be read too: they are counted by these)
        d_->texts.erase(i);  // indexing reads every page once; don't keep it all
    }
    return out;
}

std::vector<std::vector<Rect>> Document::search(int n, const std::string& needle, int maxHits, bool caseSensitive)
{
    std::vector<std::vector<Rect>> hits;
    if (needle.empty())
        return hits;
    auto* page = (fz_page*)loadPage(n);
    std::vector<fz_quad> quads((size_t)maxHits);
    std::vector<int> marks((size_t)maxHits);
    int count = 0;
    fz_var(count);
    fz_try(d_->ctx)
    {
        count = caseSensitive ? fz_match_page(d_->ctx, page, needle.c_str(), marks.data(), quads.data(), maxHits,
                                              FZ_SEARCH_EXACT)
                              : fz_search_page(d_->ctx, page, needle.c_str(), marks.data(), quads.data(), maxHits);
    }
    fz_catch(d_->ctx) { count = 0; }
    for (int i = 0; i < count; ++i) {
        if (marks[i] || hits.empty())
            hits.emplace_back();
        hits.back().push_back(toRect(fz_rect_from_quad(quads[i])));
    }
    return hits;
}

static int pageNumber(fz_context* ctx, fz_document* doc, fz_location loc)
{
    int page = -1;
    fz_var(page);
    fz_try(ctx) { page = loc.page >= 0 ? fz_page_number_from_location(ctx, doc, loc) : -1; }
    fz_catch(ctx) { page = -1; }
    return page;
}

static void convertOutline(fz_context* ctx, fz_document* doc, fz_outline* o, std::vector<OutlineEntry>& out)
{
    for (; o; o = o->next) {
        OutlineEntry e;
        e.title = o->title ? o->title : "";
        e.uri = o->uri ? o->uri : "";
        e.y = o->y;
        e.page = pageNumber(ctx, doc, o->page);
        convertOutline(ctx, doc, o->down, e.children);
        out.push_back(std::move(e));
    }
}

std::vector<OutlineEntry> Document::outline()
{
    std::vector<OutlineEntry> out;
    fz_outline* o = nullptr;
    fz_var(o);
    fz_try(d_->ctx) { o = fz_load_outline(d_->ctx, d_->doc); }
    fz_catch(d_->ctx) { o = nullptr; }
    if (o) {
        convertOutline(d_->ctx, d_->doc, o, out);
        fz_drop_outline(d_->ctx, o);
    }
    return out;
}

static int resolveLink(fz_context* ctx, fz_document* doc, const char* uri, float* y, float* x = nullptr)
{
    float ignored = 0;
    fz_location loc = fz_make_location(-1, -1);
    fz_var(loc);
    fz_try(ctx) { loc = fz_resolve_link(ctx, doc, uri, x ? x : &ignored, y); }
    fz_catch(ctx) { return -1; }
    return pageNumber(ctx, doc, loc);
}

std::vector<Link> Document::links(int n)
{
    std::vector<Link> out;
    auto* page = (fz_page*)loadPage(n);
    auto ctx = d_->ctx;
    fz_link* links = nullptr;
    fz_var(links);
    fz_try(ctx) { links = fz_load_links(ctx, page); }
    fz_catch(ctx) { links = nullptr; }
    for (fz_link* l = links; l; l = l->next) {
        Link link;
        link.rect = toRect(l->rect);
        link.uri = l->uri ? l->uri : "";
        if (l->uri && !fz_is_external_link(ctx, l->uri))
            link.page = resolveLink(ctx, d_->doc, l->uri, &link.y, &link.x);
        out.push_back(std::move(link));
    }
    fz_drop_link(ctx, links);
    try {
        auto cited = citationLinks(n, out);
        out.insert(out.end(), cited.begin(), cited.end());
    } catch (const std::exception&) {
        // (the file's links, then)
    }
    return out;
}

// "REFERENCES", "VII. References", "R EFERENCES" (small capitals, spaced apart in the text)
bool isReferencesHeading(const PageText& text, const TextLine& line)
{
    if (line.count > 40)
        return false;
    std::string letters;
    for (int i = line.first; i < line.first + line.count; ++i)
        if (uint32_t c = text.chars[i].c; c < 128 && ascii::isalpha((int)c))
            letters += (char)ascii::tolower((int)c);
    letters.erase(0, letters.find_first_not_of("ivx"));  // (a section's number)
    return letters == "references" || letters == "bibliography" || letters == "referencesandnotes" ||
           letters == "literaturecited";
}

// --- citations -------------------------------------------------------------------------------

// A paper's "[12]" that its PDF does not link (many have no such links, or for their figures
// only) is a link all the same, made from the text: to that entry of its list of references.

namespace {

bool isDash(uint32_t c) { return c == '-' || (c >= 0x2010 && c <= 0x2015) || c == 0x2212; }

bool isBlank(uint32_t c) { return c == ' ' || c == '\t' || c == 0xA0 || (c >= 0x2000 && c <= 0x200A) || c == 0x202F; }

bool isDigit(uint32_t c) { return c >= '0' && c <= '9'; }

// A letter or digit, of any script (not a sign: + or the like comes before a bracket too)
bool isAlphanumeric(uint32_t c)
{
    return c < 0x80 ? ascii::isalnum((int)c) != 0 : c >= 0xC0 && c < 0x2000 && c != 0xD7 && c != 0xF7;
}

// A number's digits from chars[i] on, i moved past them: 0 if there are none or too many
int readNumber(const std::vector<TextChar>& chars, int& i, int end)
{
    int from = i, n = 0;
    for (; i < end && isDigit(chars[i].c); ++i)
        if (i - from < 5)
            n = n * 10 + int(chars[i].c - '0');
    return i - from > 4 ? 0 : n;
}

// The number of an entry of a list of references that a line begins with, or 0: "[12]", or
// "12." (dotted: only under the heading of such a list is that one, see citationLinks).
int entryNumber(const PageText& text, const TextLine& line, int* at, bool* dotted)
{
    int i = line.first, end = line.first + line.count;
    while (i < end && isBlank(text.chars[i].c))
        ++i;
    *at = i;
    *dotted = i < end && text.chars[i].c != '[';
    if (!*dotted && i < end) {
        int n = readNumber(text.chars, ++i, end);
        return i < end && text.chars[i].c == ']' ? n : 0;
    }
    int n = readNumber(text.chars, i, end);
    return i < end && text.chars[i].c == '.' && (i + 1 == end || isBlank(text.chars[i + 1].c)) ? n : 0;
}

// Numbers in brackets in a page's text, as a paper cites: each one's box, with the bracket
// next to it if any. Not what is only written like them: x[1], [0.5, 1], [32, 32, 8].
struct CitedNumbers {
    int at = 0;  // its "["
    std::vector<std::pair<int, Rect>> numbers;
};

std::vector<CitedNumbers> citedNumbers(const PageText& text)
{
    auto& chars = text.chars;
    int size = (int)chars.size();
    auto sameLine = [&](int a, int b) { return b >= 0 && b < size && chars[a].line == chars[b].line; };
    auto skipBlanks = [&](int i) {
        while (i < size && isBlank(chars[i].c))
            ++i;
        return i;
    };
    std::vector<CitedNumbers> out;
    for (int i = 0; i < size; ++i) {
        if (chars[i].c != '[')
            continue;
        CitedNumbers cited;
        cited.at = i;
        int j = skipBlanks(i + 1), firstDigit = j, lastDigit = j, last = 0;
        bool closed = false, range = false, values = false;
        while (j < size && isDigit(chars[j].c)) {
            int from = j, n = readNumber(chars, j, size);
            if (n <= 0)
                break;
            Rect box = chars[from].box;
            for (int k = from + 1; k < j; ++k)
                box = box.united(chars[k].box);
            if (range && n <= last)
                break;
            for (auto& number : cited.numbers)
                values = values || number.first == n;
            last = n;
            lastDigit = j - 1;
            cited.numbers.push_back({n, box});
            j = skipBlanks(j);
            if (j >= size)
                break;
            uint32_t c = chars[j].c;
            if (c == ']') {
                closed = true;
                break;
            }
            if (c != ',' && c != ';' && !isDash(c))
                break;
            range = isDash(c);
            j = skipBlanks(j + 1);
        }
        if (!closed)
            continue;
        uint32_t before = sameLine(i, i - 1) ? chars[i - 1].c : 0, after = sameLine(j, j + 1) ? chars[j + 1].c : 0;
        if (isAlphanumeric(after))  // [1]x
            continue;
        if (isAlphanumeric(before)) {
            // x[1], 2[3], Table[1, 20]; but HOVER[9], D4RL[68], tree search[7, 2, 5]
            int letters = 0;
            for (int k = i - 1; sameLine(i, k) && isAlphanumeric(chars[k].c); --k)
                ++letters;
            if (letters < 3 || isDigit(before) || cited.numbers.size() == 2)
                continue;
        }
        if (cited.numbers.size() > 1) {
            // Values, not citations (all there is to tell them apart, and it is not always
            // enough: "in [1, 2]"; citations come in any order, a long list even twice over):
            // [8, 8, 8], "= [2, 4]", [5, 9][1, 3], [1, 2],[3, 4], a table's cell of its own
            if (values && cited.numbers.size() < 5)
                continue;
            int previous = i - 1;
            while (sameLine(i, previous) && isBlank(chars[previous].c))
                --previous;
            uint32_t sign = sameLine(i, previous) ? chars[previous].c : 0;
            if (sign == '=' || sign == ':' || sign == 0x2208 || sign == ']' || after == '[' ||
                (after == ',' && sameLine(j, j + 2) && chars[j + 2].c == '[') ||
                (before == ',' && sameLine(i, i - 2) && chars[i - 2].c == ']'))
                continue;
            auto& line = text.lines[chars[i].line];
            if (line.first == i && line.first + line.count == j + 1)
                continue;
        }
        if (sameLine(i, firstDigit))
            cited.numbers.front().second = cited.numbers.front().second.united(chars[i].box);
        if (sameLine(j, lastDigit))
            cited.numbers.back().second = cited.numbers.back().second.united(chars[j].box);
        out.push_back(std::move(cited));
    }
    return out;
}

// Up to this many pages: reading them all is a moment, and only for a document that cites what
// it does not link. (A longer one is rather a book.)
constexpr int kMostPagesSearchedForReferences = 500;

// Each list begins with its 1, and goes on with the next number (one that didn't come out of
// the text may be missing). Read in the order of the text, which keeps a column's lines
// together. The text not kept: this reads every page once.
std::vector<ReferenceList> findReferenceLists(Document& doc, Document::Impl& im)
{
    std::vector<ReferenceList> lists;
    if (doc.pageCount() > kMostPagesSearchedForReferences)
        return lists;
    size_t longest = 0;
    ReferenceList list;
    int last = 0, sinceHeading = -1;
    bool dottedList = false;
    auto finish = [&] {
        if (list.entries.size() >= 3) {
            longest = std::max(longest, list.entries.size());
            lists.push_back(std::move(list));
        }
        list = {};
    };
    for (int page = 0; page < doc.pageCount(); ++page) {
        bool kept = im.texts.count(page);
        try {
            auto& text = doc.text(page);
            for (auto& line : text.lines) {
                if (isReferencesHeading(text, line))
                    sinceHeading = 0;
                else if (sinceHeading >= 0)
                    ++sinceHeading;
                int at = 0;
                bool dotted = false;
                int number = entryNumber(text, line, &at, &dotted);
                // (numbered sections and steps are written so too: a list of "12." begins just
                // under the heading, its 1 on one of the next lines)
                if (number == 1 && dotted && (sinceHeading < 0 || sinceHeading > 3))
                    continue;
                if (number == 1) {
                    finish();
                    list.page = page;
                    list.at = at;
                    dottedList = dotted;
                } else if (number <= last || number > last + 3 || list.entries.empty() || dotted != dottedList) {
                    continue;
                }
                list.entries[number] = {page, {line.box.x0, line.box.y0}};
                list.lastPage = page;
                list.lastAt = at;
                last = number;
            }
        } catch (const std::exception&) {
            // (a page that can't be read has no entries)
        }
        if (!kept)
            im.texts.erase(page);
    }
    finish();
    // a few numbered lines (steps) are no references beside a list of them
    lists.erase(std::remove_if(lists.begin(), lists.end(),
                               [&](const ReferenceList& l) { return l.entries.size() * 4 < longest; }),
                lists.end());
    return lists;
}

} // namespace

std::vector<Link> Document::citationLinks(int n, const std::vector<Link>& except)
{
    std::vector<Link> out;
    auto cited = citedNumbers(text(n));
    auto covered = [&](const Rect& box) {
        Point middle{(box.x0 + box.x1) / 2, (box.y0 + box.y1) / 2};
        return std::any_of(except.begin(), except.end(), [&](const Link& l) { return l.rect.contains(middle); });
    };
    bool any = false;
    for (auto& c : cited)
        for (auto& number : c.numbers)
            any = any || !covered(number.second);
    if (!any)  // (nothing to do: the document need not be read)
        return out;

    if (!d_->references)
        d_->references = findReferenceLists(*this, *d_);
    auto& lists = *d_->references;
    for (auto& c : cited) {
        // the list after it (each chapter of a book may have its own), the last one after them all
        const ReferenceList* list = nullptr;
        bool inside = false;
        for (auto& l : lists) {
            list = &l;
            if (n < l.page || (n == l.page && c.at < l.at))
                break;
            inside = n < l.lastPage || (n == l.lastPage && c.at <= l.lastAt);
            if (inside)
                break;
        }
        if (!list || inside)
            continue;
        int largest = list->entries.rbegin()->first;
        if (std::any_of(c.numbers.begin(), c.numbers.end(), [&](auto& number) { return number.first > largest; }))
            continue;
        for (auto& [number, box] : c.numbers) {
            auto entry = list->entries.find(number);
            if (entry == list->entries.end() || covered(box))
                continue;
            Link link;
            link.rect = box;
            link.page = entry->second.page;
            link.x = entry->second.at.x;
            link.y = entry->second.at.y;
            link.uri = "#citation=" + std::to_string(number);
            out.push_back(std::move(link));
        }
    }
    return out;
}

double Document::newTextSize(int page, const std::vector<Json>& annotations)
{
    double size = 0;
    std::string last;
    for (auto& a : annotations) {
        if (jstr(a, "annotationType") != "text" || jbool(a, "annotationIsExternal"))
            continue;
        auto pos = a.value("annotationPosition", Json::object());
        if (pos.is_string())
            pos = Json::parse(pos.get<std::string>(), nullptr, false);
        auto it = pos.is_object() ? pos.find("fontSize") : pos.end();
        if (auto when = jstr(a, "dateModified"); it != pos.end() && it->is_number() && (size <= 0 || when >= last))
            size = it->get<double>(), last = when;
    }
    if (size > 0)
        return std::clamp(size, 4.0, 200.0);
    std::map<long, int> sizes;  // of its letters, in half points
    for (auto& c : text(page).chars)
        if (c.c > ' ' && c.size > 0)
            ++sizes[std::lround(c.size * 2)];
    auto most = std::max_element(sizes.begin(), sizes.end(), [](auto& a, auto& b) { return a.second < b.second; });
    return most == sizes.end() ? 12 : std::clamp(most->first / 2.0, 6.0, 24.0);  // (a scan says none)
}

std::pair<float, float> Document::textAcross(int page, float x, float y)
{
    const auto size = pageSize(page);
    const bool xSaid = std::isfinite(x);
    x = xSaid ? x : 0;
    y = std::isfinite(y) ? std::max(0.f, y) : 0;
    auto& lines = text(page).lines;
    // (letters on their side, such as arXiv's stamp at a first page's left, are in no column)
    auto aside = [](const TextLine& l) { return l.vertical || (l.count > 3 && l.box.height() > 2 * l.box.width()); };
    // the line at the place (nearest it across), and the lines under it beside that one
    float best = 1e9f;
    const TextLine* first = nullptr;
    for (auto& line : lines) {
        if (aside(line) || line.box.y1 < y - 2 || line.box.y0 > y + 40)
            continue;
        float across = x < line.box.x0 ? line.box.x0 - x : x > line.box.x1 ? x - line.box.x1 : 0;
        float score = 2 * across + std::max(0.f, line.box.y0 - y);
        if (score < best) {
            best = score;
            first = &line;
        }
    }
    if (first && xSaid && (x > first->box.x1 + 4 || x < first->box.x0 - 60))
        first = nullptr;  // (another column's: at a figure's top, say, there is no text in its own)
    float left = first ? first->box.x0 : x, right = first ? first->box.x1 : x;
    auto widen = [&] {
        for (int pass = 0; pass < 2; ++pass)
            for (auto& line : lines)
                if (!aside(line) && line.box.y1 >= y && line.box.y0 <= y + 200 && line.box.x0 < right && line.box.x1 > left) {
                    left = std::min(left, line.box.x0);
                    right = std::max(right, line.box.x1);
                }
    };
    if (first)
        widen();
    // Narrower than a column is: a reference's number, a heading's or an equation's, set apart from
    // its text, words in a figure, a last line on the page. Then as wide as the nearest line of a
    // column's width: one that goes over it, or that begins right after it (a number's text).
    if (right - left < 0.3f * size.width) {
        const TextLine* column = nullptr;
        best = 1e9f;
        for (auto& line : lines) {
            if (aside(line) || line.box.width() < std::max(0.25f * size.width, right - left))
                continue;
            float gap = std::max(line.box.x0 - right, left - line.box.x1);
            if (!first && !xSaid)
                gap = 0;  // (nothing says which)
            if (gap > 40 || (gap > 4 && line.box.x1 < left))
                continue;
            // (one under the place before one over it; the column beside it only if there is none in its own)
            float score = line.box.y0 > y ? line.box.y0 - y : line.box.y1 >= y ? 0 : 100 + y - line.box.y1;
            score += gap > 4 ? 150 + 8 * gap : 0;
            if (score < best) {
                best = score;
                column = &line;
            }
        }
        if (!column && right - left < 0.15f * size.width)
            return {0, size.width};
        if (!column)  // (all of the page's lines are short)
            return {std::max(0.f, left - 8), std::min(size.width, right + 8)};
        left = first || xSaid ? std::min(left, column->box.x0) : column->box.x0;
        right = std::max(right, column->box.x1);
        widen();
        // a figure can be wider than what is written under it (one as high as the page is its background)
        for (auto& box : imageRects(page))
            if (box.y1 > y + 10 && box.y0 < y + 200 && box.height() < 0.9f * size.height && box.x0 < right && box.x1 > left) {
                left = std::min(left, box.x0);
                right = std::max(right, box.x1);
            }
    }
    return {std::max(0.f, left - 8), std::min(size.width, right + 8)};
}

// --- coordinates ---------------------------------------------------------------------------

// The page is loaded (load()) only the first time: the view converts every annotation's
// rects and ink points on each reload, which reloaded every page with annotations
// through the small page cache.
template <class Load>
static fz_matrix pageMatrix(Document::Impl& im, int n, Load load)
{
    auto it = im.pdfToPage.find(n);
    if (it != im.pdfToPage.end())
        return it->second;
    fz_page* page = load();
    fz_matrix ctm = fz_identity;
    if (im.pdf) {
        fz_try(im.ctx)
        {
            pdf_page* pp = pdf_page_from_fz_page(im.ctx, page);
            if (pp)
                pdf_page_transform(im.ctx, pp, nullptr, &ctm);
        }
        fz_catch(im.ctx) { ctm = fz_identity; }
    }
    im.pdfToPage[n] = ctm;
    return ctm;
}

Point Document::pdfToPage(int n, Point p)
{
    auto m = pageMatrix(*d_, n, [&] { return (fz_page*)loadPage(n); });
    auto r = fz_transform_point(fz_make_point(p.x, p.y), m);
    return {r.x, r.y};
}

Point Document::pageToPdf(int n, Point p)
{
    auto m = fz_invert_matrix(pageMatrix(*d_, n, [&] { return (fz_page*)loadPage(n); }));
    auto r = fz_transform_point(fz_make_point(p.x, p.y), m);
    return {r.x, r.y};
}

Rect Document::pdfToPage(int n, const Rect& r)
{
    auto m = pageMatrix(*d_, n, [&] { return (fz_page*)loadPage(n); });
    return toRect(fz_transform_rect(toFz(r.normalized()), m));
}

Rect Document::pageToPdf(int n, const Rect& r)
{
    auto m = fz_invert_matrix(pageMatrix(*d_, n, [&] { return (fz_page*)loadPage(n); }));
    return toRect(fz_transform_rect(toFz(r.normalized()), m));
}

// --- annotations in the file ------------------------------------------------------------------

namespace {

struct AnnotRead {
    enum pdf_annot_type type = PDF_ANNOT_UNKNOWN;
    std::string comment;
    std::string color = "#ffd400";
    std::vector<Rect> rects;                     // page space
    std::vector<std::vector<fz_point>> strokes;  // page space
};

bool readAnnot(fz_context* ctx, pdf_annot* a, AnnotRead* r)
{
    bool ok = true;
    fz_var(ok);
    fz_try(ctx)
    {
        r->type = pdf_annot_type(ctx, a);
        const char* contents = pdf_annot_contents(ctx, a);
        if (contents)
            r->comment = contents;
        int cn = 0;
        float c[4] = {0, 0, 0, 0};
        pdf_annot_color(ctx, a, &cn, c);
        if (cn)
            r->color = colorHex(cn, c);
        if (r->type == PDF_ANNOT_HIGHLIGHT || r->type == PDF_ANNOT_UNDERLINE) {
            int qn = pdf_annot_quad_point_count(ctx, a);
            for (int i = 0; i < qn; ++i)
                r->rects.push_back(toRect(fz_rect_from_quad(pdf_annot_quad_point(ctx, a, i))));
        }
        if (r->rects.empty())
            r->rects.push_back(toRect(pdf_annot_has_rect(ctx, a) ? pdf_annot_rect(ctx, a) : pdf_bound_annot(ctx, a)));
        if (r->type == PDF_ANNOT_INK) {
            int strokes = pdf_annot_ink_list_count(ctx, a);
            for (int i = 0; i < strokes; ++i) {
                r->strokes.emplace_back();
                int vn = pdf_annot_ink_list_stroke_count(ctx, a, i);
                for (int v = 0; v < vn; ++v)
                    r->strokes.back().push_back(pdf_annot_ink_list_stroke_vertex(ctx, a, i, v));
            }
        }
    }
    fz_catch(ctx) { ok = false; }
    return ok;
}

struct AnnotWrite {
    std::string type;
    std::vector<fz_rect> rects;                  // page space
    std::vector<std::vector<fz_point>> strokes;  // page space
    float rgb[3] = {1, 0.83f, 0};
    std::string comment;
    std::string author;
    float width = 2;
    float fontSize = 12;
    std::string picture;  // the file of the picture an "image" annotation shows
};

// A picture on the page, in the rect as the reader shows it: whole, in the middle, upright on
// a page that is turned too.
void writePicture(fz_context* ctx, pdf_page* pp, pdf_annot* a, fz_image* image, fz_rect r)
{
    float w = r.x1 - r.x0, h = r.y1 - r.y0;
    if (w > 0 && h > 0 && image->w > 0 && image->h > 0) {
        float scale = std::min(w / image->w, h / image->h);
        float dx = (w - image->w * scale) / 2, dy = (h - image->h * scale) / 2;
        r = fz_make_rect(r.x0 + dx, r.y0 + dy, r.x1 - dx, r.y1 - dy);
    }
    pdf_set_annot_rect(ctx, a, r);
    pdf_set_annot_stamp_image(ctx, a, image);
    pdf_update_annot(ctx, a);
    int turned = pdf_to_int(ctx, pdf_dict_get_inheritable(ctx, pp->obj, PDF_NAME(Rotate)));
    if (turned % 360)
        if (auto* shown = pdf_dict_getp(ctx, pdf_annot_obj(ctx, a), "AP/N"))
            pdf_dict_put_matrix(ctx, shown, PDF_NAME(Matrix), fz_rotate((float)turned));
}

// The lines MuPDF has drawn for an annotation, so many times as thick: an underline has no width of its own.
void thickenLines(fz_context* ctx, pdf_page* pp, pdf_annot* a, float by)
{
    auto* shown = pdf_dict_getp(ctx, pdf_annot_obj(ctx, a), "AP/N");
    if (!shown)
        return;
    fz_buffer *drawn = nullptr, *thicker = nullptr;
    fz_var(drawn);
    fz_var(thicker);
    fz_try(ctx)
    {
        drawn = pdf_load_stream(ctx, shown);
        thicker = fz_new_buffer(ctx, 256);
        const char* line = fz_string_from_buffer(ctx, drawn);  // ("1.5 w", a line each)
        while (*line) {
            const char* end = std::strchr(line, '\n');
            const size_t size = end ? end - line : std::strlen(line);
            if (size > 2 && line[size - 1] == 'w' && line[size - 2] == ' ')
                fz_append_printf(ctx, thicker, "%g w", fz_atof(line) * by);
            else
                fz_append_data(ctx, thicker, line, size);
            fz_append_byte(ctx, thicker, '\n');
            line += size + (end ? 1 : 0);
        }
        pdf_update_stream(ctx, pp->doc, shown, thicker, 0);
    }
    fz_always(ctx)
    {
        fz_drop_buffer(ctx, drawn);
        fz_drop_buffer(ctx, thicker);
    }
    fz_catch(ctx) { fz_rethrow(ctx); }
}

// The language whose font MuPDF should write a text's Chinese characters in. Left to itself it
// takes the Japanese one for all, and leaves out those Japanese does not have (读, 电, 节).
fz_text_language textLanguage(fz_context* ctx, const std::string& text)
{
    std::vector<int> han;
    bool kana = false, hangul = false;
    for (const char* s = text.c_str(); *s;) {
        int c = 0;
        s += fz_chartorune(&c, s);
        kana = kana || (c >= 0x3040 && c <= 0x30ff);
        hangul = hangul || (c >= 0xac00 && c <= 0xd7af);
        if ((c >= 0x3000 && c <= 0x303f) || (c >= 0x3400 && c <= 0x9fff) || (c >= 0xf900 && c <= 0xfaff) ||
            (c >= 0xff01 && c <= 0xffee) || (c >= 0x20000 && c <= 0x3ffff))
            han.push_back(c);
    }
    if (han.empty())
        return FZ_LANG_UNSET;
    struct Choice {
        fz_text_language language;
        const char* cmap;
    };
    std::vector<Choice> choices = {{FZ_LANG_zh_Hans, "UniGB-UTF16-H"},
                                   {FZ_LANG_zh_Hant, "UniCNS-UTF16-H"},
                                   {FZ_LANG_ja, "UniJIS-UTF16-H"},
                                   {FZ_LANG_ko, "UniKS-UTF16-H"}};
    if (kana)  // (Japanese or Korean first, where the text is)
        std::rotate(choices.begin(), choices.begin() + 2, choices.end());
    else if (hangul)
        std::rotate(choices.begin(), choices.begin() + 3, choices.end());
    auto best = choices[0].language;
    size_t fewest = han.size() + 1;
    for (auto& choice : choices) {
        size_t missing = 0;
        pdf_cmap* cmap = nullptr;
        fz_var(cmap);
        fz_try(ctx)
        {
            cmap = pdf_load_system_cmap(ctx, choice.cmap);
            for (int c : han) {
                unsigned int code = c;
                if (c > 0xffff)  // (as the page's text has it: a surrogate pair)
                    code = ((0xd800u + ((c - 0x10000) >> 10)) << 16) | (0xdc00u + ((c - 0x10000) & 0x3ff));
                if (pdf_lookup_cmap(cmap, code) <= 0)
                    ++missing;
            }
        }
        fz_always(ctx) { pdf_drop_cmap(ctx, cmap); }
        fz_catch(ctx) { missing = han.size(); }
        if (missing < fewest) {
            fewest = missing;
            best = choice.language;
        }
        if (!missing)
            break;
    }
    return best;
}

// Returns an error message, empty on success.
std::string writeAnnot(fz_context* ctx, pdf_page* pp, const AnnotWrite* w)
{
    pdf_annot* a = nullptr;
    fz_image* image = nullptr;
    std::string error;
    if (!w->picture.empty() && !w->rects.empty()) {
        fz_var(image);
        fz_try(ctx) { image = fz_new_image_from_file(ctx, w->picture.c_str()); }
        fz_catch(ctx) { image = nullptr; }  // (not readable: its place, as an area)
    }
    auto language = w->type == "text" ? textLanguage(ctx, w->comment) : FZ_LANG_UNSET;
    fz_var(a);
    fz_try(ctx)
    {
        if (w->type == "highlight" || w->type == "underline") {
            a = pdf_create_annot(ctx, pp, w->type == "highlight" ? PDF_ANNOT_HIGHLIGHT : PDF_ANNOT_UNDERLINE);
            for (auto& r : w->rects)
                pdf_add_annot_quad_point(ctx, a, fz_quad_from_rect(r));
        } else if (w->type == "note") {
            a = pdf_create_annot(ctx, pp, PDF_ANNOT_TEXT);
        } else if (w->type == "text") {
            a = pdf_create_annot(ctx, pp, PDF_ANNOT_FREE_TEXT);
            pdf_set_annot_default_appearance(ctx, a, "Helv", w->fontSize, 3, w->rgb);
            if (language != FZ_LANG_UNSET)
                pdf_set_annot_language(ctx, a, language);
        } else if (image) {
            a = pdf_create_annot(ctx, pp, PDF_ANNOT_STAMP);
        } else if (w->type == "image") {
            a = pdf_create_annot(ctx, pp, PDF_ANNOT_SQUARE);
            pdf_set_annot_border_width(ctx, a, w->width);
        } else if (w->type == "ink") {
            a = pdf_create_annot(ctx, pp, PDF_ANNOT_INK);
            for (auto& pts : w->strokes)
                pdf_add_annot_ink_list(ctx, a, (int)pts.size(), const_cast<fz_point*>(pts.data()));
            pdf_set_annot_border_width(ctx, a, w->width);
        }
        if (a) {
            if ((w->type == "note" || w->type == "text" || w->type == "image") && !w->rects.empty())
                pdf_set_annot_rect(ctx, a, w->rects.front());
            if (w->type != "text" && !image)
                pdf_set_annot_color(ctx, a, 3, w->rgb);
            if (!w->comment.empty() || w->type == "text")
                pdf_set_annot_contents(ctx, a, w->comment.c_str());
            if (!w->author.empty())
                pdf_set_annot_author(ctx, a, w->author.c_str());
            if (image)
                writePicture(ctx, pp, a, image, w->rects.front());
            else
                pdf_update_annot(ctx, a);
            if (w->type == "underline" && w->width != 2)
                thickenLines(ctx, pp, a, w->width / 2);
        }
    }
    fz_always(ctx)
    {
        pdf_drop_annot(ctx, a);
        fz_drop_image(ctx, image);
    }
    fz_catch(ctx) { error = fz_caught_message(ctx); }
    return error;
}

} // namespace

std::vector<Json> Document::embeddedAnnotations()
{
    std::vector<Json> out;
    if (!d_->pdf)
        return out;
    auto ctx = d_->ctx;
    auto r3 = [](float v) { return std::round(v * 1000) / 1000; };
    for (int n = 0; n < pageCount_; ++n) {
        fz_page* page = nullptr;
        try {
            page = (fz_page*)loadPage(n);
        } catch (const std::exception&) {
            continue;
        }
        pdf_page* pp = pdf_page_from_fz_page(ctx, page);
        if (!pp)
            continue;
        std::vector<AnnotRead> found;
        for (pdf_annot* a = pdf_first_annot(ctx, pp); a; a = pdf_next_annot(ctx, a)) {
            AnnotRead r;
            if (readAnnot(ctx, a, &r))
                found.push_back(std::move(r));
        }
        for (auto& r : found) {
            const char* kind = r.type == PDF_ANNOT_HIGHLIGHT   ? "highlight"
                               : r.type == PDF_ANNOT_UNDERLINE ? "underline"
                               : r.type == PDF_ANNOT_TEXT      ? "note"
                               : r.type == PDF_ANNOT_FREE_TEXT ? "text"
                               : r.type == PDF_ANNOT_INK       ? "ink"
                               : r.type == PDF_ANNOT_SQUARE    ? "image"
                                                               : nullptr;
            if (!kind || r.rects.empty())
                continue;
            Json pos{{"pageIndex", n}};
            std::string text;
            if (r.type == PDF_ANNOT_HIGHLIGHT || r.type == PDF_ANNOT_UNDERLINE) {
                auto& pt = this->text(n);
                for (auto& rect : r.rects) {
                    int first = -1, last = -1;
                    for (int i = 0; i < (int)pt.chars.size(); ++i) {
                        auto& b = pt.chars[i].box;
                        if (rect.contains({(b.x0 + b.x1) / 2, (b.y0 + b.y1) / 2})) {
                            if (first < 0)
                                first = i;
                            last = i;
                        }
                    }
                    if (first >= 0)
                        text += (text.empty() ? "" : " ") + pt.textOf(first, last);
                }
            }
            Json rects = Json::array();
            for (auto& rect : r.rects) {
                auto pr = pageToPdf(n, rect);
                rects.push_back({r3(pr.x0), r3(pr.y0), r3(pr.x1), r3(pr.y1)});
            }
            pos["rects"] = rects;
            if (!r.strokes.empty()) {
                Json paths = Json::array();
                for (auto& stroke : r.strokes) {
                    Json path = Json::array();
                    for (auto& p : stroke) {
                        auto q = pageToPdf(n, Point{p.x, p.y});
                        path.push_back(r3(q.x));
                        path.push_back(r3(q.y));
                    }
                    paths.push_back(path);
                }
                pos["paths"] = paths;
                pos["width"] = 2;
            }
            out.push_back(Json{{"itemType", "annotation"},
                               {"annotationType", kind},
                               {"annotationText", text},
                               {"annotationComment", r.comment},
                               {"annotationColor", r.color},
                               {"annotationPageLabel", pageLabel(n)},
                               {"annotationSortIndex", sortIndex(n, 0, r.rects.front().y0)},
                               {"annotationPosition", pos},
                               {"annotationIsExternal", true}});
        }
    }
    return out;
}

std::string annotationSignature(const Json& a)
{
    auto pos = a.value("annotationPosition", Json::object());
    if (!pos.is_object())
        pos = Json::object();
    std::string sig = jstr(a, "annotationType") + "|" + std::to_string(jint(pos, "pageIndex"));
    for (auto& r : pos.value("rects", Json::array()))
        for (auto& v : r)
            sig += "|" + std::to_string(v.is_number() ? std::lround(v.get<double>()) : 0L);
    return sig;
}

void Document::writeAnnotations(const std::vector<Json>& annotations, bool external)
{
    auto ctx = d_->ctx;
    for (auto& ann : annotations) {
        if (jbool(ann, "annotationIsExternal") && !external)
            continue;
        auto pos = ann.value("annotationPosition", Json::object());
        int n = (int)jint(pos, "pageIndex", -1);
        if (n < 0 || n >= pageCount_)
            continue;
        // the rest of text across two pages (Zotero's nextPageRects): its own on the next page
        if (auto rest = pos.value("nextPageRects", Json::array()); rest.is_array() && !rest.empty() && n + 1 < pageCount_) {
            Json next = ann;
            next["annotationPosition"] = Json{{"pageIndex", n + 1}, {"rects", rest}};
            next["annotationComment"] = "";
            writeAnnotations({next}, external);
        }
        pdf_page* pp = pdf_page_from_fz_page(ctx, (fz_page*)loadPage(n));
        if (!pp)
            continue;
        AnnotWrite w;
        w.type = jstr(ann, "annotationType");
        for (auto& r : pos.value("rects", Json::array()))
            if (r.is_array() && r.size() == 4 && r[0].is_number() && r[1].is_number() && r[2].is_number() &&
                r[3].is_number())
                w.rects.push_back(
                    toFz(pdfToPage(n, Rect{r[0].get<float>(), r[1].get<float>(), r[2].get<float>(), r[3].get<float>()})));
        for (auto& path : pos.value("paths", Json::array())) {
            std::vector<fz_point> pts;
            for (size_t i = 0; i + 1 < path.size(); i += 2) {
                if (!path[i].is_number() || !path[i + 1].is_number())
                    continue;
                auto p = pdfToPage(n, Point{path[i].get<float>(), path[i + 1].get<float>()});
                pts.push_back(fz_make_point(p.x, p.y));
            }
            if (!pts.empty())
                w.strokes.push_back(std::move(pts));
        }
        parseColor(jstr(ann, "annotationColor", "#ffd400"), w.rgb);
        w.comment = jstr(ann, "annotationComment");
        w.author = jstr(ann, "annotationAuthorName");
        w.width = (float)pos.value("width", 2.0);
        w.fontSize = (float)pos.value("fontSize", 12.0);
        if (w.type == "image")
            w.picture = jstr(ann, "annotationPictureFile");
        writeAnnot(ctx, pp, &w);
    }
}

void Document::exportWithAnnotations(const fs::path& out, const std::vector<Json>& annotations)
{
    if (!d_->pdf)
        throw Error("only PDF files can carry annotations");
    // Work on a separate instance so the open document stays untouched.
    auto copy = Document::open(path_);
    auto& im = *copy->d_;
    auto ctx = im.ctx;
    copy->writeAnnotations(annotations, false);
    std::string file = pathString(out);
    bool failed = false;
    fz_var(failed);
    fz_try(ctx)
    {
        pdf_write_options opts = pdf_default_write_options;
        opts.do_garbage = 1;
        opts.do_compress = 1;
        pdf_save_document(ctx, im.pdf, file.c_str(), &opts);
    }
    fz_catch(ctx) { failed = true; }
    if (failed)
        im.fail("cannot save " + file);
}

void Document::renderPng(int n, float scale, const Rect& clip, const std::vector<Json>& annotations, bool withPage,
                         const fs::path& out)
{
    renderFile(n, scale, clip, annotations, withPage, out, 0);
}

size_t Document::renderJpeg(int n, float scale, const Rect& clip, const std::vector<Json>& annotations, const fs::path& out,
                          size_t most)
{
    return renderFile(n, scale, clip, annotations, true, out, std::max<size_t>(most, 1));
}

size_t Document::renderFile(int n, float scale, const Rect& clip, const std::vector<Json>& annotations, bool withPage,
                          const fs::path& out, size_t mostOfJpeg)
{
    if (n < 0 || n >= pageCount_)
        throw Error("no page " + std::to_string(n + 1));
    // A separate instance gets the annotations, so the open document stays untouched.
    auto copy = Document::open(path_);
    auto& im = *copy->d_;
    auto ctx = im.ctx;
    if (im.pdf) {
        if (!withPage) {  // these annotations alone: none of the file's own
            pdf_page* pp = pdf_page_from_fz_page(ctx, (fz_page*)copy->loadPage(n));
            fz_try(ctx)
            {
                while (pdf_annot* a = pp ? pdf_first_annot(ctx, pp) : nullptr)
                    pdf_delete_annot(ctx, pp, a);
            }
            fz_catch(ctx) {}
        }
        copy->writeAnnotations(annotations, !withPage);
    }
    auto* page = (fz_page*)copy->loadPage(n);
    std::string file = pathString(out);
    fz_pixmap* pix = nullptr;
    fz_device* dev = nullptr;
    bool failed = false;
    size_t bytes = mostOfJpeg + 1;
    fz_var(pix);
    fz_var(dev);
    fz_var(bytes);
    fz_try(ctx)
    {
        fz_matrix ctm = fz_scale(scale, scale);
        fz_rect area = clip.isEmpty() ? fz_bound_page(ctx, page) : toFz(clip);
        fz_irect bbox = fz_round_rect(fz_transform_rect(area, ctm));
        pix = fz_new_pixmap_with_bbox(ctx, fz_device_rgb(ctx), bbox, nullptr, withPage ? 0 : 1);
        if (withPage)
            fz_clear_pixmap_with_value(ctx, pix, 0xff);
        else
            fz_clear_pixmap(ctx, pix);  // clear: the annotations on nothing
        dev = fz_new_draw_device(ctx, fz_identity, pix);
        if (withPage) {
            fz_run_page_contents(ctx, page, dev, ctm, nullptr);
            fz_run_page_widgets(ctx, page, dev, ctm, nullptr);
        }
        fz_run_page_annots(ctx, page, dev, ctm, nullptr);
        fz_close_device(ctx, dev);
        if (mostOfJpeg == 0)
            fz_save_pixmap_as_png(ctx, pix, file.c_str());
        for (int quality : {88, 75, 60, 45, 35}) {
            if (bytes <= mostOfJpeg || mostOfJpeg == 0)
                break;
            fz_save_pixmap_as_jpeg(ctx, pix, file.c_str(), quality);
            std::error_code ec;
            bytes = (size_t)fs::file_size(out, ec);
            if (bytes > mostOfJpeg)
                fs::remove(out, ec);
        }
    }
    fz_always(ctx)
    {
        fz_drop_device(ctx, dev);
        fz_drop_pixmap(ctx, pix);
    }
    fz_catch(ctx) { failed = true; }
    if (failed)
        im.fail("cannot draw page " + std::to_string(n + 1) + " into " + file);
    return bytes;
}

} // namespace on::pdf
