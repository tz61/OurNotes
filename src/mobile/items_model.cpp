#include "mobile/items_model.h"

#include <QRegularExpression>

#include <algorithm>
#include <map>
#include <set>
#include <tuple>

#include "core/fulltext.h"
#include "core/schema.h"
#include "core/util.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "mobile/covers.h"

namespace on::mobile {

using gui::qs;

static bool isWebKind(const std::string& type)
{
    static const std::set<std::string> kinds{"webpage", "blogPost", "forumPost", "computerProgram", "videoRecording", "podcast"};
    return kinds.count(type) > 0;
}

QString webAddress(const Json& item)
{
    auto type = jstr(item, "itemType");
    if (!isWebKind(type) && !(type == "attachment" && jstr(item, "linkMode") == "linked_url"))
        return {};
    auto url = gui::jqs(item, "url").trimmed();
    return url.startsWith("https://", Qt::CaseInsensitive) || url.startsWith("http://", Qt::CaseInsensitive) ? url : QString();
}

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
    case AddedRole: return r.added;
    case WebRole: return r.web;
    case FoundRole: return found(r).text;
    case FoundAtRole: return found(r).at;
    case CoverRole: return r.pdf ? Covers::url(qs(r.file), fileOf(r)) : QString();
    default: return {};
    }
}

QHash<int, QByteArray> ItemsModel::roleNames() const
{
    return {{KeyRole, "key"}, {TitleRole, "title"}, {SubtitleRole, "subtitle"}, {KindRole, "kind"},
            {HasPdfRole, "hasPdf"}, {HereRole, "here"}, {CoverRole, "cover"}, {FoundRole, "found"}, {FoundAtRole, "foundAt"}, {AddedRole, "added"}, {WebRole, "web"}};
}

const ItemsModel::Found& ItemsModel::found(const Row& r) const
{
    static const Found none;
    if (std::get<3>(scope_).trimmed().isEmpty())
        return none;
    auto it = found_.find(r.key);
    return it != found_.end() ? it->second : found_[r.key] = look(r);
}

