#pragma once

#include <QColor>
#include <QImage>
#include <QStringList>

namespace on::mobile {

// The app's own icons: lines of one weight with round ends, in any colour. (The desktop's are
// filled and many-coloured, made for 16 pixels.)
QImage glyph(const QString& name, const QColor& color, QSize size);  // null: no such icon
QStringList glyphNames();

} // namespace on::mobile
