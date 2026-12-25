#pragma once

#include <QColor>
#include <QImage>
#include <QString>
#include <QStringList>

#include "core/config.h"
#include "gui/colors.h"
#include "pdf/document.h"

#include <vector>

namespace on::gui {

enum class Appearance { System, Light, Dark, Hud };

Appearance appearanceFromConfig(const Config& config);  // "/ui/appearance": system | light | dark | hud
QString appearanceKey(Appearance appearance);

// Applies the appearance to the running application; can be called again to switch. System
// is Light or Dark, whichever the system is set to (and follows its later changes): the
// application looks the same on every platform, in the colours of the phone's.
void applyAppearance(Appearance appearance);
bool isDarkTheme();
Theme currentTheme();     // of the three
const Colors& colors();   // its colours
void useTheme(Theme theme);  // these colours in Qt's palette (the phone's app, which has no style, too)

// Colour of formulas in notes: "/notes/formulaColor" if set, else the text colour.
QColor formulaColor(const QColor& textColor);

// Whether PDF pages are shown dark, a choice of the PDFs' own (L on a page, or the
// toolbar), kept for a dark and a light theme each: "/reader/darkPages" (dark by
// default) and "/reader/darkPagesInLightMode" (light by default).
bool darkPdfPages();
void setDarkPdfPages(bool dark);  // for the current theme; every PDF follows
// Their colours adjusted to the paper, dark or gray, so that they are told apart and read on it
// (page_colors.h; on unless turned off: then turned around alone); every PDF follows.
bool adaptPageColors();
void setAdaptPageColors(bool on);
// Links in PDFs marked: black ones blue (on unless turned off); every PDF follows.
bool highlightPdfLinks();
void setHighlightPdfLinks(bool on);
// The page colour, 0..100, for light pages (white .. gray) and dark ones (black .. gray),
// shared by all PDFs: "/reader/pageTone/light" and "/reader/pageTone/dark".
int pageTone(bool darkPages);
void setDefaultPageTones(int light, int dark);  // where none is chosen yet (0 and 0)
void setPageTone(bool darkPages, int tone);
// The three colours of Q, W and E on a page (yellow, red and green to begin with), the
// same for all PDFs: "/reader/palette", in this computer's settings only.
QStringList annotationPalette();
void setAnnotationPalette(const QStringList& colors);  // every PDF follows
// The gray the pages are tinted with at that tone: multiplied onto light pages (white
// paper becomes it, black text stays), screened onto dark ones (black paper becomes it).
QColor pageToneColor(bool darkPages, int tone);
// Recolours a rendered page for dark mode: lightness is inverted and hues are kept, so
// black text on white becomes light text on a dark page while colours stay recognisable.
// Safe to call on any thread.
void darkenPage(QImage& image);
// The same, leaving the given areas (page space, in points) as they are: photos and
// figures keep their colours. An image covering most of the page (a scan, or a page
// background) is recoloured like the rest.
void darkenPage(QImage& image, const std::vector<pdf::Rect>& keep, double scale, pdf::Size page);
QColor darkPageColor();  // what white paper becomes

} // namespace on::gui
