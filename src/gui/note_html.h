#pragma once

#include <QString>
#include <QTextFormat>

#include <cstdint>

class QTextBlock;
class QTextCharFormat;
class QTextDocument;
class QTextTable;

namespace on::gui {

// Character format properties used by the note editor.
constexpr int kMathSourceProperty = QTextFormat::UserProperty + 11;          // 1 inline / 2 display formula source
constexpr int kOriginalForegroundProperty = QTextFormat::UserProperty + 12;  // colour hidden for contrast
constexpr int kHeadingMarkersProperty = QTextFormat::UserProperty + 13;     // block: a heading shown as "## …"
// A picture's caption: the paragraph under a line of pictures (block), and its text (char:
// shown smaller and gray, which is not saved). Saved as <p class="caption">; Zotero shows
// it as a paragraph under the pictures.
constexpr int kCaptionProperty = QTextFormat::UserProperty + 14;

// Prepare stored note HTML for a QTextDocument: embedded images
// (<img data-attachment-key="KEY">) become "attachment:KEY" resources.
QString noteHtmlForEditor(const QString& html, int64_t libraryId, QTextDocument* doc);
// After that is read into a document (prepareNote does it): the empty paragraphs that are the note's
// are there, and those Qt made of itself, after a table, are not.
void settleEmptyBlocks(QTextDocument* doc);
constexpr QChar kEmptyBlock(0xe0f1);  // (private use: what stands in an empty one meanwhile)
// Zotero's formulas (<span class="math">$…$</span>, <pre class="math">$$…$$</pre>) as
// "math:" images, which the note editor renders: for notes, and for HTML pasted in.
QString mathMarkupToImages(const QString& html);
// A paragraph that is a displayed formula and nothing else, and is saved as one ($$…$$ on a line of its
// own; in a list, or with words beside it, it is saved as one in a line): the kind that can have a number.
bool isDisplayedFormula(const QTextBlock& block);
// A table's first row of <th> cells in a <thead>, which QTextDocument takes for a header
// row (QTextTableFormat::headerRowCount); written back as <th> (documentToNoteHtml).
QString tableHeadersForEditor(const QString& html);
// How tables look in a note: lines around the cells, some room in them, their contents at
// the top of their rows. For a table just made, or one with new rows or columns.
// On the phone (this set on the document, a colour): lines as faint as its others, and more room.
constexpr char kTableLineProperty[] = "noteTableLine";
constexpr const char* kTableBorderProperty = "ournotesTableBorder";  // on the desktop: the theme's
void styleNoteTable(QTextTable* table);
void styleNoteTables(QTextDocument* doc);
// The columns of the note's tables, laid out in lines `width` wide: where one was squeezed (to a
// letter, beside a column of formulas, which cannot be) each has room for some words, `least` or
// what it needs, and the table is as much wider than the lines as it takes. (Not in the note as it
// is saved.) True: a table was changed.
bool fitNoteTables(QTextDocument* doc, qreal width, qreal least);
// The same for lines that cannot be left: no wider than they are, and no word broken while there is
// room. No step to undo, and no change of the note.
bool fitTableColumns(QTextDocument* doc, qreal width);
// A caption's text: smaller and gray (kCaptionProperty).
QTextCharFormat captionCharFormat();
// The block made a caption, or a paragraph again (its text as the paragraph's); and the
// captions the HTML had (see noteHtmlForEditor) made so, once the document has it.
void setCaption(QTextBlock block, bool caption);
void markCaptions(QTextDocument* doc);
// A copy of a note's text, made ready for Qt's HTML (which keeps none of our properties):
// captions marked as markCaptions finds them, their look (and gray) not left on the text,
// colours hidden for contrast (dark mode) as they are.
void markForCopy(QTextDocument* doc);
// Such a copy, read back (into a note): formulas' colours and captions as they were.
void readCopy(QTextDocument* doc);

// Serialise a QTextDocument to clean note HTML in Zotero's format
// (<div data-schema-version="9">…</div>), without Qt's inline styling.
QString documentToNoteHtml(const QTextDocument* doc);

// Annotation comments are plain text in which $…$ and $$…$$ are formulas (as Zotero
// keeps them). As HTML for a note editor, with the formulas rendered:
QString commentHtmlForEditor(const QString& comment);
// and back from the editor's document.
QString documentToComment(const QTextDocument* doc);

} // namespace on::gui