ItemsModel::Found ItemsModel::look(const Row& r) const
{
    const auto library = std::get<0>(scope_);
    QStringList words = std::get<3>(scope_).split(QRegularExpression("[\\s\"]+"), Qt::SkipEmptyParts);
    words.removeIf([&](const QString& w) {
        return r.title.contains(w, Qt::CaseInsensitive) || r.subtitle.contains(w, Qt::CaseInsensitive);
    });
    if (words.isEmpty())
        return {};
    auto& lib = gui::AppContext::get().library();
    auto item = lib.item(library, gui::ss(r.key));
    if (!item)
        return {};
    auto in = [&](const QString& where, QString text) -> QString {
        text = text.simplified();
        for (auto& w : words) {
            qsizetype at = text.indexOf(w, 0, Qt::CaseInsensitive);
            if (at < 0)
                continue;
            constexpr int kBefore = 28, kAfter = 90;
            qsizetype from = std::max<qsizetype>(0, at - kBefore), to = std::min(text.size(), at + w.size() + kAfter);
            if (from > 0)  // (whole words)
                if (auto space = text.indexOf(' ', from); space >= 0 && space < at)
                    from = space + 1;
            return QString("%1: %2%3<b>%4</b>%5%6")
                .arg(where, from > 0 ? QString("…") : QString(), text.mid(from, at - from).toHtmlEscaped(),
                     text.mid(at, w.size()).toHtmlEscaped(), text.mid(at + w.size(), to - at - w.size()).toHtmlEscaped(),
                     to < text.size() ? QString("…") : QString());
        }
        return {};
    };
    using gui::jqs;
    auto note = [&](const Json& n) { return qs(htmlToText(jstr(n, "note"))); };
    auto marked = [&](const std::string& file) -> Found {
        for (auto& a : lib.annotations(library, file)) {
            auto s = in(QObject::tr("In a comment"), jqs(a, "annotationComment"));
            if (s.isEmpty())
                s = in(QObject::tr("Marked"), jqs(a, "annotationText"));
            if (!s.isEmpty())
                return {s, {{"file", qs(file)}, {"mark", jqs(a, "key")}}};
        }
        return {};
    };
    QStringList people;
    for (auto& c : item->value("creators", Json::array()))
        people << (jstr(c, "name").empty() ? (jqs(c, "firstName") + ' ' + jqs(c, "lastName")).trimmed() : jqs(c, "name"));
    const auto where = std::get<SearchMode>(scope_);
    if (where == SearchMode::TitleCreatorYear)  // (nowhere else was looked)
        return {in(QObject::tr("By"), people.join(", ")), {}};
    if (auto s = in(QObject::tr("In the abstract"), jqs(*item, "abstractNote")); !s.isEmpty())
        return {s, {}};
    if (auto s = in(QObject::tr("In the note"), note(*item)); !s.isEmpty())
        return {s, {}};
    for (auto& c : lib.children(library, gui::ss(r.key), "note"))
        if (auto s = in(QObject::tr("In a note"), note(c)); !s.isEmpty())
            return {s, {{"note", jqs(c, "key")}}};
    for (auto& c : lib.children(library, gui::ss(r.key), "attachment"))
        if (auto s = marked(jstr(c, "key")); !s.text.isEmpty())
            return s;
    if (auto s = marked(gui::ss(r.key)); !s.text.isEmpty())
        return s;
    for (auto& t : item->value("tags", Json::array()))
        if (auto s = in(QObject::tr("Tag"), jqs(t, "tag")); !s.isEmpty())
            return {s, {}};
    if (auto s = in(QObject::tr("By"), people.join(", ")); !s.isEmpty())
        return {s, {}};
    for (auto& [name, value] : item->items())
        if (value.is_string() && name != "key" && name != "itemType" && name != "abstractNote" && name != "note")
            if (auto s = in(qs(schema::fieldLabel(name)), qs(value.get<std::string>())); !s.isEmpty())
                return {s, {}};
    if (where != SearchMode::Everything)
        return {};
    // In the text of a PDF: a page's at most is made tidy, not a book's
    auto inFile = [&](const std::string& file) -> Found {
        const QString text = qs(lib.fulltext().text(library, file));
        for (auto& w : words) {
            const qsizetype at = text.indexOf(w, 0, Qt::CaseInsensitive);
            if (at < 0)
                continue;
            const int page = int(text.left(at).count('\f'));
            const qsizetype from = std::max<qsizetype>(text.lastIndexOf('\f', at) + 1, at - 200);
            const qsizetype next = text.indexOf('\f', at);
            const qsizetype to = std::min(next < 0 ? text.size() : next, at + w.size() + 300);
            if (auto s = in(QObject::tr("On page %1").arg(page + 1), text.mid(from, to - from)); !s.isEmpty())
                return {s, {{"file", qs(file)}, {"words", w}, {"page", page}}};
        }
        return {};
    };
    for (auto& c : lib.children(library, gui::ss(r.key), "attachment"))
        if (auto s = inFile(jstr(c, "key")); !s.text.isEmpty())
            return s;
    return inFile(gui::ss(r.key));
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

void ItemsModel::load(int64_t libraryId, const std::string& collection, const QStringList& tags, const QString& query, Sort sort,
                      bool trash, SearchMode where)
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
        for (auto& key : lib.search(libraryId, gui::ss(query), where)) {
            auto of = trash && byKey.count(key) && byKey[key]->trashed ? key : lib.topLevelKey(libraryId, key);
            // (among titles its own: what is marked in a PDF is the title of the mark)
            if (where != SearchMode::TitleCreatorYear || of == key)
                found.insert(of);
        }
    std::set<std::string> in;
    if (!collection.empty())  // (its own, not those of the collections in it: as on the desktop)
        in = lib.collectionItemKeys(libraryId, collection);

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
        auto parent = r.parentKey.empty() ? byKey.end() : byKey.find(r.parentKey);
        // (in the trash also a note or a file alone, of an item that is not there)
        if (r.linkMode == "embedded_image" || r.trashed != trash ||
            (parent != byKey.end() && (!trash || parent->second->trashed)))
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
        if (auto parent = byKey.find(r->parentKey); !r->parentKey.empty() && parent != byKey.end())
            parts = {QObject::tr("of \"%1\"").arg(qs(parent->second->title))};
        if (parts.isEmpty())
            parts << qs(r->itemType == "attachment" ? r->filename : schema::typeLabel(r->itemType));
        Row row{qs(r->key), r->title.empty() ? QObject::tr("(untitled)") : qs(r->title), parts.join(" · "), qs(r->itemType), qs(isoToLocalDisplay(r->dateAdded))};
        if (auto pdf = pdfOf.find(r->key); pdf != pdfOf.end()) {
            row.pdf = true;
            row.file = pdf->second->key;
            row.filename = pdf->second->filename;
            row.linkMode = pdf->second->linkMode;
            row.path = pdf->second->path;
        } else if (isWebKind(r->itemType) || r->linkMode == "linked_url") {
            if (auto item = lib.item(libraryId, r->key))
                row.web = webAddress(*item);
        }
        rows.push_back(std::move(row));
    }
    auto scope = std::tuple(libraryId, collection, tags, query, sort, trash, where);
    const bool same = scope == scope_ && !rows_.empty();
    if (!found_.empty()) {  // (what they show of it may be another text now)
        found_.clear();
        if (same)
            emit dataChanged(index(0), index(int(rows_.size()) - 1), {FoundRole, FoundAtRole});
    }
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
