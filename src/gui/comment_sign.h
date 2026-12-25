#pragma once

#include <QColor>
#include <QRectF>
#include <QSizeF>

#include <vector>

#include "pdf/document.h"

class QPainter;

namespace on::gui {

// The sign of an annotation that has a comment, the same on the computer and on the phone: a
// speech bubble in its colour, as large on the page as a letter or two.

// Where (page points): beside the text the comment is about, past the end of its line, over no
// words; of a drawing or a picture (without `rects`) at its upper right.
QRectF commentSignPlace(pdf::Document* doc, int page, const QRectF& bounds, const std::vector<QRectF>& rects, QSizeF paper);
void drawCommentSign(QPainter& p, const QRectF& place, const QColor& color);

} // namespace on::gui
