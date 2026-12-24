#include "mobile/adder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>

#include <memory>

#include "core/hash.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/new_items.h"

namespace on::mobile {

using gui::AppContext;
using gui::jqs;
using gui::qs;
using gui::ss;

namespace {

// What waits for the network has threads of its own: the others open PDFs
QThreadPool* pool()
{
    static QThreadPool* p = [] {
        auto* p = new QThreadPool(QCoreApplication::instance());
        p->setMaxThreadCount(3);
        return p;
    }();
    return p;
}

// `work` on another thread, then `done` with what it gave here
template <class T>
void apart(Adder* self, std::function<T()> work, std::function<void(T)> done)
{
    pool()->start([self = QPointer<Adder>(self), work, done] {
        auto result = std::make_shared<T>(work());
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, result, done] {
            if (self)
                done(std::move(*result));
        }, Qt::QueuedConnection);
    });
}

struct Copied {
    fs::path dir, file;
    QString error;
};

// The file in a folder of its own, under its name (a phone's files are often no path:
// content://…, another app's)
Copied copyIn(const QUrl& url, bool remove)
{
    Copied c;
    QFile in(url.isLocalFile() ? url.toLocalFile() : url.toString());
    auto name = QFileInfo(in).fileName();
    if (name.isEmpty())
        name = "Document.pdf";
    if (!name.endsWith(".pdf", Qt::CaseInsensitive))
        name += ".pdf";
    if (!in.open(QIODevice::ReadOnly)) {
        c.error = in.errorString();
        return c;
    }
    if (!in.peek(1024).contains("%PDF")) {
        c.error = Adder::tr("It is not a PDF.");
    } else {
        std::error_code e;
        c.dir = fs::temp_directory_path(e) / ("ournotes-" + randomToken(6));
        fs::create_directories(c.dir, e);
        c.file = c.dir / u8path(safeFilename(ss(name)));
        QFile out(gui::qpath(c.file));
        if (e || !out.open(QIODevice::WriteOnly))
            c.error = out.errorString();
        for (QByteArray part; c.error.isEmpty() && !(part = in.read(1 << 20)).isEmpty();)
            if (out.write(part) != part.size())
                c.error = out.errorString();
        if (c.error.isEmpty() && in.error() != QFileDevice::NoError)  // (a cloud's, cut off: not the file's end)
            c.error = in.errorString();
        if (c.error.isEmpty() && !out.flush())
            c.error = out.errorString();
    }
    in.close();
    if (remove) {  // whatever came of it: the app it is from has it, and it would fail each time
        QFile::remove(in.fileName());
        QDir().rmdir(QFileInfo(in).path());
    }
    return c;
}

void removeAll(const fs::path& dir)
{
    std::error_code e;
    if (!dir.empty())
        fs::remove_all(dir, e);
}

} // namespace

Adder::Adder(QObject* parent) : QObject(parent)
{
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive)
                takeIn();
        });
}

Adder::Services& Adder::services()
{
    static Services s{[](const fs::path& p) { return formats::retrieveMetadataForPdf(p); }, formats::lookup, gui::arxivPdf};
    return s;
}

void Adder::setBusy(int by)
{
    busy_ += by;
    emit changed();
}

// Android: the app's ShareActivity puts them there, each in a folder of its own; iOS: the system.
QStringList& Adder::inboxes()
{
    static QStringList boxes{
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
        QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/inbox",
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + "/Inbox",
#endif
    };
    return boxes;
}

