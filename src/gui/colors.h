#pragma once

#include <QColor>
#include <QString>

namespace on::gui {

// The colours of a theme, the same ones on computers, phones and tablets: the desktop makes
// its palette of them (theme.cpp), the phone's app reads them in Theme.qml.
struct Colors {
    bool dark;
    QColor paper;       // what is read and written: lists, fields, notes
    QColor ground;      // behind cards
    QColor surface;     // cards
    QColor sheet;       // comes over the page, with cards on it; a window's ground
    QColor raised;      // over all that: menus, buttons
    QColor fill;        // fields on a page, chips, what the pointer is over
    QColor ink;
    QColor soft;        // second lines
    QColor faint;       // icons that wait, words where nothing is written yet
    QColor line;        // drawn over any of these (not opaque)
    QColor border;      // the same as an opaque colour, around a field or a button
    QColor accent;
    QColor overAccent;  // words on it
    QColor tint;        // behind what is chosen (not opaque)
    QColor chosen;      // the same on paper, as an opaque colour
    QColor danger;
    QColor desk;        // around a PDF's pages
    QColor shade;       // over what waits behind a sheet
    QColor second;      // a second accent: marks, where one is wanted
    QColor visited;     // a link followed
};

enum class Theme { Light, Dark, Hud };
const Colors& themeColors(Theme theme);

} // namespace on::gui
