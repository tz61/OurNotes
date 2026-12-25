#include "gui/comment_sign.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace on::gui {

QRectF commentSignPlace(pdf::Document* doc, int page, const QRectF& bounds, const std::vector<QRectF>& rects, QSizeF paper)
{
    const QSizeF size(9, 8);
    QPointF at = bounds.topRight() + QPointF(-3, -6);
    if (!rects.empty() && doc) {
        auto& line = rects.front();
        qreal end = line.right();
        try {
            for (auto& l : doc->text(page).lines) {
                QRectF r(QPointF(l.box.x0, l.box.y0), QPointF(l.box.x1, l.box.y1));
                qreal shared = std::min(r.bottom(), line.bottom()) - std::max(r.top(), line.top());
                // (the rest of its line, also when that is cut in pieces; not the next column's)
                if (!l.vertical && shared > line.height() / 2 && r.left() < end + 9 && r.right() > end)
                    end = r.right();
            }
        } catch (const std::exception&) {
        }
        at = {end + 2.5, line.center().y() - size.height() / 2};
    }
    at.setX(std::min(at.x(), paper.width() - size.width() - 1));
    at.setY(std::max(at.y(), 1.0));
    return {at, size};
}

void drawCommentSign(QPainter& p, const QRectF& b, const QColor& color)
{
    const qreal u = b.width() / 9;
    QPainterPath bubble;
    bubble.addRoundedRect(b.adjusted(0, 0, 0, -1.6 * u), 2 * u, 2 * u);
    QPainterPath tail;
    tail.addPolygon(QPolygonF{{b.left() + 1.8 * u, b.bottom() - 2.4 * u}, {b.left() + 1.8 * u, b.bottom()}, {b.left() + 4.4 * u, b.bottom() - 2.4 * u}});
    const bool bright = qGray(color.rgb()) > 150;
    p.fillPath(bubble.united(tail), bright ? color.darker(112) : color);
    p.setPen(QPen(bright ? QColor(0, 0, 0, 170) : QColor(255, 255, 255, 230), 0.8 * u, Qt::SolidLine, Qt::RoundCap));
    for (qreal y : {2.2, 4.2})
        p.drawLine(QPointF(b.left() + 2 * u, b.top() + y * u), QPointF(b.left() + (y < 3 ? 7 : 5.4) * u, b.top() + y * u));
}

} // namespace on::gui
