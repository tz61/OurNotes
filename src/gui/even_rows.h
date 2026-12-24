#pragma once

#include <QAbstractItemView>
#include <QApplication>
#include <QStyledItemDelegate>

namespace on::gui {

// Rows as high as a line of the list's own font, whatever is written in them. By itself a row
// with Chinese comes out higher, since those characters are another font's; where all rows are
// as high as the first (setUniformRowHeights), sorting the list made all of them higher or lower.
class EvenRows : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    static void in(QAbstractItemView* view) { view->setItemDelegate(new EvenRows(view)); }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.data(Qt::SizeHintRole).isValid())
            return QStyledItemDelegate::sizeHint(option, index);
        QStyleOptionViewItem o = option;
        initStyleOption(&o, index);
        auto* style = o.widget ? o.widget->style() : QApplication::style();
        int width = style->sizeFromContents(QStyle::CT_ItemViewItem, &o, {}, o.widget).width();
        o.text = QStringLiteral("Xg");
        o.features |= QStyleOptionViewItem::HasDisplay;
        return {width, style->sizeFromContents(QStyle::CT_ItemViewItem, &o, {}, o.widget).height()};
    }
};

} // namespace on::gui
