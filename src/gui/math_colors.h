#pragma once

#include <QColor>
#include <QString>

#include <optional>

namespace on::gui {

// Colours in LaTeX, as they are written there: red, ForestGreen, red!50!blue, #ff8800, and with a
// model ([HTML]{FF8800}, [rgb]{1,0.5,0}, [RGB], [gray], [cmyk]).
std::optional<QColor> latexColor(const QString& written, const QString& model = {});

// A formula's LaTeX with its colours as MicroTeX takes them (it knows few names, no models, and leaves
// \color out): \textcolor{#rrggbb}{...} of each, one that could not be read on the ground there (dark
// under light words, `text`, and the other way round) a little lighter or darker; words on a
// \colorbox dark or light as that asks. A colour of no such name is that of the text.
QString drawnColors(const QString& latex, const QColor& text);

} // namespace on::gui
