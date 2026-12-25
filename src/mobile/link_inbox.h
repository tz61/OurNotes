#pragma once

#include <QObject>
#include <QString>

class QUrl;

namespace on::mobile {

// Links into the library (ournotes://item/..., see core/links.h) that another app opens with this
// one. The system may start the app with one, before there is a window to show it in.
class LinkInbox : public QObject {
    Q_OBJECT

public:
    static LinkInbox& get();
    void watch();    // the system hands them over from now on
    QString take();  // the last one that came, once; empty: none

public slots:
    void open(const QUrl& url);

signals:
    void came();

private:
    QString last_;
};

} // namespace on::mobile
