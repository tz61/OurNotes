#include "gui/note_marks.h"

#include <QAbstractTextDocumentLayout>
#include <QFontInfo>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextTable>

#include <algorithm>

#include "gui/math_render.h"
#include "gui/math_text.h"
#include "gui/note_html.h"
#include "gui/note_text.h"

namespace on::gui {

namespace {

enum class Ground { None, Quote, Code };

Ground groundOf(const QTextBlock& block)
{
    const auto f = block.blockFormat();
    if (f.nonBreakableLines())
        return Ground::Code;
    return !block.textList() && f.leftMargin() >= 20 && f.headingLevel() == 0 ? Ground::Quote : Ground::None;
}

// (in the same frame, one after the other)
bool together(const QTextBlock& a, const QTextBlock& b)
{
    return a.isValid() && b.isValid() && groundOf(a) == groundOf(b) && a.document()->frameAt(a.position()) == b.document()->frameAt(b.position()) &&
           a.blockFormat().leftMargin() == b.blockFormat().leftMargin();
}

// (Where a block is, Qt says without what it stands in: its lines have that)
void inlineCode(const QTextBlock& block, const QRectF& place, std::vector<NoteMark>& out)
{
    const auto* layout = block.layout();
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto fragment = it.fragment();
        const auto f = fragment.charFormat();
        const bool source = f.hasProperty(kMathSourceProperty);
        if (f.isImageFormat() || !(source || isCodeFormat(f)))
            continue;
        const int start = fragment.position() - block.position(), end = start + fragment.length();
        const qreal em = QFontInfo(f.font()).pixelSize();
        for (int i = 0; i < layout->lineCount(); ++i) {
            const auto line = layout->lineAt(i);
            const int from = std::max(start, line.textStart()), to = std::min(end, line.textStart() + line.textLength());
            if (from >= to)
                continue;
            const qreal a = line.cursorToX(from), b = line.cursorToX(to), stand = line.y() + line.ascent();
            if (b - a > 1)
                out.push_back({source ? NoteMark::FormulaSource : NoteMark::InlineCode, QRectF(place.left() + std::min(a, b) - 3, place.top() + stand - em * 0.98, std::abs(b - a) + 6, em * 1.3)});
        }
    }
}

void headerRow(QTextTable* table, std::vector<NoteMark>& out)
{
    if (table->format().headerRowCount() < 1)
        return;
    auto* layout = table->document()->documentLayout();
    const auto f = table->format();
    const qreal in = f.cellPadding() + 0.5;
    const auto first = layout->blockBoundingRect(table->cellAt(0, 0).firstCursorPosition().block());
    qreal bottom = first.bottom() + in;
    if (table->rows() > 1)
        bottom = layout->blockBoundingRect(table->cellAt(1, 0).firstCursorPosition().block()).top() - in;
    const auto end = table->cellAt(0, table->columns() - 1).firstCursorPosition().block();
    const qreal right = layout->blockBoundingRect(end).left() + (end.layout()->lineCount() ? end.layout()->lineAt(0).width() : 0) + in;
    out.push_back({NoteMark::HeaderRow, QRectF(QPointF(first.left() - in, first.top() - in), QPointF(right, bottom))});
}

} // namespace

std::vector<NoteMark> noteMarks(QTextDocument* doc, qreal from, qreal to)
{
    std::vector<NoteMark> out;
    auto* layout = doc->documentLayout();
    layout->documentSize();
    auto block = from > 0 ? doc->findBlock(layout->hitTest(QPointF(0, from), Qt::FuzzyHit)) : doc->begin();
    if (!block.isValid())
        block = doc->begin();
    while (together(block.previous(), block) && groundOf(block) != Ground::None)
        block = block.previous();
    QTextTable* last = nullptr;
    for (; block.isValid(); block = block.next()) {
        auto place = layout->blockBoundingRect(block);
        if (place.top() > to)
            break;
        if (auto* table = qobject_cast<QTextTable*>(doc->frameAt(block.position())); table && table != last) {
            last = table;
            headerRow(table, out);
        }
        const auto ground = groundOf(block);
        if (ground == Ground::None) {
            inlineCode(block, place, out);
            continue;
        }
        if (ground == Ground::Quote)
            inlineCode(block, place, out);
        while (together(block, block.next())) {
            block = block.next();
            if (ground == Ground::Quote)
                inlineCode(block, layout->blockBoundingRect(block), out);
            place |= layout->blockBoundingRect(block);
        }
        if (ground == Ground::Quote) {
            out.push_back({NoteMark::Quote, QRectF(place.left() + block.blockFormat().leftMargin() - 13, place.top() + 2, 3, place.height() - 4)});
        } else {
            const qreal right = std::max(place.right() + 10, doc->textWidth() - doc->documentMargin());
            out.push_back({NoteMark::Code, QRectF(QPointF(place.left() - 10, place.top() - 4), QPointF(right, place.bottom() + 4))});
        }
    }
    return out;
}

std::vector<NoteHeading> noteHeadings(QTextDocument* doc)
{
    std::vector<NoteHeading> out;
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        const int level = block.blockFormat().headingLevel();
        if (level < 1 || doc->frameAt(block.position()) != doc->rootFrame())
            continue;
        QString text;
        std::vector<MathTextRun> runs;
        bool formulas = false;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            QString latex;
            const auto f = it.fragment().charFormat();
            if (!f.isImageFormat()) {
                text += it.fragment().text();
                runs.push_back({MathTextRun::Text, it.fragment().text()});
            } else if (parseMathResourceName(f.toImageFormat().name(), &latex, nullptr)) {
                text += latex;
                // (several the same side by side are one fragment)
                for (int i = 0; i < it.fragment().length(); ++i)
                    runs.push_back({MathTextRun::Inline, mathBody(latex)});
                formulas = true;
            }
        }
        text = text.simplified();
        if (!text.isEmpty())
            out.push_back({level, text, formulas ? asMathText(runs).simplified() : QString(), block.position(),
                           doc->documentLayout()->blockBoundingRect(block).top()});
    }
    return out;
}

} // namespace on::gui
