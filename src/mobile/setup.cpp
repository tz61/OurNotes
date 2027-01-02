#include "mobile/setup.h"

#include <QDirIterator>
#include <QFile>
#include <QFontDatabase>
#include <QLocale>
#include <QQmlEngine>
#include <QQuickImageProvider>
#ifdef OURNOTES_QT_PRIVATE
#include <private/qfont_p.h>
#include <private/qfontengine_p.h>
#endif

#include "gui/common.h"
#include "gui/glyphs.h"
#include "mobile/covers.h"
#include "ournotes/version.h"

namespace on::mobile {

namespace {

class IconProvider : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(Image) {}
    QImage requestImage(const QString& id, QSize* size, const QSize& requested) override
    {
        QColor color('#' + id.section('/', 1, 1));
        auto image = gui::glyph(id.section('/', 0, 0), color.isValid() ? color : QColor(Qt::black),
                           requested.isValid() ? requested : QSize(24, 24));
        if (size)
            *size = image.size();
        return image;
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

void addImages(QQmlEngine* engine, const fs::path& covers)
{
    engine->addImageProvider("icon", new IconProvider);
    engine->addImageProvider("cover", new Covers(covers));
}

QString hanFont(const QStringList& languages)
{
    for (auto& l : languages) {
        if (l.startsWith("ja"))
            return "Noto Sans CJK JP";
        if (l.startsWith("ko"))
            return "Noto Sans CJK KR";
        if (l.startsWith("zh") || l.startsWith("yue"))
            return l.contains("Hant") || (!l.contains("Hans") && (l.endsWith("TW") || l.endsWith("HK") || l.endsWith("MO")))
                       ? "Noto Sans CJK TC" : "Noto Sans CJK SC";
    }
    return "Noto Sans CJK SC";
}

void chooseFonts()
{
#ifdef Q_OS_ANDROID
    auto font = hanFont(QLocale::system().uiLanguages());
    if (!QFontDatabase::hasFamily(font))
        return;
    // (a Chinese comma or stop after a word of another script is of that script)
    for (auto script : {QChar::Script_Han, QChar::Script_Latin, QChar::Script_Greek, QChar::Script_Common})
        QFontDatabase::addApplicationFallbackFontFamily(script, font);
#endif
}

// Every size and weight of a font has a copy of its own of the tables that say how letters go
// together, half a megabyte each and more: ten together, or twenty, on a phone
void releaseFontTables()
{
#ifdef OURNOTES_QT_PRIVATE
    for (auto& engine : std::as_const(QFontCache::instance()->engineCache)) {
        engine.data->font_.reset();
        engine.data->face_.reset();
    }
#endif
}

} // namespace on::mobile
