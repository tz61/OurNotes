#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include "gui/translation.h"

namespace on::mobile {

// Words out of a PDF, translated by Google Translate as on the desktop (gui/translation.h).
class Translator : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString text READ text NOTIFY changed)      // what is translated
    Q_PROPERTY(QString answer READ answer NOTIFY changed)  // empty: none yet, or an error
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString phonetic READ phonetic NOTIFY changed)  // how a word or two is said
    Q_PROPERTY(QString from READ from NOTIFY changed)          // the language it is in
    Q_PROPERTY(QString remark READ remark NOTIFY changed)
    Q_PROPERTY(QVariantList meanings READ meanings NOTIFY changed)  // [{kind, terms}]
    Q_PROPERTY(QString target READ target WRITE setTarget NOTIFY changed)  // into which, its code
    Q_PROPERTY(QString targetName READ targetName NOTIFY changed)
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)  // [{code, name}]
public:
    using QObject::QObject;
    static gui::Translate& service();  // formats::translate (tests put one of their own)

    bool busy() const { return busy_; }
    QString text() const { return text_; }
    QString answer() const;
    QString error() const { return result_.error; }
    QString phonetic() const;
    QString from() const;
    QString remark() const;
    QVariantList meanings() const;
    QString target() const { return gui::translationTarget(); }
    void setTarget(const QString& code);
    QString targetName() const;
    QVariantList languages() const;

    Q_INVOKABLE void translate(const QString& text);
    Q_INVOKABLE void clear();
    Q_INVOKABLE QString page() const;  // Google's own, with the text

signals:
    void changed();

private:
    void ask();
    QString text_;
    bool cut_ = false, busy_ = false;
    quint64 turn_ = 0;
    gui::Translated result_;
};

} // namespace on::mobile
