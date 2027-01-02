#include "gui/note_layout.h"

#include <QFontMetricsF>
#include <QPointer>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextTable>

#ifdef OURNOTES_QT_PRIVATE
#include <private/qtextdocument_p.h>
#include <private/qtextdocumentlayout_p.h>
#include <private/qtextengine_p.h>
#endif

#include "gui/rich_text_images.h"

namespace on::gui {

#ifdef OURNOTES_QT_PRIVATE
namespace {

// What does not begin a line: it belongs to the word, or the formula, before it
bool closesText(QChar c)
{
    static const QString marks = QString::fromUtf8("，。、；：！？）］｝〕】》〉」』”’…—,.;:!?)]}%");
    return marks.contains(c);
}

class NoteLayout : public QTextDocumentLayout {
public:
    NoteLayout(QTextDocument* doc, FittedImageHandler* formulas) : QTextDocumentLayout(doc), formulas_(formulas) {}

protected:
    void resizeInlineObject(QTextInlineObject item, int pos, const QTextFormat& format) override
    {
        QTextDocumentLayout::resizeInlineObject(item, pos, format);
        if (auto line = formulas_ ? formulas_->formulaOnLine(document(), pos, format) : std::nullopt) {
            item.setWidth(line->width);
            item.setAscent(line->ascent);
            item.setDescent(line->descent);
        }
    }

    // Called as the formula is put on the line, which Qt ends after a formula whatever follows: a
    // full stop then stood alone on the next one. Where it does not fit, the line is let be as much
    // longer as half of it (a Chinese one is empty there), or the formula goes to the next line too.
    void positionInlineObject(QTextInlineObject item, int position, const QTextFormat& format) override
    {
        QTextDocumentLayout::positionInlineObject(item, position, format);
        const auto block = document()->findBlock(position);
        const auto* layout = block.layout();
        auto* engine = layout ? layout->engine() : nullptr;
        if (!engine || !engine->layoutData || engine->lines.isEmpty())
            return;
        const QString& text = engine->layoutData->string;  // (with what the keyboard holds in it)
        auto& line = engine->lines.last();
        const int at = position - block.position();
        int end = at + 1;
        while (end < text.size() && closesText(text[end]))
            ++end;
        if (end == at + 1 || at < line.from)
            return;
        const int part = engine->findItem(at + 1);
        if (part < 0)
            return;
        const QFontMetricsF font(engine->font(engine->layoutData->items.at(part)));
        const qreal marks = font.horizontalAdvance(text.mid(at + 1, end - at - 1)), last = font.horizontalAdvance(text[end - 1]);
        const qreal before = engine->width(line.from, at - line.from).toReal(), width = line.width.toReal();
        const qreal over = before + item.width() + marks - width;
        if (over <= 0 || before + item.width() > width)
            return;  // (all of it fits, or the formula itself does not)
        if (over <= last / 2) {
            line.width += QFixed::fromReal(over) + QFixed::fromFixed(1);
            return;
        }
        const auto* breaks = engine->attributes();
        for (int i = line.from + 1; breaks && i <= at; ++i)
            if (breaks[i].lineBreak || text[i - 1].isSpace() || text[i - 1] == QChar::ObjectReplacementCharacter) {
                item.setWidth(width + 1);  // (measured again on the next line)
                return;
            }
    }

    // Undoing several changes in one, Qt can tell of fewer than there were (-6 letters taken, say),
    // and it loses its place when a change comes before all of a long note is laid out: paragraphs
    // are left without lines, are not seen, and drawing them can crash
    void documentChanged(int from, int removed, int added) override
    {
        QTextDocumentLayout::documentChanged(from, removed, added);
        if (layoutStatus() < 100) {
            if (from == 0 && added == document()->characterCount())
                return;  // (a long note just opened: the rest of it follows)
            documentSize();  // (all of it now)
        }
        for (auto block = document()->begin(); block.isValid(); block = block.next()) {
            const auto* text = block.layout();
            const auto last = text->lineCount() ? text->lineAt(text->lineCount() - 1) : QTextLine();
            if (block.isVisible() && (!last.isValid() || last.textStart() + last.textLength() < block.length() - 1)) {
                const int all = document()->characterCount();
                return QTextDocumentLayout::documentChanged(0, all, all);
            }
        }
    }

private:
    QPointer<FittedImageHandler> formulas_;
};

} // namespace
#endif

bool setFormatsQuietly(QTextDocument* doc, const std::vector<std::pair<QTextTable*, QTextTableFormat>>& tables)
{
#ifdef OURNOTES_QT_PRIVATE
    if (tables.empty())
        return false;
    auto* formats = QTextDocumentPrivate::get(doc)->formatCollection();
    for (auto& [table, format] : tables) {
        formats->setObjectFormatIndex(table->objectIndex(), formats->indexForFormat(format));
        doc->markContentsDirty(table->firstPosition(), table->lastPosition() - table->firstPosition());  // (not what is between them)
    }
    return true;
#else
    Q_UNUSED(doc);
    Q_UNUSED(tables);
    return false;
#endif
}

void useNoteLayout(QTextDocument* doc, FittedImageHandler* formulas)
{
#ifdef OURNOTES_QT_PRIVATE
    auto* layout = new NoteLayout(doc, formulas);
    doc->setDocumentLayout(layout);
#endif
    doc->documentLayout()->registerHandler(QTextFormat::ImageObject, formulas);
}

} // namespace on::gui
