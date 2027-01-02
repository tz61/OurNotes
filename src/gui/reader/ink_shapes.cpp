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

}  // namespace on::gui
