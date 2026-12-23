#include "mobile/items_model.h"

#include <algorithm>
#include <map>
#include <set>

#include "core/schema.h"
#include "gui/app_context.h"
#include "gui/common.h"

namespace on::mobile {

using gui::qs;

int ItemsModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : (int)rows_.size(); }

QVariant ItemsModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= (int)rows_.size())
        return {};
    auto& r = rows_[index.row()];
    switch (role) {
    case KeyRole: return r.key;
    case Qt::DisplayRole:
    case TitleRole: return r.title;
    case SubtitleRole: return r.subtitle;
    case KindRole: return r.kind;
    case HasPdfRole: return r.pdf;
    default: return {};
    }
}

QHash<int, QByteArray> ItemsModel::roleNames() const
{
    return {{KeyRole, "key"}, {TitleRole, "title"}, {SubtitleRole, "subtitle"}, {KindRole, "kind"}, {HasPdfRole, "hasPdf"}};
}

void ItemsModel::load(int64_t libraryId, const std::string& collection, const QString& query, Sort sort)
{
    auto& lib = gui::AppContext::get().library();
    auto all = lib.itemRows(libraryId);
    std::map<std::string, const ItemRow*> byKey;
    std::set<std::string> withPdf;
    for (auto& r : all) {
        byKey[r.key] = &r;
        if (!r.trashed && r.contentType == "application/pdf")
            withPdf.insert(r.parentKey.empty() ? r.key : r.parentKey);
    }
    std::set<std::string> found;
    bool searched = !query.trimmed().isEmpty();
    if (searched)  // what is found under an item (a note, a PDF, a comment) finds the item
        for (auto& key : lib.search(libraryId, gui::ss(query), SearchMode::AllFields))
            found.insert(lib.topLevelKey(libraryId, key));
    std::set<std::string> in;
    if (!collection.empty())
        in = lib.collectionItemKeys(libraryId, collection, true);

    std::vector<const ItemRow*> shown;
    for (auto& r : all) {
        // (a child whose parent is not here is shown, so that it is not lost)
        if (r.trashed || (!r.parentKey.empty() && byKey.count(r.parentKey)) || r.linkMode == "embedded_image")
            continue;
        if ((!collection.empty() && !in.count(r.key)) || (searched && !found.count(r.key)))
            continue;
        shown.push_back(&r);
    }
    auto text = [](const std::string& s) { return qs(s).toCaseFolded(); };
    auto by = [&](auto value, bool descending) {
        std::vector<std::pair<QString, const ItemRow*>> keyed;
        for (auto* r : shown)
            keyed.emplace_back(value(*r), r);
        std::stable_sort(keyed.begin(), keyed.end(), [descending](auto& a, auto& b) {
            if (a.first.isEmpty() != b.first.isEmpty())
                return b.first.isEmpty();  // (without: last)
            return descending ? b.first < a.first : a.first.localeAwareCompare(b.first) < 0;
        });
        for (size_t i = 0; i < keyed.size(); ++i)
            shown[i] = keyed[i].second;
    };
    switch (sort) {
    case ByAdded: by([&](const ItemRow& r) { return qs(r.dateAdded); }, true); break;
    case ByTitle: by([&](const ItemRow& r) { return text(r.title); }, false); break;
    case ByCreator: by([&](const ItemRow& r) { return text(r.creator); }, false); break;
    case ByYear: by([&](const ItemRow& r) { return qs(r.year); }, true); break;
    }

    std::vector<Row> rows;
    for (auto* r : shown) {
        QStringList parts;
        for (auto& s : {r->creator, r->year, r->publication})
            if (!s.empty())
                parts << qs(s);
        if (parts.isEmpty())
            parts << qs(r->itemType == "attachment" ? r->filename : schema::typeLabel(r->itemType));
        rows.push_back({qs(r->key), r->title.empty() ? QObject::tr("(untitled)") : qs(r->title), parts.join(" · "),
                        qs(r->itemType), withPdf.count(r->key) > 0});
    }
    if (rows == rows_)
        return;  // (the list stays where it is scrolled to)
    beginResetModel();
    rows_ = std::move(rows);
    endResetModel();
}

} // namespace on::mobile
