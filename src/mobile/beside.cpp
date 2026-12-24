#include "mobile/beside.h"

#include <QMouseEvent>
#include <QTouchEvent>

#include <utility>

namespace on::mobile {

void Beside::setItem(QQuickItem* item)
{
    if (item == item_)
        return;
    if (item_)
        disconnect(item_, nullptr, this, nullptr);
    item_ = item;
    if (item)
        connect(item, &QQuickItem::windowChanged, this, &Beside::watch);
    watch(item ? item->window() : nullptr);
    emit itemChanged();
}

void Beside::watch(QQuickWindow* window)
{
    if (window == window_)
        return;
    if (window_)
        window_->removeEventFilter(this);
    window_ = window;
    began_ = false;
    if (window)
        window->installEventFilter(this);
}

bool Beside::eventFilter(QObject*, QEvent* event)
{
    switch (event->type()) {
    case QEvent::TouchBegin:
    case QEvent::MouseButtonPress: {
        auto at = static_cast<QPointerEvent*>(event)->point(0).position();
        began_ = enabled_ && item_ && !item_->contains(item_->mapFromScene(at));
        break;
    }
    case QEvent::TouchCancel:
        began_ = false;
        break;
    case QEvent::TouchEnd:
    case QEvent::MouseButtonRelease:
        if (std::exchange(began_, false))
            emit touched();
        break;
    default:
        break;
    }
    return false;
}

} // namespace on::mobile
