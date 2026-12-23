#pragma once

#include <QString>

#include "core/util.h"

class QQmlEngine;

namespace on::mobile {

// Files that C code reads by path, and which are inside the app's package: MicroTeX's fonts
// and the certificate authorities (OpenSSL finds none on a phone). Written out under `dir`,
// once per version, and made known in the environment.
void unpackResources(const fs::path& dir);

// image://icon/<name>[/<anything>]: the app's icons (gui/icons.h); type:<item type> too.
void addIcons(QQmlEngine* engine);

} // namespace on::mobile
