#include "mobile/touch_area.h"

#include <QGuiApplication>
#include <QPointingDevice>
#include <QQmlEngine>
#include <QStyleHints>

#include <algorithm>
#include <cmath>

namespace on::mobile {

namespace {
qreal length(QPointF p) { return std::hypot(p.x(), p.y()); }
constexpr int kSecondFinger = 400;  // ms: a zoom's second finger comes this soon; later it is a palm
constexpr int kDoubleTap = 300;
constexpr int kSecondHeld = 200;  // the second of two taps, held
}

TouchArea::TouchArea(QQuickItem* parent) : QQuickItem(parent)
{
    setAcceptTouchEvents(true);
    setAcceptedMouseButtons(Qt::LeftButton);
    clock_.start();
    hold_.setSingleShot(true);
    holdAfter_ = QGuiApplication::styleHints()->mousePressAndHoldInterval() * 5 / 8;
    connect(&hold_, &QTimer::timeout, this, [this] {
        if (state_ == Pending) {
            set(Done);
            emit held(first_.x(), first_.y());
        }
    });
}

void TouchArea::set(State s)
{
    if (s == state_)
        return;
    bool was = busy();
    state_ = s;
    if (s != Pending)
        hold_.stop();
    if (busy() != was)
        emit busyChanged();
}

void TouchArea::press(QPointF at, bool pen)
{
    first_ = last_ = at;
    pressed_ = clock_.elapsed();
    samples_.clear();
    samples_.push_back({pressed_, at});
    bool draws = begin_.isCallable() && begin_.call({at.x(), at.y(), pen}).toBool();
    set(draws ? Drawing : Pending);
    if (state_ == Pending) {
        bool second = pressed_ - tapAt_ < kDoubleTap && length(at - lastTap_) < 40;
        hold_.start(second ? std::min(kSecondHeld, holdAfter_) : holdAfter_);
    }
}

void TouchArea::move(QPointF at)
{
    if (at == last_)
        return;
    if (state_ == Pending && length(at - first_) >= QGuiApplication::styleHints()->startDragDistance()) {
        set(Panning);
        // (from where it counts as a scroll, not from the touch: that would be a jump)
        last_ = first_ + (at - first_) * (QGuiApplication::styleHints()->startDragDistance() / length(at - first_));
    }
    if (state_ == Drawing)
        emit drawn(at.x(), at.y());
    if (state_ == Panning) {
        samples_.push_back({clock_.elapsed(), at});
        while (samples_.size() > 2 && samples_.front().at < samples_.back().at - 100)
            samples_.pop_front();
        emit panned(at.x() - last_.x(), at.y() - last_.y());
    }
    // (once it is meant: a finger is never quite still)
    if (state_ == Done && (last_ != first_ || length(at - first_) >= QGuiApplication::styleHints()->startDragDistance()))
        emit heldMoved(at.x(), at.y());
    else if (state_ == Done)
        return;
    if (state_ != Pending)
        last_ = at;
}

void TouchArea::release(QPointF at)
{
    auto state = state_;
    auto now = clock_.elapsed();
    set(Idle);
    finger_ = -1;
    if (state == Drawing) {
        emit drawEnded();
    } else if (state == Pending) {
        if (now - tapAt_ < kDoubleTap && length(at - lastTap_) < 40) {
            tapAt_ = -10000;
            emit doubleTapped(at.x(), at.y());
        } else {
            tapAt_ = now;
            lastTap_ = at;
            emit tapped(at.x(), at.y());
        }
    } else if (state == Panning && !samples_.empty()) {
        auto& from = samples_.front();
        auto& to = samples_.back();
        // (held still before it was lifted: it stays)
        if (qint64 ms = to.at - from.at; ms > 0 && now - to.at < 60) {
            QPointF v = (to.pos - from.pos) * 1000 / ms;
            emit flung(v.x(), v.y());
        }
    }
}

void TouchArea::abort()
{
    bool drawing = state_ == Drawing;
    set(Idle);
    finger_ = -1;
    if (drawing)
        emit drawCancelled();
}

void TouchArea::touchEvent(QTouchEvent* e)
{
    e->accept();
    if (e->type() == QEvent::TouchCancel) {
        abort();
        return;
    }
    if (mouse_)
        return;  // (a pen is down: the hand beside it)
    std::vector<const QEventPoint*> down;
    const QEventPoint* lifted = nullptr;
    for (auto& p : e->points()) {
        if (p.state() != QEventPoint::Released)
            down.push_back(&p);
        else if (p.id() == finger_)
            lifted = &p;
    }
    if (state_ == Pinching) {
        if (down.size() >= 2) {
            QPointF a = down[0]->position(), b = down[1]->position(), middle = (a + b) / 2;
            qreal apart = std::max(10.0, length(a - b));
            emit panned(middle.x() - middle_.x(), middle.y() - middle_.y());
            emit pinched(middle.x(), middle.y(), apart / apart_);
            middle_ = middle;
            apart_ = apart;
        } else if (down.size() == 1) {  // goes on with the finger that stays
            finger_ = down[0]->id();
            first_ = last_ = down[0]->position();
            samples_.clear();
            set(Panning);
        } else {
            set(Idle);
        }
        return;
    }
    if (down.size() >= 2 && state_ != Done) {
        if (state_ == Drawing && clock_.elapsed() - pressed_ < kSecondFinger) {
            set(Pinching);
            emit drawCancelled();
        } else if (state_ != Drawing) {
            set(Pinching);
        }
        if (state_ == Pinching) {
            finger_ = -1;
            middle_ = (down[0]->position() + down[1]->position()) / 2;
            apart_ = std::max(10.0, length(down[0]->position() - down[1]->position()));
            return;
        }
    }
    if (state_ == Idle && !down.empty()) {
        if (down[0]->state() == QEventPoint::Pressed) {
            finger_ = down[0]->id();
            press(down[0]->position(), false);
        }
        return;
    }
    for (auto* p : down)
        if (p->id() == finger_)
            move(p->position());
    if (lifted) {
        move(lifted->position());
        release(lifted->position());
    } else if (down.empty()) {
        set(Idle);
    }
}

// A pen's events come as a mouse's, with its device
void TouchArea::mousePressEvent(QMouseEvent* e)
{
    bool pen = e->pointingDevice() && e->pointingDevice()->type() == QInputDevice::DeviceType::Stylus;
    if (state_ != Idle) {
        if (!pen)
            return;
        abort();  // the hand came down before the pen
    }
    mouse_ = true;
    press(e->position(), pen);
}

void TouchArea::mouseMoveEvent(QMouseEvent* e)
{
    if (mouse_)
        move(e->position());
}

void TouchArea::mouseReleaseEvent(QMouseEvent* e)
{
    if (!mouse_)
        return;
    move(e->position());
    mouse_ = false;
    release(e->position());
}

void TouchArea::mouseUngrabEvent()
{
    if (!mouse_)
        return;
    mouse_ = false;
    abort();
}

void TouchArea::wheelEvent(QWheelEvent* e)
{
    QPointF d = e->pixelDelta().isNull() ? QPointF(e->angleDelta()) / 2 : QPointF(e->pixelDelta());
    if (e->modifiers() & Qt::ControlModifier)
        emit pinched(e->position().x(), e->position().y(), std::exp(d.y() / 300));
    else
        emit panned(d.x(), d.y());
    e->accept();
}

} // namespace on::mobile
