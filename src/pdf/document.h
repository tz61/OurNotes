#pragma once

#include <atomic>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "core/json.h"
#include "core/util.h"

// Qt-free wrapper around MuPDF. A Document owns its own MuPDF context and must be
// used from one thread at a time; open one Document per thread for parallel work.
//
// Coordinates: "page space" is MuPDF's space for the displayed (rotated) page, in
// points with the origin at the top-left. Annotation positions are stored, like
// Zotero, in PDF user space (origin bottom-left, unrotated); use pdfToPage/pageToPdf.
namespace on::pdf {

struct Point {
    float x = 0, y = 0;
};

struct Rect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float width() const { return x1 - x0; }
    float height() const { return y1 - y0; }
    bool isEmpty() const { return x1 <= x0 || y1 <= y0; }
    bool contains(Point p) const { return p.x >= x0 && p.x <= x1 && p.y >= y0 && p.y <= y1; }
    Rect united(const Rect& o) const;
    Rect normalized() const;
};

struct Size {
    float width = 0, height = 0;
};

// 8-bit RGB image, rows of `stride` bytes.
struct Image {
    int width = 0;
    int height = 0;
    int stride = 0;
    std::vector<uint8_t> pixels;
};

struct TextChar {
    uint32_t c = 0;
    Rect box;
    int line = 0;    // index into PageText::lines
    float size = 0;  // of its font, points
};

struct TextLine {
    Rect box;
    int first = 0;  // index of first char
    int count = 0;
    bool vertical = false;
    int block = 0;  // lines of one block (a paragraph, mostly) have the same
};

struct PageText {
    std::vector<TextChar> chars;  // reading order
    std::vector<TextLine> lines;

    // Index of the char nearest to p (within a line if possible); -1 if no text.
    int hitTest(Point p, bool nearest = true) const;
    // The column of text at p, from its first line on the page to its last: half as wide as the page in
    // a paper of two columns, the whole text where lines go from side to side. Empty: no text there.
    Rect column(Point p) const;
    // Text of chars [from, to] (inclusive), lines joined with spaces, hyphenation removed.
    std::string textOf(int from, int to) const;
    // One rect per line covering chars [from, to].
    std::vector<Rect> rectsOf(int from, int to) const;
    // Expand an index to the surrounding word / line.
    std::pair<int, int> wordAt(int index) const;
    // The word a double click at p means: under it or close to it, on a space or a comma the
    // one on the side of p; {-1, -1} if none is near.
    std::pair<int, int> wordNear(Point p) const;
    std::pair<int, int> lineAt(int index) const;
    std::string utf8() const;
};

struct OutlineEntry {
    std::string title;
    int page = -1;
    float y = 0;
    std::string uri;
    std::vector<OutlineEntry> children;
};

// "REFERENCES", "VII. References", "Bibliography": the line over a list of references
bool isReferencesHeading(const PageText& text, const TextLine& line);

struct Link {
    Rect rect;
    int page = -1;  // internal target, -1 for external
    float x = 0, y = 0;  // where on that page (NaN: not said)
    std::string uri;
};

struct LinkText;  // the letters of a page's links (document.cpp)

class Document {
public:
    // Throws on::Error on failure. cache: how much it keeps (fonts, pictures) to draw faster, bytes
    static std::unique_ptr<Document> open(const fs::path& path, size_t cache = 128 << 20);
    ~Document();
    Document(const Document&) = delete;
    Document& operator=(const Document&) = delete;

    const fs::path& path() const { return path_; }
    bool isPdf() const;
    bool needsPassword() const;
    bool authenticate(const std::string& password);

    int pageCount() const { return pageCount_; }
    Size pageSize(int page);
    std::string pageLabel(int page);
    std::string metadata(const std::string& key);  // "info:Title", "info:Author", "format", ...

    // Page contents without the file's own annotations (those are shown from the
    // library database, see embeddedAnnotations()).
    // markLinks: the text of links (links(), citations too) blue where it is black or gray, as not
    // every PDF marks them. The letters themselves are drawn so; a link with colours keeps them.
    // darkenText: text in a colour too light to be read well on white, as pure green, is as much
    // darker as it needs, where it is on white (for pages that are shown on another paper, where a
    // colour is as far from it as it was from white; text cannot be told from a tint any more then).
    Image render(int page, float scale, bool markLinks = false, bool darkenText = false);
    Image renderClip(int page, float scale, const Rect& clip, bool markLinks = false, bool darkenText = false);  // clip in page space
    // Those pixels of render()'s image, from (x0, y0) to before (x1, y1). What the page draws is kept
    // for the next part of it.
    Image renderPart(int page, float scale, int x0, int y0, int x1, int y1, bool markLinks = false, bool darkenText = false);
    // The same by several threads at once: prepareParts first, in the document's own, then renderPrepared
    // in any, until the document is used for something else. False: not possible (a damaged page).
    bool prepareParts(int page, bool markLinks = false);
    Image renderPrepared(int page, float scale, int x0, int y0, int x1, int y1, bool markLinks = false, bool darkenText = false) const;
    Rect linkLetters(int page, const Rect& box);  // where a link's text is, which its box may cut
    // Where raster images are drawn on a page (page space, within their clipping), e.g.
    // to leave photos alone when recolouring a page. Images in patterns are left out.
    std::vector<Rect> imageRects(int page);
    // The same of lines and filled shapes: what a chart, a diagram or a table's rules are made of
    std::vector<Rect> drawnRects(int page);

