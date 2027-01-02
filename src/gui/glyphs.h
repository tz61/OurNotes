#pragma once

#include <QColor>
#include <QIcon>
#include <QImage>
#include <QStringList>

namespace on::gui {

// Icons of lines of one weight with round ends, in any colour: the phone's app's, and those of the
// desktop's notes. (Its other ones are filled and many-coloured, made for 16 pixels: icons.h.)
QImage glyph(const QString& name, const QColor& color, QSize size);  // null: no such icon
QStringList glyphNames();
// The same for a button of the desktop's: in the palette's colour for its words, of the theme as it
// is when it is drawn
QIcon glyphIcon(const QString& name);

} // namespace on::gui
