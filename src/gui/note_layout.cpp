#include "gui/note_layout.h"

#include <QPointer>
#include <QTextBlock>
#include <QTextDocument>

#ifdef OURNOTES_QT_PRIVATE
#include <private/qtextdocumentlayout_p.h>
#endif

#include "gui/rich_text_images.h"

namespace on::gui {

#ifdef OURNOTES_QT_PRIVATE
namespace {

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

    // Undoing several changes in one, Qt can tell of fewer than there were (-6 letters taken, say):
    // a paragraph past those is left without lines, is not seen, and drawing it can crash
    void documentChanged(int from, int removed, int added) override
    {
        QTextDocumentLayout::documentChanged(from, removed, added);
        if (layoutStatus() < 100)
            return;  // (a long note just opened: the rest of it follows)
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

void useNoteLayout(QTextDocument* doc, FittedImageHandler* formulas)
{
#ifdef OURNOTES_QT_PRIVATE
    auto* layout = new NoteLayout(doc, formulas);
    doc->setDocumentLayout(layout);
#endif
    doc->documentLayout()->registerHandler(QTextFormat::ImageObject, formulas);
}

} // namespace on::gui
