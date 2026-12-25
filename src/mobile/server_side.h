#pragma once

#include <QImage>
#include <QObject>
#include <QQuickPaintedItem>
#include <QTimer>
#include <QtQmlIntegration/qqmlintegration.h>

namespace on::mobile {

// A code that signs one more device in to the server in use (gui/signing_in.h), made by make().
class SignInCode : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString link READ link NOTIFY changed)  // empty: none, or too old by now
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString warning READ warning NOTIFY changed)
    Q_PROPERTY(QString left READ left NOTIFY leftChanged)  // "9:41"; empty: it is too old

public:
    explicit SignInCode(QObject* parent = nullptr);
    bool busy() const { return busy_; }
    QString link() const { return link_; }
    QString error() const { return error_; }
    QString warning() const { return warning_; }
    QString left() const;
    Q_INVOKABLE void make();
    Q_INVOKABLE void copy();
    void setUntil(qint64 msecsSinceEpoch);  // (for tests)

signals:
    void changed();
    void leftChanged();

private:
    QString link_, error_, warning_;
    bool busy_ = false;
    qint64 until_ = 0;
    QTimer clock_;
};

// A text as a QR code, black on white, as large as whole pixels a module allow
class QrPicture : public QQuickPaintedItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)

public:
    explicit QrPicture(QQuickItem* parent = nullptr);
    QString text() const { return text_; }
    void setText(const QString& text);
    void paint(QPainter* painter) override;

signals:
    void textChanged();

private:
    QString text_;
    QImage modules_;  // one pixel each
};

// The key for Google that the server in use has for all devices. The key itself is never told.
class GoogleKey : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool known READ known NOTIFY changed)  // the server can have one, and has been asked
    Q_PROPERTY(bool there READ there NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed)  // "There is a key, since 25 December 2026."
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString answer READ answer NOTIFY changed)  // what became of the one given last

public:
    using QObject::QObject;
    bool known() const { return known_; }
    bool there() const { return there_; }
    QString state() const { return state_; }
    bool busy() const { return busy_; }
    QString answer() const { return answer_; }
    Q_INVOKABLE void ask();
    Q_INVOKABLE void give(const QString& key);
    Q_INVOKABLE void remove();
    Q_INVOKABLE void forgetAnswer();

signals:
    void changed();
    void given(bool taken);

private:
    void done(const QString& answer);
    bool known_ = false, there_ = false, busy_ = false;
    QString state_, answer_;
    quint64 turn_ = 0;
};

} // namespace on::mobile
