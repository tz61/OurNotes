#pragma once

#include <QAbstractListModel>

#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "core/library.h"

namespace on::mobile {

// Where a touch on what is a web page, a blog's or a forum's post, a program's or a video's page,
// or a link, leads: its http address. Empty: another kind, or none.
QString webAddress(const Json& item);

// The library's items (those at the top), of a collection or all, with some tags, found by a search.
class ItemsModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { KeyRole = Qt::UserRole + 1, TitleRole, SubtitleRole, KindRole, HasPdfRole, HereRole, CoverRole, FoundRole, FoundAtRole, AddedRole, WebRole };
    enum Sort { ByAdded, ByTitle, ByCreator, ByYear };
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void load(int64_t libraryId, const std::string& collection, const QStringList& tags, const QString& query, Sort sort,
              bool trash = false,  // what is in the trash, in place of what is not
              SearchMode where = SearchMode::Everything);
    void fileChanged(const QString& attachment);  // downloaded, or replaced; empty: any may be

private:
    struct Row {
        QString key, title, subtitle, kind;
        QString added;  // when, in local time: "2026-12-23 19:12"
        QString web;    // of a web page, without a PDF: its address (webAddress())
        bool pdf = false;
        std::string file, filename, linkMode, path;  // the PDF: its key, and where it is
        bool operator==(const Row& o) const
        {
            return key == o.key && title == o.title && subtitle == o.subtitle && added == o.added && web == o.web && kind == o.kind && pdf == o.pdf &&
                   file == o.file && filename == o.filename && path == o.path;
        }
    };
    fs::path fileOf(const Row& r) const;
    // Where the words searched for are, if not in what the row shows: "In a note: …the <b>ether</b> is…",
    // and what to open to see them there: {note} or {file, mark}, keys
    struct Found {
        QString text;
        QVariantMap at;
    };
    const Found& found(const Row& r) const;
    Found look(const Row& r) const;
    std::tuple<int64_t, std::string, QStringList, QString, Sort, bool, SearchMode> scope_{0, {}, {}, {}, ByAdded, false, SearchMode::Everything};
    std::vector<Row> rows_;
    mutable std::map<QString, Found> found_;  // by key, as they come into sight
};

} // namespace on::mobile
