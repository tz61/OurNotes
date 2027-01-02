#pragma once

#include <QActionGroup>
#include <QMenu>

#include "core/schema.h"
#include "gui/icons.h"

namespace on::gui {

// Which of them it is now (and their icons again, in the text's colour as it is now)
inline void checkLineWidth(QMenu* menu, double width)
{
    const double now = schema::lineWidthNearest(width).width;
    for (auto* a : menu->actions()) {
        a->setIcon(lineWidthIcon(a->data().toDouble(), 16));
        a->setChecked(a->data().toDouble() == now);
    }
}

// The widths a line can have, in a menu of their own; `chosen` is called with the one that is picked.
template <class Chosen>
QMenu* addLineWidths(QMenu* menu, double current, QObject* context, Chosen chosen)
{
    auto* group = new QActionGroup(menu);
    for (auto& w : schema::kLineWidths) {
        auto* a = menu->addAction(QObject::tr(w.name), context, [chosen, width = w.width] { chosen(width); });
        a->setObjectName(w.value);
        a->setData(w.width);
        a->setCheckable(true);
        group->addAction(a);
    }
    checkLineWidth(menu, current);
    return menu;
}

} // namespace on::gui
