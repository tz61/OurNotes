#pragma once

#include <QString>

#include <cstdint>
#include <string>

#include "core/json.h"
#include "core/util.h"
#include "formats/metadata.h"

// Items made of what was found online, for the desktop and the phone.
namespace on::gui {

// Create an item (and its child notes) from importer/lookup output.
Json createFromImport(int64_t libraryId, Json data, const std::string& collectionKey);
// Make `item` (found metadata) the parent of a standalone attachment; returns the new
// parent's key, or an empty string if the attachment already has a parent.
QString applyMetadataMatch(int64_t libraryId, const QString& attachmentKey, const Json& item);
// arXiv's PDF of an item found by `id`, into `dir` (made for it); empty when it is not there,
// or cannot be had. Goes online: from a worker thread.
fs::path arxivPdf(const formats::Identifier& id, const Json& item, const fs::path& dir);

} // namespace on::gui
