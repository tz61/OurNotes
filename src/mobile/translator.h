#pragma once

#include <QObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include "gui/translation.h"

namespace on::mobile {

// Words out of a PDF, translated as on the desktop (gui/translation.h): by the server, if it has
// a key for Google Translate; else on iOS by the system itself, elsewhere as Google's page does: into
// the language that was chosen, else into English; what is in it already, into the next of the
// device's own languages (else an English paper would be given back as it is).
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
    Q_PROPERTY(QString otherName READ otherName NOTIFY changed)  // for what is in that one already; empty: none
    Q_PROPERTY(QString intoName READ intoName NOTIFY changed)    // which of the two it was put into
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)  // [{code, name}]
    Q_PROPERTY(QString by READ by CONSTANT)  // whom it is translated by
    // What the server has translated this month: {said, part, again}; empty: it has no key, or
    // askAllowance() has not been answered
    Q_PROPERTY(QVariantMap allowance READ allowance NOTIFY allowanceChanged)
    Q_PROPERTY(QVariantMap spoken READ spoken NOTIFY allowanceChanged)  // the same of what was read aloud
public:
    using QObject::QObject;
    static gui::Translate& service();  // in place of the usual one, for tests
    static QStringList& deviceLanguages();  // as the user has put them in order

    bool busy() const { return busy_; }
    QString text() const { return text_; }
    QString answer() const;
    QString error() const { return result_.error; }
    QString phonetic() const;
    QString from() const;
    QString remark() const;
    QVariantList meanings() const;
    QString target() const;
    QString other() const;
    void setTarget(const QString& code);
    QString targetName() const;
    QString otherName() const;
    QString intoName() const;
    QVariantList languages() const;
    QString by() const;

    QVariantMap allowance() const { return allowance_; }
    Q_INVOKABLE void askAllowance();
    QVariantMap spoken() const { return spoken_; }
    static QVariantMap allowanceOf(const Json& status);
    static QVariantMap spokenOf(const Json& status);
    Q_INVOKABLE void translate(const QString& text);
    Q_INVOKABLE void clear();
    Q_INVOKABLE QString page() const;  // Google's own, with the text

signals:
    void changed();
    void allowanceChanged();

private:
    void ask();
    QString text_;
    bool cut_ = false, busy_ = false;
    quint64 turn_ = 0;
    gui::Translated result_;
    QVariantMap allowance_, spoken_;
};

#ifdef Q_OS_IOS
formats::Translation systemTranslate(const std::string& text, const std::string& target);  // or an Error
#endif

} // namespace on::mobile
