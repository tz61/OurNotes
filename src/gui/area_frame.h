#pragma once

#include <QPointF>
#include <QRectF>

#include <algorithm>
#include <cmath>

namespace on::gui {

// An area marked on a page is taken hold of by its line alone, the same on the computer and on the
// phone: what is inside is the page's, its text to be selected and its links and marks to be clicked.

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
