#pragma once

#include <QString>

#include <cstdint>

#include "core/json.h"

class QTextDocument;

namespace on::gui {

// Where a note is read, kept as the page of a PDF is: in a setting of its library, which is synced,
// so that it opens there on every device. Lines are as long as each screen is wide, so it is not how
// far down one is, but the paragraph at the top, and the letter in it; and as the note may have been
// written in since, how that paragraph begins and what it is under:
// {"block": 57, "heading": "3 Training", "words": "The loss is", "letter": 12}.
Json notePlaceAt(const QTextDocument* doc, int position);
int positionOfNotePlace(const QTextDocument* doc, const Json& place);  // 0: its beginning

void keepNotePlace(int64_t libraryId, const QString& key, const QTextDocument* doc, int position);
int keptNotePlace(int64_t libraryId, const QString& key, const QTextDocument* doc);  // 0 also when none is

} // namespace on::gui
