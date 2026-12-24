#include "gui/new_items.h"

#include <algorithm>

#include "gui/app_context.h"
#include "gui/common.h"

namespace on::gui {

Json createFromImport(int64_t libraryId, Json data, const std::string& collectionKey)
{
    auto& lib = AppContext::get().library();
    Json notes = data.value("_notes", Json::array());
    data.erase("_notes");
    data.erase("_files");
    data.erase("_attachments");
    if (!collectionKey.empty())
        data["collections"] = Json::array({collectionKey});
    auto item = lib.createItem(libraryId, data);
    for (auto& n : notes)
        if (n.is_string())
            lib.createNote(libraryId, n.get<std::string>(), jstr(item, "key"));
    return item;
}

QString applyMetadataMatch(int64_t libraryId, const QString& attachmentKey, const Json& item)
{
    auto& lib = AppContext::get().library();
    auto att = lib.item(libraryId, ss(attachmentKey));
    if (!att || !jstr(*att, "parentItem").empty())
        return {};
    // the new parent takes over the attachment's collections and tags (typed for the paper,
    // as the browser's connector saved its PDF)
    auto collections = att->value("collections", Json::array());
    auto tags = att->value("tags", Json::array());
    Library::BatchGuard batch(lib);
    auto parent = createFromImport(libraryId, item, {});
    if (!collections.empty() || !tags.empty())
        lib.updateItem(libraryId, jstr(parent, "key"), [&](Json& d) {
            if (!collections.empty())
                d["collections"] = collections;
            auto& own = d["tags"];
            if (!own.is_array())
                own = Json::array();
            for (auto& t : tags)
                if (std::none_of(own.begin(), own.end(), [&](const Json& o) { return jstr(o, "tag") == jstr(t, "tag"); }))
                    own.push_back(t);
        });
    lib.updateItem(libraryId, ss(attachmentKey), [&](Json& d) {
        d["parentItem"] = jstr(parent, "key");
        d["title"] = "PDF";
        d.erase("collections");
        d["tags"] = Json::array();
    });
    return jqs(parent, "key");
}

fs::path arxivPdf(const formats::Identifier& id, const Json& item, const fs::path& dir)
{
    if (id.kind != "arxiv" && jstr(item, "repository") != "arXiv")
        return {};
    auto archive = jstr(item, "archiveID");
    auto arxivId = startsWith(archive, "arXiv:") ? archive.substr(6) : id.value;
    try {
        fs::create_directories(dir);
        auto file = dir / (safeFilename(arxivId) + ".pdf");
        formats::downloadFile(formats::arxivPdfUrl(arxivId), file, true);
        return file;
    } catch (const std::exception&) {
        return {};
    }
}

} // namespace on::gui
