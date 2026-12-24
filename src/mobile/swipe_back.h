#pragma once

#include <QElapsedTimer>
#include <QQuickItem>
#include <QtQmlIntegration/qqmlintegration.h>

#include <deque>

namespace on::mobile {

// Around the pages: a finger that goes to the right from the screen's left side (within
// `reach` of it) takes the page away and the one under it back, following the finger. Told
// apart here from what the page itself does with a finger: scrolling, buttons, drawing. Also for
// the rows of a list, which a finger moves to the left (`ways`).
class SwipeBack : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(qreal reach READ reach WRITE setReach NOTIFY reachChanged)  // the item's width: from anywhere
    Q_PROPERTY(qreal inset READ inset WRITE setInset NOTIFY insetChanged)  // left to the system's own gesture
    Q_PROPERTY(bool swiping READ swiping NOTIFY swipingChanged)
    Q_PROPERTY(QPointF start READ start NOTIFY swipingChanged)  // where the finger came down
    Q_PROPERTY(Ways ways MEMBER ways_ NOTIFY waysChanged)
public:
    enum Ways { Rightwards, Leftwards, Either };
    Q_ENUM(Ways)
    explicit SwipeBack(QQuickItem* parent = nullptr);
    bool active() const { return active_; }
    void setActive(bool on);
    qreal reach() const { return reach_; }
    void setReach(qreal reach);
    qreal inset() const { return inset_; }
    void setInset(qreal inset);
    bool swiping() const { return state_ == Swiping; }
    QPointF start() const { return first_; }
    // Whether the system itself goes back when the screen's side is swiped (Android's
    // navigation by gestures): then it takes those touches
    Q_INVOKABLE static bool systemHasGesture();

signals:
    void activeChanged();
    void reachChanged();
    void insetChanged();
    void swipingChanged();
    void waysChanged();
    void moved(qreal dx);  // to the left: below 0
    void ended(bool back, qreal velocity);  // whether the page goes; pixels a second

protected:
    bool childMouseEventFilter(QQuickItem* item, QEvent* e) override;
    void touchEvent(QTouchEvent* e) override;
    void touchUngrabEvent() override { stop(); }

private:
    enum State { Idle, Watching, Swiping };
    bool look(QPointerEvent* e, QQuickItem* receiver);  // true: the finger is this item's
    void stop();
    void set(State s);

    bool active_ = false;
    qreal reach_ = 24, inset_ = 0;
    Ways ways_ = Rightwards;
    State state_ = Idle;
    int finger_ = -1;
    QPointF first_, last_;
    qreal from_ = 0;
    QElapsedTimer clock_;
    struct Sample { qint64 at; qreal x; };
    std::deque<Sample> samples_;
};

} // namespace on::mobile
