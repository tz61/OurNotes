#pragma once

#include <QObject>
#include <QUrl>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <optional>
#include <string>

#include "formats/metadata.h"
#include "formats/pdf_metadata.h"

namespace on::mobile {

// Papers put into the library from the phone: a PDF of its own or another app's, looked up as
// the desktop's Retrieve Metadata does, or by a DOI, an arXiv ID, an ISBN, a PMID.
class Adder : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(qint64 library MEMBER library_ NOTIFY changed)
    Q_PROPERTY(QString collection MEMBER collection_ NOTIFY changed)  // where to; empty: none
    Q_PROPERTY(int busy READ busy NOTIFY changed)  // how many are looked up now
public:
    explicit Adder(QObject* parent = nullptr);

    // What goes online (tests put their own)
    struct Services {
        std::function<std::optional<formats::PdfMetadataMatch>(const fs::path&)> ofPdf;
        std::function<Json(const formats::Identifier&)> lookup;
        std::function<fs::path(const formats::Identifier&, const Json&, const fs::path&)> pdf;
    };
    static Services& services();

    int busy() const { return busy_; }
    Q_INVOKABLE void addPdf(const QUrl& file);
    // One in each line, or several in a text; false: there is none in it
    Q_INVOKABLE bool addByIdentifier(const QString& text);
    // What other apps have handed over (Share, Open With) waits in a folder: into the library
    Q_INVOKABLE void takeIn();
    static QStringList& inboxes();  // (none on a computer; tests put their own)

signals:
    void changed();
    void began(const QString& what);
    void added(const QString& key, const QString& title);
    void failed(const QString& message);

private:
    void take(const QUrl& file, bool remove);
    void setBusy(int by);
    qint64 library_ = 0;
    QString collection_;
    int busy_ = 0;
    bool began_ = false;  // taken in once since the app began
};

} // namespace on::mobile
