#pragma once

#include <QAbstractListModel>

#include <string>
#include <vector>

#include "core/library.h"

namespace on::mobile {

// The library's items (those at the top), of a collection or all, found by a search.
class ItemsModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { KeyRole = Qt::UserRole + 1, TitleRole, SubtitleRole, KindRole, HasPdfRole };
    enum Sort { ByAdded, ByTitle, ByCreator, ByYear };
    using QAbstractListModel::QAbstractListModel;

    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void load(int64_t libraryId, const std::string& collection, const QString& query, Sort sort);

private:
    struct Row {
        QString key, title, subtitle, kind;
        bool pdf = false;
        bool operator==(const Row& o) const
        {
            return key == o.key && title == o.title && subtitle == o.subtitle && kind == o.kind && pdf == o.pdf;
        }
    };
    std::vector<Row> rows_;
};

} // namespace on::mobile
