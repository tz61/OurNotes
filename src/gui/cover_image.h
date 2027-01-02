#pragma once

#include <QImage>
#include <QString>

#include "core/util.h"

namespace on::gui {

// The first page of a PDF, small, for lists: rendered once and kept as a JPEG in a folder.

// The picture's name; empty if the file is not here. Another file in its place has another.
QString coverId(const QString& key, const fs::path& pdf);
// The picture of that name, made of `pdf` when it is not in `dir` yet; null if it has none (a
// password, a file that cannot be read). How many pages the PDF has is with it: coverPages.
// Takes a while: for a thread of its own.
QImage coverImage(const fs::path& dir, const QString& id, const fs::path& pdf);
int coverPages(const QImage& cover);  // 0: not known
// As it is shown: the page's top, `height` times as high as wide, with round corners (`radius`
// of its width), `width` pixels wide at most (0: all it has).
QImage coverCut(QImage page, double height, double radius, int width);

} // namespace on::gui
