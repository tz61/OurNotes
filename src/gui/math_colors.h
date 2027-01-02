#pragma once

#include <QColor>
#include <QString>

#include <optional>

namespace on::gui {

// Colours in LaTeX, as they are written there: red, ForestGreen, red!50!blue, #ff8800, and with a
// model ([HTML]{FF8800}, [rgb]{1,0.5,0}, [RGB], [gray], [cmyk]).
std::optional<QColor> latexColor(const QString& written, const QString& model = {});

// The colours that words and highlights have here, by LaTeX's names (red, blue, green, orange, yellow,
// violet, magenta, gray): in a formula each is as it is in words, not LaTeX's own (#ff0000 is, and so
// is what is mixed of them). The name of one of ours, and one of ours by its name.
QString latexNameOf(const QColor& color);
std::optional<QColor> ownColorNamed(const QString& name);

// A formula's LaTeX with its colours as MicroTeX takes them (it knows few names, no models, and leaves
// \color out): \textcolor{#rrggbb}{...} of each, one that could not be read on the ground there (dark
// under light words, `text`, and the other way round) a little lighter or darker; words on a
// \colorbox dark or light as that asks. A colour of no such name is that of the text.
QString drawnColors(const QString& latex, const QColor& text);

} // namespace on::gui
