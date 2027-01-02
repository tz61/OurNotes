#include "gui/sound.h"

#include <algorithm>
#include <cmath>

#include <windows.h>

#include <mmsystem.h>

// Windows: waveOut, which takes the samples in one piece
namespace on::gui {

namespace {

class WindowsSound : public Sound {
public:
    ~WindowsSound() override { close(); }

    bool play(const std::string& sound) override
    {
        auto samples = samplesOf(sound);
        if (samples.values.empty())
            return false;
        stop();
        if (out_ && samples.rate != samples_.rate)
            close();
        samples_ = std::move(samples);
        if (isQuiet())
            std::fill(samples_.values.begin(), samples_.values.end(), (int16_t)0);
        if (!out_) {
            WAVEFORMATEX format{};
            format.wFormatTag = WAVE_FORMAT_PCM;
            format.nChannels = 1;
            format.nSamplesPerSec = (DWORD)samples_.rate;
            format.wBitsPerSample = 16;
            format.nBlockAlign = 2;
            format.nAvgBytesPerSec = (DWORD)samples_.rate * 2;
            if (waveOutOpen(&out_, WAVE_MAPPER, &format, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
                out_ = nullptr;
                state_ = Broken;
                return true;
            }
        }
        paused_ = false;
        state_ = give(0) ? Playing : Broken;
        return true;
    }
    void setVolume(double volume) override
    {
        if (volume == volume_)
            return;
        volume_ = volume;
        if (!given_ || state() != Playing)
            return;
        // (what waits cannot be changed any more: it is taken back, and the rest given anew)
        const auto from = std::min((size_t)std::lround(position() * samples_.rate), samples_.values.size() - 1);
        takeBack();
        if (paused_)
            waveOutPause(out_);
        if (!give(from))
            state_ = Broken;
    }
    bool glidesTo(double) const override { return false; }
    void stop() override
    {
        takeBack();
        state_ = Over;
    }
    void pause() override
    {
        paused_ = true;
        if (out_)
            waveOutPause(out_);
    }
    void resume() override
    {
        paused_ = false;
        if (out_)
            waveOutRestart(out_);
    }
    double position() override
    {
        if (!given_)
            return 0;
        MMTIME time{};
        time.wType = TIME_SAMPLES;
        if (waveOutGetPosition(out_, &time, sizeof time) != MMSYSERR_NOERROR)
            return 0;
        const double samples = time.wType == TIME_SAMPLES ? time.u.sample : time.wType == TIME_BYTES ? time.u.cb / 2.0 : time.wType == TIME_MS ? time.u.ms * samples_.rate / 1000.0 : 0;
        return std::min(double(from_) + samples, (double)samples_.values.size()) / samples_.rate;
    }
    State state() override
    {
        if (state_ == Playing && (header_.dwFlags & WHDR_DONE))
            state_ = Over;
        return state_;
    }

private:
    // The sound from a sample on, at the volume
    bool give(size_t from)
    {
        loud_ = atVolume(samples_, volume_);
        from_ = from;
        header_ = {};
        header_.lpData = reinterpret_cast<LPSTR>(loud_.values.data() + from);
        header_.dwBufferLength = (DWORD)((loud_.values.size() - from) * 2);
        given_ = waveOutPrepareHeader(out_, &header_, sizeof header_) == MMSYSERR_NOERROR;
        return given_ && waveOutWrite(out_, &header_, sizeof header_) == MMSYSERR_NOERROR;
    }
    void takeBack()
    {
        if (out_)
            waveOutReset(out_);  // (the position begins anew as well)
        if (given_)
            waveOutUnprepareHeader(out_, &header_, sizeof header_);
        given_ = false;
    }
    void close()
    {
        stop();
        if (out_)
            waveOutClose(out_);
        out_ = nullptr;
    }

    HWAVEOUT out_ = nullptr;
    WAVEHDR header_{};
    Samples samples_, loud_;  // as it came, and at the volume: what Windows has
    size_t from_ = 0;         // the sample it was given from on
    double volume_ = 1;
    bool given_ = false, paused_ = false;
    State state_ = Over;
};

} // namespace

std::unique_ptr<Sound> Sound::create()
{
    if (maker)
        return maker();
    return std::make_unique<WindowsSound>();
}

} // namespace on::gui
