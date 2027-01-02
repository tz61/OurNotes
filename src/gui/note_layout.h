#pragma once

#include <QTextFormat>

#include <utility>
#include <vector>

class QTextDocument;
class QTextTable;

namespace on::gui {

class FittedImageHandler;

// Lays a note out with its formulas on the line the words stand on, taking of the line only what
// they reach above and below it: a line with one is as high as the next, unless the formula is
// higher. (Qt has a formula's middle at the middle of the line, and needs as much room under the
// line as over it.) For a document that no view shows yet. Without Qt's private headers it is
// Qt's own layout, and its lines uneven.
void useNoteLayout(QTextDocument* doc, FittedImageHandler* formulas);

// How tables are laid out, changed with no step to undo. False: none was, or it cannot be here.
bool setFormatsQuietly(QTextDocument* doc, const std::vector<std::pair<QTextTable*, QTextTableFormat>>& tables);

} // namespace on::gui
