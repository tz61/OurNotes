#pragma once

#include <QAbstractListModel>

#include <string>
#include <tuple>
#include <vector>

#include "core/library.h"

namespace on::mobile {

// The library's items (those at the top), of a collection or all, with some tags, found by a search.
class ItemsModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { KeyRole = Qt::UserRole + 1, TitleRole, SubtitleRole, KindRole, HasPdfRole, HereRole, CoverRole };
    enum Sort { ByAdded, ByTitle, ByCreator, ByYear };
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void load(int64_t libraryId, const std::string& collection, const QStringList& tags, const QString& query, Sort sort);
    void fileChanged(const QString& attachment);  // downloaded, or replaced; empty: any may be

private:
    struct Row {
        QString key, title, subtitle, kind;
        bool pdf = false;
        std::string file, filename, linkMode, path;  // the PDF: its key, and where it is
        bool operator==(const Row& o) const
        {
            return key == o.key && title == o.title && subtitle == o.subtitle && kind == o.kind && pdf == o.pdf &&
                   file == o.file && filename == o.filename && path == o.path;
        }
    };
    fs::path fileOf(const Row& r) const;
    std::tuple<int64_t, std::string, QStringList, QString, Sort> scope_{0, {}, {}, {}, ByAdded};
    std::vector<Row> rows_;
};

} // namespace on::mobile
