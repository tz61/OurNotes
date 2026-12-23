#pragma once

#include <QString>

#include <functional>

namespace on::mobile {

// iOS only (ios/photo_picker.mm).

// Shows the system's photo picker. It needs no permission: the app is given the picture chosen
// and sees no other. `done` gets a temporary file (a PNG as it is, anything else as an upright
// JPEG of at most 3000 pixels a side) or why there is none; it is not called when nothing is chosen.
void pickPhoto(std::function<void(const QString& file, const QString& error)> done);

// Whether a picture is on the clipboard, without reading it: iOS asks the user about that.
bool clipboardHoldsPicture();

} // namespace on::mobile
