#pragma once

#include <QRectF>
#include <QString>

#include <vector>

class QTextDocument;

namespace on::gui {

// What a note's text is drawn with besides itself, where it is laid out: a line beside a quote,
// a ground under code (a block of it, and `some` in a line), under a formula's source while it is
// written, and under a table's header row. For the desktop to paint and the phone to place;
// nothing of it is in the note.
struct NoteMark {
    enum Kind { Quote, Code, InlineCode, HeaderRow, FormulaSource };
    Kind kind;
    QRectF rect;
};
// Those seen from `from` to `to` (in the document's coordinates)
std::vector<NoteMark> noteMarks(QTextDocument* doc, qreal from = 0, qreal to = 1e9);

// The note's headings, for going to one
struct NoteHeading {
    int level = 1;
    QString text;   // (a formula in it as its LaTeX)
    QString drawn;  // with its formulas, as drawMathText and drawMathLine take it; empty: it has none
    int position = 0;
    qreal y = 0;
};
std::vector<NoteHeading> noteHeadings(QTextDocument* doc);

} // namespace on::gui
