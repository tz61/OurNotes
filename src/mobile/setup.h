#pragma once

#include <QStringList>

#include <functional>

#include "core/util.h"

class QQmlEngine;
class QWindow;

namespace on::mobile {

// Files that C code reads by path, and which are inside the app's package: MicroTeX's fonts
// and the certificate authorities (OpenSSL finds none on a phone). Written out under `dir`,
// once per version, and made known in the environment.
void unpackResources(const fs::path& dir);

// Which of Android's fonts writes Chinese characters: the one of the first of the device's
// languages that has them, else simplified Chinese (as the system's own apps do; Qt takes any).
QString hanFont(const QStringList& languages);
void chooseFonts();

// image://icon/<name>/<rrggbb or aarrggbb>: the app's icons (glyphs.h), in a colour;
// image://cover/...: PDFs' first pages (App.cover), kept in `covers`.
void addImages(QQmlEngine* engine, const fs::path& covers);

void releaseFontTables();  // what shaping a text has copied out of the fonts; made anew when one is shaped

#ifdef Q_OS_IOS
// As many pictures a second as the screen shows; to be called before the QApplication is made
void askForScreenRate();
void watchScreenBuffers();  // what dropScreenBuffers() lets go; to be called before a window is made
void hideHomeLine();        // the line at the bottom, away while the screen is not touched
void guardEditMenu();       // Qt crashed where the tap that would open the menu ends the typing
void dropScreenBuffers(QWindow* window, std::function<bool()> stillAway);  // a moment after the app is left
#endif

} // namespace on::mobile
