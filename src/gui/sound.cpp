#include "gui/sound.h"

#include <algorithm>

#include "gui/speaker.h"

namespace on::gui {

std::function<std::unique_ptr<Sound>()> Sound::maker;

bool Sound::isQuiet() { return Speaker::isQuiet(); }

Sound::Samples Sound::samplesOf(const std::string& wav)
{
    auto number = [&](size_t at, int bytes) {
        uint32_t n = 0;
        for (int i = bytes - 1; i >= 0; --i)
            n = n << 8 | (unsigned char)wav[at + (size_t)i];
        return n;
    };
    Samples out;
    if (wav.size() < 12 || wav.compare(0, 4, "RIFF") != 0 || wav.compare(8, 4, "WAVE") != 0)
        return out;
    int channels = 0, rate = 0;
    for (size_t at = 12; at + 8 <= wav.size();) {
        const size_t from = at + 8, length = std::min<size_t>(number(at + 4, 4), wav.size() - from);
        if (wav.compare(at, 4, "fmt ") == 0 && length >= 16) {
            if (number(from, 2) != 1 || number(from + 14, 2) != 16)
                return out;
            channels = (int)number(from + 2, 2);
            rate = (int)number(from + 4, 4);
        } else if (wav.compare(at, 4, "data") == 0) {
            if (channels < 1 || channels > 8 || rate < 4000 || rate > 200000)
                return out;
            const size_t step = 2 * (size_t)channels;
            out.values.reserve(length / step);
            for (size_t i = from; i + step <= from + length; i += step)
                out.values.push_back((int16_t)number(i, 2));
            out.rate = out.values.empty() ? 0 : rate;
            return out;
        }
        at = from + length + (length & 1);
    }
    return out;
}

} // namespace on::gui