void Adder::takeIn()
{
    if (!library_ || !AppContext::get().editable(library_))
        return;
    auto taken = inboxes().isEmpty() ? QString() : inboxes().front() + "/taken";  // (in iOS's own nothing can be made)
    for (auto& box : inboxes()) {
        QStringList folders{box};
        for (auto& d : QDir(box).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (d.fileName() != "taken")
                folders << d.absoluteFilePath();
        if (!began_)  // (what was being taken when the app ended)
            for (auto& d : QDir(box + "/taken").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
                folders << d.absoluteFilePath();
        for (auto& folder : folders)
            for (auto& f : QDir(folder).entryInfoList({"*.pdf"}, QDir::Files)) {
                // out of the box at once: it is not taken twice
                QDir aside(taken + '/' + qs(randomToken(6)));
                auto to = aside.filePath(f.fileName());
                bool moved = aside.mkpath(".") && QFile::rename(f.absoluteFilePath(), to);
                take(QUrl::fromLocalFile(moved ? to : f.absoluteFilePath()), true);
                if (folder != box)
                    QDir().rmdir(folder);  // (if it is empty now)
            }
    }
    began_ = true;
}

void Adder::addPdf(const QUrl& file) { take(file, false); }

void Adder::take(const QUrl& file, bool remove)
{
    if (!library_ || !AppContext::get().editable(library_))
        return;
    setBusy(1);
    auto library = library_;
    auto collection = ss(collection_);
    apart<Copied>(this, [file, remove] { return copyIn(file, remove); }, [this, library, collection](Copied copied) {
        std::string key;
        if (copied.error.isEmpty()) {
            try {
                auto& lib = AppContext::get().library();
                key = jstr(lib.importAttachment(library, copied.file), "key");
                if (!collection.empty())
                    lib.addToCollection(library, collection, {key});
            } catch (const std::exception& e) {
                copied.error = QString::fromUtf8(e.what());
            }
        }
        if (!copied.error.isEmpty()) {
            removeAll(copied.dir);
            setBusy(-1);
            emit failed(tr("The PDF cannot be added: %1").arg(copied.error));
            return;
        }
        auto name = gui::qpath(copied.file.filename());
        emit began(name);
        apart<Json>(this, [file = copied.file, dir = copied.dir, of = services().ofPdf]() -> Json {
            Json item;
            try {
                if (auto found = of(file))
                    item = found->item;
            } catch (const std::exception&) {  // (no network: it stays a PDF, looked up on a computer)
            }
            removeAll(dir);
            return item;
        }, [this, library, key, name](Json item) {
            setBusy(-1);
            QString parent;
            if (item.is_object())
                parent = gui::applyMetadataMatch(library, qs(key), item);
            emit added(parent.isEmpty() ? qs(key) : parent, parent.isEmpty() ? name : jqs(item, "title"));
        });
    });
}

bool Adder::addByIdentifier(const QString& text)
{
    auto ids = formats::parseIdentifiers(ss(text));
    if (ids.empty() || !library_ || !AppContext::get().editable(library_))
        return false;
    struct Found {
        Json item;
        fs::path dir, pdf;
        QString error;
    };
    for (auto& id : ids) {
        setBusy(1);
        emit began(qs(id.value));
        apart<Found>(this, [id, s = services()] {
            Found f;
            try {
                f.item = s.lookup(id);
                std::error_code e;
                f.dir = fs::temp_directory_path(e) / ("ournotes-" + randomToken(6));
                f.pdf = s.pdf(id, f.item, f.dir);
            } catch (const std::exception& e) {
                f.error = QString::fromUtf8(e.what());
            }
            return f;
        }, [this, id, library = library_, collection = ss(collection_)](Found f) {
            setBusy(-1);
            if (!f.error.isEmpty()) {
                emit failed(tr("%1 was not found: %2").arg(qs(id.value), f.error));
                return;
            }
            auto item = gui::createFromImport(library, f.item, collection);
            if (!f.pdf.empty()) {
                try {
                    AppContext::get().library().importAttachment(library, f.pdf, jstr(item, "key"));
                } catch (const std::exception&) {
                }
            }
            removeAll(f.dir);
            emit added(jqs(item, "key"), jqs(item, "title"));
        });
    }
    return true;
}

} // namespace on::mobile
