#include "gui/reader/picture_source.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QMimeData>
#include <QUrl>

namespace on::gui {

namespace {

QByteArray fileOf(const QImage& image, const char* format = "PNG", int quality = -1)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    return image.save(&buffer, format, quality) ? bytes : QByteArray();
}

// The file a text names, if it is nothing but the path of a file there is.
QString fileNamed(QString text)
{
    text = text.trimmed();
    if (text.isEmpty() || text.size() > 4096 || text.contains('\n'))
        return {};
    if (text.size() > 2 && (text[0] == '"' || text[0] == '\'') && text.back() == text[0])
        text = text.mid(1, text.size() - 2);  // (as Windows' "Copy as path" has it)
    if (text.startsWith("file:", Qt::CaseInsensitive))
        text = QUrl(text).toLocalFile();
    else if (text.startsWith("~/"))
        text = QDir::homePath() + text.mid(1);
    QFileInfo info(text);
    return info.isAbsolute() && info.isFile() ? text : QString();
}

} // namespace

PictureFile pictureFromFile(const QString& path, QString* error)
{
    auto fail = [&](const QString& why) {
        if (error)
            *error = why;
        return PictureFile();
    };
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return fail(file.errorString());
    QImageReader reader(&file);
    reader.setDecideFormatFromContent(true);
    reader.setAutoTransform(true);
    auto format = reader.format();
    bool turned = reader.transformation() != QImageIOHandler::TransformationNone;
    auto image = reader.read();
    if (image.isNull())
        return fail(reader.errorString());
    PictureFile picture;
    picture.size = image.size();
    auto name = QFileInfo(path).completeBaseName();
    if (name.isEmpty())
        name = "picture";
    if (!turned && (format == "png" || format == "jpeg")) {
        file.seek(0);
        picture.bytes = file.readAll();
        picture.filename = name + (format == "png" ? ".png" : ".jpg");
    } else if (format == "jpeg") {  // (a photo: many times as large as a PNG)
        picture.bytes = fileOf(image, "JPEG", 92);
        picture.filename = name + ".jpg";
    } else {
        picture.bytes = fileOf(image);
        picture.filename = name + ".png";
    }
    if (picture.bytes.isEmpty())
        return fail(QCoreApplication::translate("PictureFile", "The picture cannot be read."));
    return picture;
}

PictureFile pictureFromMime(const QMimeData* mime)
{
    if (!mime)
        return {};
    // a file first: a file manager may put its icon beside it, as an image
    for (auto& url : mime->urls())
        if (url.isLocalFile())
            if (auto picture = pictureFromFile(url.toLocalFile()); !picture.isNull())
                return picture;
    if (mime->hasImage()) {
        auto image = qvariant_cast<QImage>(mime->imageData());
        if (!image.isNull())
            return {fileOf(image), "picture.png", image.size()};
    }
    if (mime->hasText())
        if (auto path = fileNamed(mime->text()); !path.isEmpty())
            return pictureFromFile(path);
    return {};
}

QString pictureFileFilter()
{
    QStringList patterns;
    for (auto& format : QImageReader::supportedImageFormats())
        if (format != "pdf")  // (Qt's PDF plugin: a page of one is no picture here)
            patterns << "*." + QString::fromLatin1(format);
    return QCoreApplication::translate("PictureFile", "Pictures (%1)").arg(patterns.join(' '));
}

} // namespace on::gui
