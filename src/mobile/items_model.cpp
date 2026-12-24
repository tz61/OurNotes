#include "mobile/items_model.h"

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

#include "core/schema.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "mobile/covers.h"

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
    case HereRole: {
        std::error_code ec;
        auto file = fileOf(r);
        return !file.empty() && fs::is_regular_file(file, ec);
    }
    case CoverRole: return r.pdf ? Covers::url(qs(r.file), fileOf(r)) : QString();
    default: return {};
    }
}

QHash<int, QByteArray> ItemsModel::roleNames() const
{
    return {{KeyRole, "key"}, {TitleRole, "title"}, {SubtitleRole, "subtitle"}, {KindRole, "kind"},
            {HasPdfRole, "hasPdf"}, {HereRole, "here"}, {CoverRole, "cover"}};
}

fs::path ItemsModel::fileOf(const Row& r) const
{
    if (r.file.empty())
        return {};
    return gui::AppContext::get().library().attachmentFile(
        std::get<0>(scope_), Json{{"key", r.file}, {"linkMode", r.linkMode}, {"filename", r.filename}, {"path", r.path}});
}

void ItemsModel::fileChanged(const QString& attachment)
{
    if (attachment.isEmpty() && !rows_.empty())
        emit dataChanged(index(0), index((int)rows_.size() - 1), {HereRole, CoverRole});
    for (size_t i = 0; i < rows_.size() && !attachment.isEmpty(); ++i)
        if (qs(rows_[i].file) == attachment)
            emit dataChanged(index((int)i), index((int)i), {HereRole, CoverRole});
}

void ItemsModel::load(int64_t libraryId, const std::string& collection, const QStringList& tags, const QString& query, Sort sort)
{
    auto& lib = gui::AppContext::get().library();
    auto all = lib.itemRows(libraryId);
    std::map<std::string, const ItemRow*> byKey;
    std::map<std::string, const ItemRow*> pdfOf;  // an item's PDF: the first added
    for (auto& r : all) {
        byKey[r.key] = &r;
        if (r.trashed || r.contentType != "application/pdf" || r.linkMode == "linked_url")
            continue;
        auto& pdf = pdfOf[r.parentKey.empty() ? r.key : r.parentKey];
        if (!pdf || std::tie(r.dateAdded, r.key) < std::tie(pdf->dateAdded, pdf->key))
            pdf = &r;
    }
    std::set<std::string> found;
    bool searched = !query.trimmed().isEmpty();
    if (searched)  // what is found under an item (a note, a PDF, a comment) finds the item
        for (auto& key : lib.search(libraryId, gui::ss(query), SearchMode::AllFields))
            found.insert(lib.topLevelKey(libraryId, key));
    std::set<std::string> in;
    if (!collection.empty())
        in = lib.collectionItemKeys(libraryId, collection, true);

    std::set<std::string> tagged;  // (a PDF or a note with the tags: what it is of)
    if (!tags.isEmpty()) {
        std::vector<std::string> names;
        for (auto& t : tags)
            names.push_back(gui::ss(t));
        for (auto& key : lib.itemKeysWithTags(libraryId, names))
            tagged.insert(lib.topLevelKey(libraryId, key));
    }

    std::vector<const ItemRow*> shown;
    for (auto& r : all) {
        // (a child whose parent is not here is shown, so that it is not lost)
        if (r.trashed || (!r.parentKey.empty() && byKey.count(r.parentKey)) || r.linkMode == "embedded_image")
            continue;
        if ((!collection.empty() && !in.count(r.key)) || (searched && !found.count(r.key)) ||
            (!tags.isEmpty() && !tagged.count(r.key)))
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
        Row row{qs(r->key), r->title.empty() ? QObject::tr("(untitled)") : qs(r->title), parts.join(" · "), qs(r->itemType)};
        if (auto pdf = pdfOf.find(r->key); pdf != pdfOf.end()) {
            row.pdf = true;
            row.file = pdf->second->key;
            row.filename = pdf->second->filename;
            row.linkMode = pdf->second->linkMode;
            row.path = pdf->second->path;
        }
        rows.push_back(std::move(row));
    }
    auto scope = std::tuple(libraryId, collection, tags, query, sort);
    const bool same = scope == scope_ && !rows_.empty();
    if (same && rows == rows_)
        return;
    scope_ = scope;
    // (what changed in it, a sync say, leaves the list where it is scrolled to)
    size_t before = 0, after = 0;
    const size_t least = std::min(rows.size(), rows_.size());
    while (before < least && rows[before].key == rows_[before].key)
        ++before;
    while (after < least - before && rows[rows.size() - 1 - after].key == rows_[rows_.size() - 1 - after].key)
        ++after;
    const size_t gone = rows_.size() - before - after, come = rows.size() - before - after;
    if (!same || before + after < least / 2) {
        beginResetModel();
        rows_ = std::move(rows);
        endResetModel();
        return;
    }
    if (gone) {
        beginRemoveRows({}, (int)before, int(before + gone - 1));
        rows_.erase(rows_.begin() + before, rows_.begin() + before + gone);
        endRemoveRows();
    }
    if (come) {
        beginInsertRows({}, (int)before, int(before + come - 1));
        rows_.insert(rows_.begin() + before, rows.begin() + before, rows.begin() + before + come);
        endInsertRows();
    }
    for (size_t i = 0; i < rows.size(); ++i)
        if (!(rows[i] == rows_[i])) {
            rows_[i] = std::move(rows[i]);
            emit dataChanged(index((int)i), index((int)i));
        }
}

} // namespace on::mobile
