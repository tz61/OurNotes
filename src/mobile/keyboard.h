#pragma once

#include <QObject>
#include <QtQmlIntegration/qqmlintegration.h>

class QQmlEngine;
class QJSEngine;

namespace on::mobile {

// How much of the window the system's keyboard covers, on iOS. Qt moves the whole window up
// there when the keyboard would cover the cursor, and tells of the keyboard by that moved
// window: with a page that keeps clear of the keyboard itself, its top went off the screen.
// Told of it before Qt is, the page is laid out first, and Qt finds nothing to move.
class Keyboard : public QObject {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(bool told READ told NOTIFY heightChanged)  // false: Qt's own word is to be taken
    Q_PROPERTY(qreal height READ height NOTIFY heightChanged)

public:
    static Keyboard& get();
    static Keyboard* create(QQmlEngine*, QJSEngine*);
    // iOS: from here on; to be called before the QApplication is made
    void watch();

    bool told() const { return told_; }
    qreal height() const { return height_; }
    void setHeight(qreal height);

signals:
    void heightChanged();

private:
    Keyboard() = default;  // (private: else QML makes one of its own)
    bool told_ = false;
    qreal height_ = 0;
};

} // namespace on::mobile
