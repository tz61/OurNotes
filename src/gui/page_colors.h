#pragma once

#include <QColor>
#include <QImage>

#include <map>
#include <array>
#include <vector>

#include "pdf/document.h"

namespace on::gui {

// How PDF pages are shown: as they are, or on dark paper; on paper of a gray (pageToneColor).
struct PageLook {
    bool dark = false;
    int tone = 0;       // 0..100, as pageTone()
    bool adapt = true;  // colours adjusted to the paper (adaptPageColors)
    bool links = false; // the text of links marked, as the page is rendered
    bool dimPictures = false;  // on light pages: the pictures as much darker as the paper

    bool operator==(const PageLook& o) const
    {
        return dark == o.dark && tone == o.tone && adapt == o.adapt && links == o.links && dimPictures == o.dimPictures;
    }
    bool operator!=(const PageLook& o) const { return !(*this == o); }
    bool changesPage() const { return dark || tone > 0; }
};

// The photos on a page: what keeps its colours when the rest is adapted to the paper. A picture in
// a PDF is often a drawing instead (a chart, a formula, a diagram, black on white), or has photos,
// heat maps and the like in it, on white, with letters around them.
struct Photos {
    std::vector<pdf::Rect> boxes;  // page points
    // Photos that are no boxes (something cut out of its ground): cells of the page, `cell` points
    // wide, in rows of `columns`; 0, or kWhole, or, near its edges, 1 + the place in `grounds` of the
    // colour of its ground.
    static constexpr uchar kWhole = 255;
    double cell = 0;
    int columns = 0;
    std::vector<uchar> cut;
    std::vector<std::array<uchar, 3>> grounds;  // (white: all that is about white)
    // What showPage found out about each box in an image of the whole page. With it `boxes` are taken as
    // they are: parts of the page, drawn one by one, are alike where they meet.
    struct About {
        // left, right, top, bottom, in points:
        std::array<float, 4> bands{};    // how wide a light frame or shadow about it is
        std::array<float, 4> soft{};     // how far in its edge is mixed with what is beside it
        struct Corner {
            float x = 0, y = 0;              // how far it is round, points; 0: it is not
            std::array<uchar, 3> ground{};  // what is beside it
        };
        std::array<Corner, 4> corners{};  // top left, top right, bottom left, bottom right
    };
    std::vector<About> about;

    bool isCut(double x, double y) const
    {
        int column = cell > 0 ? int(x / cell) : -1;
        size_t at = column >= 0 && column < columns && y >= 0 ? size_t(y / cell) * columns + column : cut.size();
        return at < cut.size() && cut[at];
    }
};

// Found once a page, from all of it as rendered, without a look, about 2 pixels a point. `pictures`:
// where its images are (Document::imageRects).
constexpr double kPhotosScale = 2;
Photos findPhotos(const QImage& page, double scale, const std::vector<pdf::Rect>& pictures, pdf::Size size);

// Shows a rendered page in that look, or the part of it that begins at `origin` (page points;
// `scale` pixels a point). Safe to call on any thread.
//
// Adapted, white becomes the paper and black the ink, which is as light (or dark) as reads well on
// that paper. Every other colour keeps its hue and gets the lightness that stands out from the
// paper as it did from white: faint tints stay faint, what is written in a colour is readable
// (about 4.5:1 and more, where the paper leaves room for it). The photos stay as they are, but for
// what glares in them on dark paper.
// Not adapted, all pictures stay as they are but those that cover most of the page (a scan).
// Returns where the photos (its boxes) are in the image, exactly: `photos` was found in a small one.
// `exact`, from an image of the whole page: the same photos with their exact edges and all that is
// told about them, for its parts.
std::vector<pdf::Rect> showPage(QImage& image, const PageLook& look, const Photos& photos, const std::vector<pdf::Rect>& pictures,
                                double scale, pdf::Size size, pdf::Point origin = {}, Photos* exact = nullptr);
// The same of a page as it was rendered (RGB888).
std::vector<pdf::Rect> photoEdges(const QImage& page, const Photos& photos, double scale, pdf::Point origin = {});
// The photos of a document's pages, found as they are first needed (from an image of the whole page
// at hand, if it is of a good size; else the page is rendered for it).
class PagePhotos {
public:
    const Photos& of(pdf::Document& doc, int page, const QImage& whole = {}, double scale = 0);

private:
    std::map<int, Photos> found_;
};
QColor pageColor(QColor color, const PageLook& look);  // one colour, so shown
// What to lay over a page shown in one tone, until it is there in another: its paper has that
// tone's gray at once. Transparent when there is nothing to do.
QColor toneVeil(bool dark, int from, int to);

// Where showPage leaves a page as it is whatever the tone (page points): what the veil is not over.
// `photos`: as showPage or photoEdges told.
std::vector<QRectF> keptParts(const PageLook& look, const std::vector<pdf::Rect>& photos, const std::vector<pdf::Rect>& pictures, pdf::Size size);

} // namespace on::gui
