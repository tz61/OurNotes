#include "mobile/swipe_back.h"

#include <QGuiApplication>
#include <QPointingDevice>
#include <QStyleHints>
#ifdef Q_OS_ANDROID
#include <QJniObject>
#endif

#include <cmath>

namespace on::mobile {

SwipeBack::SwipeBack(QQuickItem* parent) : QQuickItem(parent)
{
    setAcceptTouchEvents(true);
    setFiltersChildMouseEvents(true);
    clock_.start();
}

void SwipeBack::setActive(bool on)
{
    if (on == active_)
        return;
    active_ = on;
    if (!on && state_ == Watching)
        set(Idle);
    emit activeChanged();
}

void SwipeBack::setReach(qreal reach)
{
    if (reach == reach_)
        return;
    reach_ = reach;
    emit reachChanged();
}

void SwipeBack::setInset(qreal inset)
{
    if (inset == inset_)
        return;
    inset_ = inset;
    emit insetChanged();
}

bool SwipeBack::systemHasGesture()
{
#ifdef Q_OS_ANDROID
    QJniObject context = QNativeInterface::QAndroidApplication::context();
    auto resolver = context.callObjectMethod("getContentResolver", "()Landroid/content/ContentResolver;");
    auto name = QJniObject::fromString("navigation_mode");
    return QJniObject::callStaticMethod<jint>("android/provider/Settings$Secure", "getInt",
                                              "(Landroid/content/ContentResolver;Ljava/lang/String;I)I", resolver.object(),
                                              name.object<jstring>(), jint(0)) == 2;
#else
    return false;
#endif
}

void SwipeBack::set(State s)
{
    if (s == state_)
        return;
    bool was = swiping();
    state_ = s;
    if (s == Idle)
        finger_ = -1;
    if (swiping() != was)
        emit swipingChanged();
}

// Taken away (the system's gesture, another window): the page stays
void SwipeBack::stop()
{
    bool was = swiping();
    set(Idle);
    if (was)
        emit ended(false, 0);
}

bool SwipeBack::look(QPointerEvent* e, QQuickItem* receiver)
{
    if (e->type() == QEvent::TouchCancel) {
        stop();
        return false;
    }
    const QEventPoint* point = nullptr;
    int down = 0;
    for (auto& p : e->points()) {
        down += p.state() != QEventPoint::Released;
        if (p.id() == finger_)
            point = &p;
    }
    if (state_ == Idle) {
        if (!active_ || e->pointCount() != 1 || e->points().first().state() != QEventPoint::Pressed)
            return false;
        auto& p = e->points().first();
        QPointF at = mapFromScene(p.scenePosition());
        if (at.x() < inset_ || at.x() > reach_)
            return false;
        // (what is itself moved sideways, a slider, or is in what is, as it says)
        for (auto* i = receiver; i && i != this; i = i->parentItem())
            if (i->property("movesSideways").toBool())
                return false;
        finger_ = p.id();
        first_ = last_ = at;
        samples_.clear();
        samples_.push_back({clock_.elapsed(), at.x()});
        set(Watching);
        return false;
    }
    if (!point)
        return false;
    QPointF at = mapFromScene(point->scenePosition());
    if (state_ == Watching) {
        // a second finger, or something under the finger that is being moved already
        // (a list, a slider, a line being drawn: they keep the touch)
        if (down != 1 || point->state() == QEventPoint::Released || !active_ ||
            (receiver && (receiver->keepTouchGrab() || receiver->keepMouseGrab()))) {
            set(Idle);
            return false;
        }
        QPointF d = at - first_;
        const qreal least = QGuiApplication::styleHints()->startDragDistance();
        // from the very side it is meant for this; elsewhere it must be plainly sideways
        const bool side = ways_ == Rightwards && first_.x() <= inset_ + 32;
        const qreal way = ways_ == Rightwards ? d.x() : ways_ == Leftwards ? -d.x() : std::abs(d.x());
        if (way < -least || std::abs(d.y()) > std::max(least, std::abs(d.x()) * (side ? 1.2 : 0.6))) {
            set(Idle);
            return false;
        }
        if (way < (side ? least * 0.8 : least * 1.5))
            return false;
        from_ = at.x();  // (no jump by the way it took to be sure)
        setKeepTouchGrab(true);
        e->setExclusiveGrabber(*point, this);
        set(Swiping);
        e->setAccepted(true);
        return true;
    }
    last_ = at;
    samples_.push_back({clock_.elapsed(), at.x()});
    while (samples_.size() > 2 && samples_.front().at < samples_.back().at - 100)
        samples_.pop_front();
    if (point->state() != QEventPoint::Released) {
        emit moved(ways_ == Rightwards ? std::max(0.0, at.x() - from_) : at.x() - from_);
        return true;
    }
    qint64 ms = samples_.back().at - samples_.front().at;
    qreal v = ms > 0 ? (samples_.back().x - samples_.front().x) * 1000 / ms : 0;
    qreal way = at.x() - from_;
    setKeepTouchGrab(false);
    set(Idle);
    emit ended(v > 350 || (v > -250 && way > width() * 0.4), v);
    return true;
}

bool SwipeBack::childMouseEventFilter(QQuickItem* item, QEvent* e)
{
    switch (e->type()) {
    case QEvent::TouchBegin:
    case QEvent::TouchUpdate:
    case QEvent::TouchEnd:
    case QEvent::TouchCancel:
        return look(static_cast<QPointerEvent*>(e), item);
    case QEvent::MouseMove: {
        // (made from a touch, for an item that only knows a mouse)
        auto* m = static_cast<QPointerEvent*>(e);
        if (state_ == Watching && m->pointingDevice() && m->pointingDevice()->type() == QInputDevice::DeviceType::TouchScreen)
            return look(m, item);
        return false;
    }
    default:
        return false;
    }
}

void SwipeBack::touchEvent(QTouchEvent* e)
{
    // on nothing in particular, or the finger is this item's now
    look(e, nullptr);
    e->setAccepted(state_ != Idle || e->type() == QEvent::TouchEnd);
}

} // namespace on::mobile
