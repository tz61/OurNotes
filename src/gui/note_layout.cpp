#include "gui/note_layout.h"

#include <QPointer>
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
