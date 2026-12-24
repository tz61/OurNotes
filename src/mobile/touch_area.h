#pragma once

#include <QElapsedTimer>
#include <QJSValue>
#include <QQuickItem>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

#include <deque>

namespace on::mobile {

// Fingers, a pen or a mouse on the pages, told apart: one finger draws (when `begin` says
// that something begins there) or scrolls, two zoom, a pen draws. In one place, since what a
// finger does can turn into a zoom when the second comes down.
class TouchArea : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    // function (x, y, pen): whether a drawing (or a move of what is selected) begins there
    Q_PROPERTY(QJSValue begin READ begin WRITE setBegin NOTIFY beginChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY busyChanged)  // touched now
public:
    explicit TouchArea(QQuickItem* parent = nullptr);
    QJSValue begin() const { return begin_; }
    void setBegin(const QJSValue& begin) { begin_ = begin; emit beginChanged(); }
    bool busy() const { return state_ != Idle; }

signals:
    void beginChanged();
    void busyChanged();
    void drawn(qreal x, qreal y);
    void drawEnded();
    void drawCancelled();
    void tapped(qreal x, qreal y);
    void doubleTapped(qreal x, qreal y);  // after the first one's and in place of the second one's tapped
    void held(qreal x, qreal y);  // sooner by the second of two taps
    void heldMoved(qreal x, qreal y);  // and goes on without having been lifted
    void panned(qreal dx, qreal dy);
    void flung(qreal vx, qreal vy);  // pixels a second
    void pinched(qreal x, qreal y, qreal factor);

protected:
    void touchEvent(QTouchEvent* e) override;
    void touchUngrabEvent() override { abort(); }
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseUngrabEvent() override;
    void wheelEvent(QWheelEvent* e) override;

private:
    enum State { Idle, Pending, Drawing, Panning, Pinching, Done };
    void press(QPointF at, bool pen);
    void move(QPointF at);
    void release(QPointF at);
    void abort();
    void set(State s);

    QJSValue begin_;
    State state_ = Idle;
    bool mouse_ = false;
    QPointF first_, last_, lastTap_;
    QElapsedTimer clock_;
    qint64 pressed_ = 0, tapAt_ = -10000;
    int holdAfter_ = 500;  // ms
    QTimer hold_;
    int finger_ = -1;
    QPointF middle_;
    qreal apart_ = 0;
    struct Sample { qint64 at; QPointF pos; };
    std::deque<Sample> samples_;
};

} // namespace on::mobile
