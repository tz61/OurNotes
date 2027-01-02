#pragma once

#include <QColor>
#include <QImage>
#include <QRectF>
#include <QString>

#include <utility>
#include <vector>

namespace on::gui {

struct MathImage {
    QImage image;     // device pixels (devicePixelRatio set)
    qreal width = 0;  // logical pixels
    qreal ascent = 0;   // above the baseline
    qreal descent = 0;  // below the baseline
    bool ok = true;     // false: the LaTeX could not be parsed (image shows the source)
    QString error;
};

// Renders LaTeX math with MicroTeX. GUI thread only; results are cached.
// Inline formulas use text style, display formulas display style.
MathImage renderMath(const QString& latex, bool display, qreal pixelSize, const QColor& color, qreal dpr);
bool mathDrawn(const QString& latex, bool display, qreal pixelSize, const QColor& color, qreal dpr);  // is it cached
// How large it is, without its image: a fifth of the work, for what is laid out and not seen yet.
MathImage measureMath(const QString& latex, bool display, qreal pixelSize, qreal dpr);

// Every sign and line of a formula as it is drawn, in that order: where it is in the image, and its
// colour. asDrawn: with its colours as they are shown (see drawnColors), else as they are written.
// (For what is where in it: math_parts.h.) None where it cannot be drawn.
struct MathSign {
    QRectF rect;
    QRgb color = 0;
};
std::vector<MathSign> mathSigns(const QString& latex, bool display, qreal pixelSize, qreal dpr, bool asDrawn = true);
// How many arguments a command takes, and where it takes one in [ ]: before the first of them (1),
// after it (2), nowhere (0). One not known: none.
std::pair<int, int> mathArguments(const QString& command);

// A formula's number (core/formula_tag.h) is no part of what is drawn beside or under it: the formula
// without it, and the number as LaTeX, \text{(1)}; empty: it has none.
QString mathBody(const QString& latex);
QString mathNumber(const QString& latex);

// Notes keep formulas as document images named "math:i:<base64url>" (inline) or
// "math:d:<base64url>" (display), so the LaTeX travels with the image; its line breaks
// as plainLineBreaks makes them.
QString mathResourceName(const QString& latex, bool display);
// Line breaks in LaTeX as LaTeX writes them (\n): Qt's line and paragraph separators (a
// <br> or a paragraph's end in pasted rich text, Shift+Enter in a formula's source) and CR.
// MicroTeX took a separator for something huge: "The formula is too large to show".
QString plainLineBreaks(QString latex);
bool parseMathResourceName(const QString& name, QString* latex, bool* display);

// Lines aligned at their &: a &= b \\ &= c, which LaTeX has only in an environment, in one
// (aligned). Any other formula as it is.
QString alignedLatex(const QString& latex);
// A next line, its = under the one of the line before: what is put in at a place of the LaTeX,
// and where an & goes first, the formula having none yet (-1: nowhere).
struct AlignedLine {
    int mark = -1;
    QString text;
};
AlignedLine alignedLine(const QString& latex, int at);

} // namespace on::gui