    // Drops cached pages, page text and MuPDF's resource store (fonts, images); they are
    // loaded again when needed. For documents that are not being looked at.
    void releaseMemory();

    const PageText& text(int page);
    std::string pageText(int page);
    std::string fullText(int maxPages = 0, const std::atomic<bool>* stop = nullptr);  // for indexing
    // One entry per hit; a hit spanning several lines has several rects.
    // caseSensitive: as written (otherwise in any case, as MuPDF searches)
    std::vector<std::vector<Rect>> search(int page, const std::string& needle, int maxHits = 512,
                                          bool caseSensitive = false);
    std::vector<OutlineEntry> outline();
    // The file's links, and links made from the text for what it cites but does not link
    // (see citationLinks).
    std::vector<Link> links(int page);
    // "[12]", "[3, 4]", "[5-7]" on a page as links to those entries of the document's numbered
    // references, found in its text: "#citation=12" their uri. `except`: none over these.
    std::vector<Link> citationLinks(int page, const std::vector<Link>& except = {});
    // From where to where the text goes, across, at a place a link leads to (NaN: not said) and in the
    // lines under it: of two columns, the one there. With a little room; without text, the page.
    std::pair<float, float> textAcross(int page, float x, float y);
    // The size of new text put on a page (a text box), in points: that of the text box put into this
    // PDF or changed last, of its annotations (Zotero-style data), or else of most of the page's text.
    double newTextSize(int page, const std::vector<Json>& annotations);

    Point pdfToPage(int page, Point p);
    Point pageToPdf(int page, Point p);
    Rect pdfToPage(int page, const Rect& r);
    Rect pageToPdf(int page, const Rect& r);

    // Annotations stored inside the PDF file, as Zotero-style annotation data.
    std::vector<Json> embeddedAnnotations();
    // Write a copy of the document with `annotations` (Zotero-style data) embedded; a picture's
    // file is in annotationPictureFile (see Library::annotationsToDraw).
    void exportWithAnnotations(const fs::path& out, const std::vector<Json>& annotations);
    // Page `page` (or `clip` of it, in page space) at `scale` into a PNG file, with
    // `annotations` (Zotero-style data) drawn on it as a PDF viewer draws them, beside the
    // file's own; without the page (withPage false), those annotations alone, on clear.
    void renderPng(int page, float scale, const Rect& clip, const std::vector<Json>& annotations, bool withPage,
                   const fs::path& out);
    // The same into a JPEG file of at most `most` bytes, as good as that allows. Its size; more
    // than `most` (and no file) when it cannot be so small and be read: a smaller scale is wanted.
    size_t renderJpeg(int page, float scale, const Rect& clip, const std::vector<Json>& annotations, const fs::path& out,
                    size_t most);

    struct Impl;  // MuPDF state (document.cpp)

private:
    Document() = default;
    size_t renderFile(int page, float scale, const Rect& clip, const std::vector<Json>& annotations, bool withPage,
                    const fs::path& out, size_t mostOfJpeg);  // (0: a PNG)
    std::vector<Rect> boxesOn(int page, bool paths);
    void* loadPage(int page);  // fz_page*, cached
    void* drawingOf(int page);  // fz_display_list*, the last few kept
    static Image draw(void* context, Impl& impl, int page, float scale, const int (&box)[4], void* drawing, LinkText* links, bool darkenText);
    LinkText* linkText(int page);
    // Adds them to this document's pages (in memory); external: also the file's own ones
    // the library keeps (left out otherwise: the file has them already).
    void writeAnnotations(const std::vector<Json>& annotations, bool external);

    fs::path path_;
    int pageCount_ = 0;
    std::unique_ptr<Impl> d_;
};

// What tells whether two annotations are the same one: type, page and place (in whole points).
std::string annotationSignature(const Json& annotation);

// Zotero's annotationSortIndex: "PPPPP|OOOOOO|TTTTT" (page, char offset, top).
std::string sortIndex(int pageIndex, int charOffset, float top);

} // namespace on::pdf
