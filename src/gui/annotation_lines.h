#pragma once

#include <QPointF>
#include <QRectF>

#include <algorithm>
#include <cmath>

// The lines that mark something on a page, the same on the computer and on the phone: how thick they
// are drawn, and where an area is taken hold of.
namespace on::gui {

// --- how thick (see schema::kLineWidths: 2 is the usual one, 1 half as thick, 4 twice)

// In the pixels of `usual`, the line's as it always was; never too thin to be seen.
inline double lineAt(double usual, double width) { return std::max(1.0, usual * width / 2); }

// An area's line, with `scale` pixels to a point
inline double areaLine(double width, double scale) { return lineAt(std::max(1.5, 1.5 * scale), width); }

// The line under a text's rectangle: a thicker one goes to both sides, not up into the letters alone
inline QRectF underlinePlace(const QRectF& text, double width)
{
    const double usual = std::max(1.5, text.height() * 0.09), thick = lineAt(usual, width);
    return {text.left(), text.bottom() - (usual + thick) / 2, text.width(), thick};
}

// Whether the line under a text's rectangle is taken hold of there, as far over and under it as `reach`
// says: the words themselves are the page's, to be selected.
inline bool onUnderline(const QRectF& text, QPointF pt, double width, double reach)
{
    return underlinePlace(text, width).adjusted(0, -reach, 0, reach).contains(pt);
}

// --- an area is taken hold of by its line alone: what is inside is the page's, its text to be selected
// and its links and marks to be clicked

// How far a point is from the line, inside the box or outside.
inline double awayFromLine(const QRectF& box, QPointF pt)
{
    const double x = std::max(box.left() - pt.x(), pt.x() - box.right()), y = std::max(box.top() - pt.y(), pt.y() - box.bottom());
    return x <= 0 && y <= 0 ? std::min(-x, -y) : std::hypot(std::max(x, 0.0), std::max(y, 0.0));
}

// Whether the line is taken hold of there, as far from it as `outside` and `inside` say. Of a small box
// at least the middle half, both ways, stays the page's.
inline bool onLine(const QRectF& box, QPointF pt, double outside, double inside)
{
    const bool in = pt.x() > box.left() && pt.x() < box.right() && pt.y() > box.top() && pt.y() < box.bottom();
    return awayFromLine(box, pt) <= (in ? std::min(inside, std::min(box.width(), box.height()) / 4) : outside);
}

} // namespace on::gui
