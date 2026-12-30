#pragma once

#include <QString>
#include <QTextCursor>

#include <functional>
#include <vector>

class QTextBlock;
class QTextDocument;

namespace on::gui {

// The numbers of a note's formulas (core/formula_tag.h): a displayed one has it in its LaTeX, and
// the counted ones are 1, 2, 3... from the top, tables and all. All of these change formulas with
// `step`, whose edit block is the step to undo.
//
// One written for a line of text, $…$, that is a paragraph by itself can have one as well: it is a
// displayed one from then on, $$…$$ in the middle of its line (elsewhere numbers are not known of
// others). In a table's cell it is what the cell says, x or 6, and has none.

// Counts them again, and has what refers to them say their numbers, (?) where there is none; false: all
// was right, or the source of one is open (they wait for it). `others`: what refers to formulas of
// other notes as well, which are looked up in the library.
bool countFormulas(QTextDocument* doc, const std::function<QTextCursor()>& step, bool others = false);
// The formula at `at` counted from now on, or without a number, whatever it was; false: it is none
// that can have one. (Then countFormulas.)
bool setFormulaNumbered(QTextCursor& step, int at, bool on);
// All that have none counted; or those counted no longer (one written by hand stays)
int setFormulasNumbered(QTextCursor& step, bool on);

bool canHaveNumber(const QTextBlock& block);  // it is one formula, of either kind
// $…$ that is a paragraph by itself made a displayed one, $$…$$, as it is once its line is written
// (numbered, where new ones are); false: it is none such
bool displayIfAlone(QTextCursor& step, const QTextBlock& block);
bool isAloneInline(const QTextBlock& block);
struct FormulaNumbers {
    int without = 0, counted = 0, written = 0;
};
FormulaNumbers formulaNumbers(const QTextDocument* doc);

// --- references: links to a formula, or a heading, of a note (core/links.h) ---

// The note's own link, ournotes://item/<library>/<note>, for those in it (a document's property)
constexpr const char* kNoteLinkProperty = "ournotes-note-link";
void setNoteLink(QTextDocument* doc, int64_t libraryId, const QString& key);

struct NoteFormula {
    int at = 0;
    QString latex;   // without its number
    QString number;  // "(1)"; empty: it has none
};
std::vector<NoteFormula> formulasOf(const QTextDocument* doc);  // those that can have a number
// The link to the formula at `at`, which gets a number that is counted if it has none, and a name
// (with `step`); empty: it is no such formula, or the note has no link of its own yet
QString linkToFormula(QTextCursor& step, int at);
QString linkToHeading(const QTextDocument* doc, const QString& words);
// Is it a link to a place in this note; and where that is: a position, -1 when it is not there (any more)
bool isPlaceHere(const QTextDocument* doc, const QString& url);
int placeOfLink(const QTextDocument* doc, const QString& url);
// What a link to a formula or a heading says in the text: "(1)", the heading; empty: it is no such link,
// or leads nowhere
QString wordsOfPlace(const QTextDocument* doc, const QString& url);
// What was copied in this note, or another, pasted: a formula that is here keeps its name to itself
void dropKnownNames(QTextDocument* pasted, const QTextDocument* into);

// Whether formulas written anew have a counted number: /notes/numberFormulas, on this device
bool numbersNewFormulas();
void setNumbersNewFormulas(bool on);
QString asNewFormula(const QString& latex, bool display);  // as it is put into the note then

} // namespace on::gui
