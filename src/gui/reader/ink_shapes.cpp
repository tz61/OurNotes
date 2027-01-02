#include "gui/reader/ink_shapes.h"

#include <algorithm>
#include <cmath>

namespace on::gui {

InkMode inkModeNamed(const QString& name)
{
    if (name == "line")
        return InkMode::Line;
    if (name == "arrow")
        return InkMode::Arrow;
    return InkMode::Freehand;
}

QString inkModeName(InkMode mode)
{
    switch (mode) {
    case InkMode::Line:
        return "line";
    case InkMode::Arrow:
        return "arrow";
    case InkMode::Freehand:
        break;
    }
    return "freehand";
}

const char* inkModeLabel(InkMode mode)
{
    switch (mode) {
    case InkMode::Line:
        return "Line";
    case InkMode::Arrow:
        return "Arrow";
    case InkMode::Freehand:
        break;
    }
    return "Freehand";
}

const char* inkModeIcon(InkMode mode)
{
    switch (mode) {
    case InkMode::Line:
        return "tool-line";
    case InkMode::Arrow:
        return "tool-arrow";
    case InkMode::Freehand:
        break;
    }
    return "tool-ink";
}

const char* inkModeGlyph(InkMode mode)
{
    switch (mode) {
    case InkMode::Line:
        return "line";
    case InkMode::Arrow:
        return "arrow";
    case InkMode::Freehand:
        break;
    }
    return "pen";
}

std::vector<QPolygonF> inkShape(InkMode mode, QPointF from, QPointF to, double width)
{
    QPointF d = to - from;
    const double len = std::hypot(d.x(), d.y());
    if (len < 1e-6)
        return {};
    std::vector<QPolygonF> paths;
    paths.push_back(QPolygonF{from, to});
    if (mode != InkMode::Arrow)
        return paths;
    const QPointF u = d / len;
    const QPointF n(-u.y(), u.x());
    double head = std::max(8.0, width * 4.5);
    head = std::min(head, len * 0.45);
    const double wing = head * 0.55;
    const QPointF back = to - u * head;
    paths.push_back(QPolygonF{back + n * wing, to});
    paths.push_back(QPolygonF{back - n * wing, to});
    return paths;
}

bool eraseStroke(const QPolygonF& stroke, QPointF at, double reach, std::vector<QPolygonF>* kept)
{
    std::vector<QPolygonF> pieces;
    QPolygonF piece;
    bool touched = false;
    auto cut = [&] {
        double length = 0;
        for (int i = 1; i < piece.size(); ++i)
            length += std::hypot(piece[i].x() - piece[i - 1].x(), piece[i].y() - piece[i - 1].y());
        if (length >= 1)
            pieces.push_back(piece);
        piece.clear();
        touched = true;
    };
    auto within = [&](QPointF p) { return std::hypot(p.x() - at.x(), p.y() - at.y()) < reach; };
    for (int i = 0; i < stroke.size(); ++i) {
        const QPointF to = stroke[i];
        if (i == 0) {
            within(to) ? cut() : piece.push_back(to);
            continue;
        }
        // the part of the way from the last point that is within reach: from + t * d, t from `in` to `out`
        const QPointF from = stroke[i - 1], d = to - from, f = from - at;
        const double a = QPointF::dotProduct(d, d), b = QPointF::dotProduct(f, d), c = QPointF::dotProduct(f, f) - reach * reach;
        const double under = b * b - a * c;
        double in = 1, out = 0;
        if (a > 0 && under > 0) {
            in = std::max(0.0, (-b - std::sqrt(under)) / a);
            out = std::min(1.0, (-b + std::sqrt(under)) / a);
        } else if (within(to)) {
            in = 0;
            out = 1;
        }
        if (in >= out) {
            piece.push_back(to);
            continue;
        }
        if (in > 0)
            piece.push_back(from + d * in);
        cut();
        if (out < 1)
            piece << from + d * out << to;
    }
    if (!touched)
        return false;
    cut();
    kept->insert(kept->end(), pieces.begin(), pieces.end());
    return true;
}

}  // namespace on::gui
