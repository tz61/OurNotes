#pragma once

#include <QPointer>
#include <QQuickItem>
#include <QQuickWindow>

namespace on::mobile {

// Tells of touches that begin beside an item, once they end: a sheet goes then. (Qt closes only
// a drawer that is interactive, and such a one takes the flicks of the list in it.)
class Beside : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* item READ item WRITE setItem NOTIFY itemChanged)
    Q_PROPERTY(bool enabled MEMBER enabled_ NOTIFY enabledChanged)

public:
    using QObject::QObject;
    QQuickItem* item() const { return item_; }
    void setItem(QQuickItem* item);

signals:
    void itemChanged();
    void enabledChanged();
    void touched();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void watch(QQuickWindow* window);
    QPointer<QQuickItem> item_;
    QPointer<QQuickWindow> window_;
    bool enabled_ = true;
    bool began_ = false;
};

} // namespace on::mobile
