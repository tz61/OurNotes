#include "mobile/setup.h"

#include <QDirIterator>
#include <QFile>
#include <QIcon>
#include <QQmlEngine>
#include <QQuickImageProvider>

#include "gui/common.h"
#include "gui/icons.h"
#include "ournotes/version.h"

namespace on::mobile {

namespace {

class IconProvider : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(Pixmap) {}
    QPixmap requestPixmap(const QString& id, QSize* size, const QSize& requested) override
    {
        auto name = id.section('/', 0, 0);
        auto icon = name.startsWith("type:") ? gui::itemTypeIcon(name.mid(5)) : gui::icon(name);
        QSize s = requested.isValid() ? requested : QSize(24, 24);
        auto pixmap = icon.pixmap(s, 1.0);
        if (size)
            *size = pixmap.size();
        return pixmap;
    }
};

} // namespace

void unpackResources(const fs::path& dir)
{
    auto marker = dir / "version";
    std::error_code ec;
    bool there = false;
    try {
        there = fs::exists(marker, ec) && readFile(marker) == OURNOTES_VERSION;
    } catch (const std::exception&) {
    }
    if (!there) {
        fs::remove_all(dir, ec);
        const QString root = ":/ournotes/files/";
        for (QDirIterator it(root, QDir::Files | QDir::Hidden, QDirIterator::Subdirectories); it.hasNext();) {
            QFile in(it.next());
            auto out = dir / gui::fspath(in.fileName().mid(root.size()));
            if (!in.open(QIODevice::ReadOnly))
                continue;
            fs::create_directories(out.parent_path());
            writeFileAtomic(out, in.readAll().toStdString());
        }
        fs::create_directories(dir);
        writeFileAtomic(marker, OURNOTES_VERSION);
    }
    qputenv("OURNOTES_MICROTEX_RES", QByteArray::fromStdString(pathString(dir / "microtex")));
    if (fs::exists(dir / "cacert.pem", ec))
        qputenv("OURNOTES_CA_FILE", QByteArray::fromStdString(pathString(dir / "cacert.pem")));
}

void addIcons(QQmlEngine* engine) { engine->addImageProvider("icon", new IconProvider); }

} // namespace on::mobile
