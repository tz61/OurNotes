#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// QR codes, for signing in on another device (core/login_link.h): text as bytes, error
// correction level M, versions 1 to 20 (up to 666 bytes).
namespace on::qr {

struct Code {
    int size = 0;  // modules a side, without the light border there has to be around it
    std::vector<bool> modules;
    bool dark(int x, int y) const
    {
        return x >= 0 && y >= 0 && x < size && y < size && modules[(size_t)y * (size_t)size + (size_t)x];
    }
};
constexpr int kBorder = 4;  // modules, light

// Throws Error when the text is too long.
Code encode(const std::string& text);

// For a terminal: two modules a character. `colored` says black and white with escape codes, right
// on a dark and on a light background; without, it is right where the letters are dark.
std::string terminalText(const Code& code, bool colored);
// Whether standard output is a terminal that takes them (on Windows it is told to, and to take UTF-8)
bool terminalTakesColors();

// What a picture of a code as encode() makes them says: gray, a byte a pixel, `stride` bytes a
// line. For a camera's: turned, askew, unevenly lit. nullopt: none is in it, or none that can be read.
std::optional<std::string> decode(const uint8_t* gray, int width, int height, int stride);

} // namespace on::qr
