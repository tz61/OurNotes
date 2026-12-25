#pragma once

#include <QColor>
#include <QFont>
#include <QRectF>
#include <QString>

#include <vector>

class QPainter;

namespace on::gui {

// Plain text with formulas in it, as in a text box on a PDF's page: $...$ in a line,
// $$...$$ on a line of its own.
struct MathTextRun {
    enum Kind { Text, Inline, Display } kind = Text;
    QString text;  // without the $ signs
};
// A $ is a formula's when what it encloses begins and ends without a space and no digit
// follows ("$5 and $6" is text); \$ is a $.
std::vector<MathTextRun> mathTextRuns(const QString& text);

// Draws it wrapped to the box's width from its top left (not clipped to its height), a
// formula that cannot be rendered as its source. Returns the height taken; without a
// painter, only that.
qreal drawMathText(QPainter* p, const QRectF& box, const QString& text, const QFont& font, const QColor& color,
                   qreal dpr);

// The text of a text box on a page, plain or with formulas: wrapped to the box's width, a word
// longer than a line broken, not clipped to its height. Returns the height taken, as above.
qreal drawBoxText(QPainter* p, const QRectF& box, const QString& text, const QFont& font, const QColor& color, qreal dpr);

// The height, in points, that a text box `width` points wide needs for its text.
qreal boxTextHeight(const QString& text, QFont font, qreal fontSize, qreal width);

} // namespace on::gui
