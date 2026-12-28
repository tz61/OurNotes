#pragma once

#include <QFont>

namespace on::gui {

// `font`, with every line set in it as high as one with Chinese in it. Such a line takes the
// height of the font Chinese is drawn in (on Linux half again as high as the letters' own), and
// a text with some lines of each has them unevenly spaced: here all have the same height, and
// their words stand at the same place in it. The letters are drawn in the same fonts as before.
QFont evenLines(const QFont& font);

} // namespace on::gui
