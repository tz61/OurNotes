#pragma once

#include <QByteArray>
#include <QSize>
#include <QString>

class QMimeData;

namespace on::gui {

// A picture to put on a page, as it is kept: a PNG or JPEG file's bytes.
struct PictureFile {
    QByteArray bytes;
    QString filename;   // "picture.png", or the name of the file it is from
    QSize size;         // in its pixels
    bool isNull() const { return bytes.isEmpty(); }
};

// From an image file: a PNG or JPEG as it is (one turned by its camera's orientation is saved
// again, upright), any other kind Qt reads as a PNG. Null, with why in `error`, when it is no picture.
PictureFile pictureFromFile(const QString& path, QString* error = nullptr);

// The one on the clipboard: an image (a screenshot tool's, a browser's), an image file copied
// in a file manager, or the path of one copied as text. Null: none.
PictureFile pictureFromMime(const QMimeData* mime);

// Name filter of the files pictureFromFile takes, for a file dialog.
QString pictureFileFilter();

} // namespace on::gui
