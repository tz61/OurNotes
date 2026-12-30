#pragma once

#include <QString>
#include <QTextCursor>

#include <functional>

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

// Counts them again; false: they were right, or the source of one is open (they wait for it).
bool countFormulas(QTextDocument* doc, const std::function<QTextCursor()>& step);
// The formula at `at` counted from now on, or without a number, whatever it was; false: it is none
// that can have one. (Then countFormulas.)
bool setFormulaNumbered(QTextCursor& step, int at, bool on);
// All that have none counted; or those counted no longer (one written by hand stays)
int setFormulasNumbered(QTextCursor& step, bool on);

bool canHaveNumber(const QTextBlock& block);  // it is one formula, of either kind
struct FormulaNumbers {
    int without = 0, counted = 0, written = 0;
};
FormulaNumbers formulaNumbers(const QTextDocument* doc);

// Whether formulas written anew have a counted number: /notes/numberFormulas, on this device
bool numbersNewFormulas();
void setNumbersNewFormulas(bool on);
QString asNewFormula(const QString& latex, bool display);  // as it is put into the note then

} // namespace on::gui
