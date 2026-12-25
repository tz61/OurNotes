#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace on::gui {

// Plays a sound that is in memory, and tells how far it has been heard: macOS and iOS
// (sound_apple.mm), Android (sound_android.cpp), Windows (sound_windows.cpp), and PulseAudio (or
// PipeWire in its place) or ALSA on Linux (sound_linux.cpp). For one thread, and it does not wait.
class Sound {
public:
    static std::unique_ptr<Sound> create();
    static std::function<std::unique_ptr<Sound>()> maker;  // for tests: another in its place

    virtual ~Sound() = default;
    virtual bool takesMp3() const { return false; }  // else WAV with 16 bit samples alone
    virtual bool play(const std::string& sound) = 0;  // in place of the one before. False: it cannot
    virtual void stop() = 0;
    virtual void pause() = 0;
    virtual void resume() = 0;
    virtual double position() = 0;  // of what is heard now, in seconds
    enum State { Playing, Over, Broken };
    virtual State state() = 0;

protected:
    struct Samples {
        int rate = 0;
        std::vector<int16_t> values;  // of one channel
    };
    static Samples samplesOf(const std::string& wav);  // empty: it is none
    static bool isQuiet();                             // (Speaker's)
};

} // namespace on::gui
