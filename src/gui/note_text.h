#pragma once

#include <QColor>
#include <QFont>
#include <QString>
#include <QTextCursor>
#include <QTextFormat>

class QRegularExpression;
class QTextDocument;
class QTextTableCell;

class QKeyEvent;
class QTextBlock;

// What a note's text looks like and how text comes into it, for the note editor (Widgets)
// and the phone's (Qt Quick).
namespace on::gui {

// What is typed after a link: not more of it, in its colour, underlined.
QTextCharFormat withoutLink(QTextCharFormat f);
// Back to the note's own font: the format names no family. An empty family list is not
// that: Qt then picks a fallback, on macOS Apple Color Emoji, whose spaces and digits are
// three or four times as wide and whose lines are taller. Pasted text looked spread out,
// and so did what was typed after it or after `code`.
void useNoteFont(QTextCharFormat& f);
// Code's font, as `code` typed makes it: the system's fixed-width one. (Its lines as high with
// Chinese in them as without: see evenLines.)
QStringList codeFamilies();
void useCodeFont(QTextCharFormat& f);
bool isCodeFormat(const QTextCharFormat& f);  // in a fixed-width font
// Enter on an empty line of plain text: another one under it. False: not on such a line. (Qt takes
// the first Enter on an empty line only to drop its format, to end a list or a quote; and a plain
// line had one as well, the room around it, so that Enter did nothing there the first time.)
bool enterOnEmptyLine(QTextCursor& c);
// No room around paragraphs, headings, lists, quotes or code beyond their lines' own: the
// next paragraph is as far below as the next line of the same one (Qt puts 12 px above and
// below each, more for headings). Notes open, and HTML is pasted, with this style sheet;
// pasted documents are evened out as well, as their own margins win over it.
QString noteStyleSheet();
constexpr qreal kHeadingRoom = 14;  // over a heading (the one thing with room around it)
void noParagraphSpacing(QTextDocument* doc);
// How far a list stands in, in text of this font: as much as a number of two digits takes
// ("10. "), which stands before the text. (Qt's own, 40 px at any size, is half empty.)
qreal noteListIndent(const QFont& font);

// LaTeX in text: $$…$$, and $…$ with no space inside its signs and no digit after it
// ("$5 and $10" is not a formula). Code has $ of its own: one just after a letter, digit
// or _ does not open a formula (R's df$x), nor does one just before a letter or { close it
// (the shell's "$A/$B", PHP's $a.$b), but for an ending ($n$th, $x$s). (Each part matched
// one way only: a $$ never closed is not tried at each place in the text after it.)
const QRegularExpression& latexInText();
// A formula has the colour of the text it was typed in (or was given): that colour and
// nothing else of `from`, also when hidden for contrast in dark mode (see adaptNoteColors).
void copyTextColor(const QTextCharFormat& from, QTextCharFormat& to);
// The format of a formula's picture, in the colour of `text`
QTextImageFormat mathFormat(const QString& latex, bool display, const QTextCharFormat& text = {});
// LaTeX written in pasted rich text becomes formulas, in the colour of its text; one alone
// on its line, $$…$$, is centred. Not in code (<pre>, <code>): its $ are its own.
void formulasFromText(QTextDocument* doc);

// Character format for text in a heading of `level` (0: a paragraph): sizes relative to
// the note's font, as loading <h1>… gives them (so they look the same after a reload and
// follow the note's text size).
QTextCharFormat headingCharFormat(QTextCharFormat f, int level);
// Makes the cursor's paragraph a heading of `level`, or a plain paragraph (0).
void applyHeading(QTextCursor cursor, int level);

// Too near the background to read (dark on dark). Not a colour of the colour menu: those are
// read on either background (Green is no lighter than 90 above the dark one, but is read).
bool unreadableOn(const QColor& color, const QColor& base);
// A colour too near the background to read (dark on dark): shown in the text's colour, kept
// (as adaptNoteColors does).
bool hideUnreadable(QTextCharFormat& f, const QColor& base);
// The colour the text was given, also when another is shown for it; invalid: none
QColor ownColor(const QTextCharFormat& f);
// Text in a colour that is read on `base`, or on the highlight it has (in the dark, white words
// on yellow were not): its own as far as it is. What is shown instead is not saved.
void showReadable(QTextCharFormat& f, const QColor& base);

// Text to be pasted, with a note's fonts and spacing; foreign: from another program (see
// asNoteText), else copied in a note. base, link: the note's background and its links' colour.
void asNote(QTextDocument* doc, bool foreign, const QColor& base, const QColor& link);
// Text from the clipboard: is it Markdown (headings, lists, tables, bold, code, links in it)
bool looksLikeMarkdown(const QString& text);
// Such text, or any other, as a note's: its LaTeX as formulas, Markdown as what it stands for
void readText(const QString& source, bool markdown, QTextDocument* out);
void alignCell(QTextTableCell cell, Qt::Alignment align);
// In the same table's cell, or both in none
bool sameCell(const QTextDocument* doc, int position, int other);
// An empty paragraph taken out: the next one, in the same cell, takes its place
void removeEmptyBlock(const QTextBlock& block);
// Delete, Backspace, and those of a word, where they would reach over the edge of a table or of
// one of its cells: Qt then empties cells, takes the whole table, or (Delete at a table's end)
// crashes. They stop at it; an empty line beside a table goes. True: done.
bool deleteAtTable(QTextCursor& cursor, const QKeyEvent* key);
// Delete or Backspace beside a formula: it goes as a step to undo that more can be joined to, the
// numbers of those after it (Qt's own, for one letter, is none such). A reference to one, (1), goes as
// a whole, as well. True: done.
bool deleteFormula(QTextCursor& cursor, const QKeyEvent* key);
// A note just opened (noteHtmlForEditor): formulas on their lines, tables, captions.
void prepareNote(QTextDocument* doc);
// Text colours that are unreadable on the current background (black text from a
// light theme in dark mode, and vice versa) are shown in the normal text colour; the
// original is kept in kOriginalForegroundProperty and written back when saving.
void adaptNoteColors(QTextDocument* doc, const QColor& base, const QColor& link);

} // namespace on::gui
