#pragma once

#include <QImage>
#include <QList>
#include <QRect>

#include <map>
#include <vector>

#include "gui/page_colors.h"
#include "pdf/document.h"

namespace on::gui {

// Draws the pages of a document as they are to be shown (showPage), and parts of them, for pages that
// are zoomed in so far that all of one would be too large an image. Parts are alike where they meet:
// what the photos on a page are is found out in the whole of it, once. For the thread the document is
// used in; a large part is drawn by some more. `kept`: what the look leaves as it is (keptParts).
class PagePainter {
public:
    // format: of the images (RGB888 or RGB32, what a graphics card takes)
    explicit PagePainter(pdf::Document& doc, QImage::Format format = QImage::Format_RGB888) : doc_(doc), format_(format) {}

    // passing: a small one, as for an overview; nothing about it is worth remembering
    QImage whole(int page, double scale, const PageLook& look, QList<QRectF>* kept, bool passing = false);
    QImage part(int page, double scale, const QRect& box, const PageLook& look, QList<QRectF>* kept);  // box: pixels of whole()'s
    // Of a page that is shown as it is, from its image: the same, for when its look changes.
    QList<QRectF> photosOn(int page, double scale, const PageLook& look, const QImage& image);
    void forget();  // all that was found out

private:
    // The photos of the pages drawn last, with their edges as they were found in the largest image of the
    // whole page: parts of it, larger still, have them at the same place.
    struct Exact {
        Photos photos;
        double scale = 0;
        bool dark = false;  // (the bands about them are looked for on dark pages only)
    };
    const std::vector<pdf::Rect>& pictures(int page);
    QImage draw(int page, double scale, const QRect& wanted, const PageLook& look, const Photos* photos, QList<QRectF>* kept);

    pdf::Document& doc_;
    const QImage::Format format_;
    PagePhotos photos_;
    std::map<int, Exact> exact_;
    std::map<int, std::vector<pdf::Rect>> pictures_;  // (each page is run through for them)
};

} // namespace on::gui
