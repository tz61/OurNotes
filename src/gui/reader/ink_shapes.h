#pragma once

#include <QPointF>
#include <QPolygonF>
#include <QString>

#include <vector>

namespace on::gui {

// How the Draw tool marks the page: a freehand stroke, a straight line, or an arrow.
enum class InkMode { Freehand, Line, Arrow };

InkMode inkModeNamed(const QString& name);          // unknown: Freehand
QString inkModeName(InkMode mode);                  // "freehand", "line", "arrow"
const char* inkModeLabel(InkMode mode);             // for tr(): "Freehand", "Line", "Arrow"
const char* inkModeIcon(InkMode mode);              // desktop toolbar icon
const char* inkModeGlyph(InkMode mode);             // phone glyph

// Paths of a line or an arrow from `from` to `to`, in the same units. The arrow's head
// is sized for `width` (and shortened when the shaft is short). A line of no length is empty.
std::vector<QPolygonF> inkShape(InkMode mode, QPointF from, QPointF to, double width);

// What the eraser leaves of a stroke, rubbing out what is nearer to `at` than `reach`: its pieces, cut
// where the eraser's edge crosses it (a straight line has points at its ends alone). Specks of it are
// not left. False: it was not touched, and nothing is added to `kept`.
bool eraseStroke(const QPolygonF& stroke, QPointF at, double reach, std::vector<QPolygonF>* kept);

}  // namespace on::gui
