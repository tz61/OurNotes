#include "gui/sound.h"

#include <algorithm>
#include <cmath>
#include <deque>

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

std::string Sound::wavOf(const Samples& samples)
{
    std::string out;
    out.reserve(44 + samples.values.size() * 2);
    auto number = [&](uint32_t n, int bytes) {
        for (int i = 0; i < bytes; ++i)
            out += (char)(n >> (8 * i) & 0xff);
    };
    const auto size = (uint32_t)(samples.values.size() * 2), rate = (uint32_t)samples.rate;
    out += "RIFF";
    number(36 + size, 4);
    out += "WAVEfmt ";
    number(16, 4);
    number(1, 2);  // plain samples
    number(1, 2);  // one channel
    number(rate, 4);
    number(rate * 2, 4);
    number(2, 2);
    number(16, 2);
    out += "data";
    number(size, 4);
    for (const int16_t v : samples.values)
        number((uint16_t)v, 2);
    return out;
}

Sound::Samples Sound::atVolume(const Samples& samples, double volume)
{
    Samples out = samples;
    auto& values = out.values;
    if (volume == 1 || values.empty())
        return out;
    if (volume < 1) {
        for (auto& v : values)
            v = (int16_t)std::lround(v * std::max(volume, 0.0));
        return out;
    }
    // How much louder each sample may get, the least of it in a fiftieth of a second around it, and
    // the mean of that over as long: it changes slowly, and is nowhere more than a sample may get
    constexpr double kMost = 32000;
    const int n = (int)values.size(), around = std::max(1, samples.rate / 50);
    std::vector<float> least((size_t)n);
    std::deque<std::pair<int, float>> window;  // (place, gain), rising: the first is the least
    for (int i = 0, next = 0; i < n; ++i) {
        for (; next < n && next <= i + around; ++next) {
            const double size = std::abs((double)values[(size_t)next]);
            const auto gain = (float)(size * volume > kMost ? std::max(1.0, kMost / size) : volume);
            while (!window.empty() && window.back().second >= gain)
                window.pop_back();
            window.push_back({next, gain});
        }
        while (window.front().first < i - around)
            window.pop_front();
        least[(size_t)i] = window.front().second;
    }
    double sum = 0;
    for (int i = 0; i <= std::min(around, n - 1); ++i)
        sum += least[(size_t)i];
    for (int i = 0; i < n; ++i) {
        const int from = std::max(0, i - around), to = std::min(n - 1, i + around);
        values[(size_t)i] = (int16_t)std::lround(std::clamp(values[(size_t)i] * sum / (to - from + 1), -32767.0, 32767.0));
        if (i - around >= 0)
            sum -= least[(size_t)(i - around)];
        if (i + around + 1 < n)
            sum += least[(size_t)(i + around + 1)];
    }
    return out;
}

} // namespace on::gui
