#pragma once

#include <QString>

#include <string>

#include "core/json.h"

namespace on::gui {

// The words for what a sync did (sync::SyncHistory) and for its conflicts, in the desktop's
// windows and on the phone's pages.
QString syncTimeText(const std::string& iso);  // "Today 14:05"
QString syncKindText(const std::string& kind);  // "Annotation", "Journal Article"
QString syncChangeKind(const Json& change);  // the same, of a setting what it is: "Reading time", "Reading place"
QString syncActionText(const std::string& action);
QString syncRunText(const Json& run);  // "↓ 3 received  ↑ 1 sent", or what went wrong
QString syncChangeTitle(const Json& change);
QString syncChangeText(const Json& change);  // its kind and title: "Note  “…”"
QString conflictTitle(const Json& data);  // what one side of a conflict was called

} // namespace on::gui
