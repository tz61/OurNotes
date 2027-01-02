#include "gui/sound.h"

#include <QLibrary>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <utility>

// Linux: PulseAudio, which PipeWire stands in for as well, else ALSA. Their libraries are looked for
// when they are first needed; what is used of them is written down here (pulse/simple.h, asoundlib.h).
namespace on::gui {

namespace {

constexpr double kAhead = 0.12;  // seconds given to them before they are heard

class Output {
public:
    virtual ~Output() = default;
    virtual bool write(const int16_t* samples, size_t n) = 0;  // waits until they have room
    virtual double behind() = 0;  // seconds from what was written last to what is heard
    virtual void drop() = 0;      // what is not heard yet
};

template <typename F> bool find(QLibrary& lib, F& f, const char* name)
{
    f = reinterpret_cast<F>(lib.resolve(name));
    return f != nullptr;
}

class Pulse : public Output {
public:
    static std::unique_ptr<Output> open(int rate)
    {
        static const Library lib;
        if (!lib.ok)
            return nullptr;
        const Format format{3 /* signed 16 bit, little end first */, (uint32_t)rate, 1};
        const uint32_t none = (uint32_t)-1, bytes = (uint32_t)(rate * kAhead) * 2;
        const Buffer buffer{none, bytes, bytes / 2, none, none};
        int error = 0;
        auto* s = lib.open(nullptr, "OurNotes", 1 /* to play */, nullptr, "Reading aloud", &format, nullptr, &buffer, &error);
        return s ? std::unique_ptr<Output>(new Pulse(lib, s)) : nullptr;
    }
    ~Pulse() override { lib_.free(s_); }
    bool write(const int16_t* samples, size_t n) override
    {
        int error = 0;
        return lib_.write(s_, samples, n * 2, &error) >= 0;
    }
    double behind() override
    {
        int error = 0;
        const auto us = lib_.latency(s_, &error);
        return us == (uint64_t)-1 ? 0 : double(us) / 1e6;
    }
    void drop() override
    {
        int error = 0;
        lib_.flush(s_, &error);
    }

private:
    struct Format {
        int kind;
        uint32_t rate;
        uint8_t channels;
    };
    struct Buffer {
        uint32_t most, target, before, least, piece;
    };
    struct Library {
        void* (*open)(const char*, const char*, int, const char*, const char*, const Format*, const void*, const Buffer*, int*) = nullptr;
        int (*write)(void*, const void*, size_t, int*) = nullptr;
        uint64_t (*latency)(void*, int*) = nullptr;
        int (*flush)(void*, int*) = nullptr;
        void (*free)(void*) = nullptr;
        bool ok = false;
        Library()
        {
            QLibrary lib("pulse-simple", 0);
            ok = lib.load() && find(lib, open, "pa_simple_new") && find(lib, write, "pa_simple_write") && find(lib, latency, "pa_simple_get_latency") &&
                 find(lib, flush, "pa_simple_flush") && find(lib, free, "pa_simple_free");
        }
    };
    Pulse(const Library& lib, void* s) : lib_(lib), s_(s) {}
    const Library& lib_;
    void* s_;
};

class Alsa : public Output {
public:
    static std::unique_ptr<Output> open(int rate)
    {
        static const Library lib;
        void* pcm = nullptr;
        if (!lib.ok || lib.open(&pcm, "default", 0 /* to play */, 0) < 0)
            return nullptr;
        if (lib.set(pcm, 2 /* signed 16 bit, little end first */, 3 /* to be written */, 1, (unsigned)rate, 1, unsigned(kAhead * 1e6)) < 0) {
            lib.close(pcm);
            return nullptr;
        }
        return std::unique_ptr<Output>(new Alsa(lib, pcm, rate));
    }
    ~Alsa() override
    {
        lib_.drop(pcm_);
        lib_.close(pcm_);
    }
    bool write(const int16_t* samples, size_t n) override
    {
        for (int tries = 0; n > 0;) {
            const long done = lib_.write(pcm_, samples, (unsigned long)n);
            if (done > 0) {
                samples += done;
                n -= (size_t)done;
            } else if (++tries > 3 || lib_.recover(pcm_, (int)done, 1) < 0) {  // (it ran dry, or the computer slept)
                return false;
            }
        }
        return true;
    }
    double behind() override
    {
        long samples = 0;
        return lib_.delay(pcm_, &samples) < 0 || samples < 0 ? 0 : double(samples) / rate_;
    }
    void drop() override
    {
        lib_.drop(pcm_);
        lib_.prepare(pcm_);
    }

private:
    struct Library {
        int (*open)(void**, const char*, int, int) = nullptr;
        int (*set)(void*, int, int, unsigned, unsigned, int, unsigned) = nullptr;
        long (*write)(void*, const void*, unsigned long) = nullptr;
        int (*recover)(void*, int, int) = nullptr;
        int (*delay)(void*, long*) = nullptr;
        int (*drop)(void*) = nullptr;
        int (*prepare)(void*) = nullptr;
        int (*close)(void*) = nullptr;
        bool ok = false;
        Library()
        {
            QLibrary lib("asound", 2);
            ok = lib.load() && find(lib, open, "snd_pcm_open") && find(lib, set, "snd_pcm_set_params") && find(lib, write, "snd_pcm_writei") &&
                 find(lib, recover, "snd_pcm_recover") && find(lib, delay, "snd_pcm_delay") && find(lib, drop, "snd_pcm_drop") &&
                 find(lib, prepare, "snd_pcm_prepare") && find(lib, close, "snd_pcm_close");
        }
    };
    Alsa(const Library& lib, void* pcm, int rate) : lib_(lib), pcm_(pcm), rate_(rate) {}
    const Library& lib_;
    void* pcm_;
    int rate_;
};

class LinuxSound : public Sound {
public:
    LinuxSound() : thread_([this] { run(); }) {}
    ~LinuxSound() override
    {
        {
            std::lock_guard lock(mutex_);
            ended_ = true;
        }
        changed_.notify_all();
        thread_.join();  // (it waits for a few hundredths of a second at most)
    }

    bool play(const std::string& sound) override
    {
        auto samples = samplesOf(sound);
        if (samples.values.empty())
            return false;
        if (isQuiet())
            std::fill(samples.values.begin(), samples.values.end(), (int16_t)0);
        std::lock_guard lock(mutex_);
        // (one that is over is not cut off: it was heard to its end)
        drop_ = drop_ || (!samples_.values.empty() && state_ == Playing);
        samples_ = std::move(samples);
        loud_ = atVolume(samples_, volume_);
        written_ = 0;
        heard_ = 0;
        paused_ = false;
        state_ = Playing;
        changed_.notify_all();
        return true;
    }
    void stop() override
    {
        std::lock_guard lock(mutex_);
        drop_ = drop_ || !samples_.values.empty();
        samples_ = {};
        loud_ = {};
        written_ = 0;
        heard_ = 0;
        paused_ = false;
        state_ = Over;
        changed_.notify_all();
    }
    void pause() override
    {
        std::lock_guard lock(mutex_);
        if (paused_ || state_ != Playing)
            return;
        paused_ = true;
        written_ = std::min((size_t)std::max(0.0, heard_ * samples_.rate), samples_.values.size());  // (to go on where it was heard)
        drop_ = true;
        changed_.notify_all();
    }
    void resume() override
    {
        std::lock_guard lock(mutex_);
        paused_ = false;
        changed_.notify_all();
    }
    double position() override
    {
        std::lock_guard lock(mutex_);
        return heard_;
    }
    void setVolume(double volume) override
    {
        std::lock_guard lock(mutex_);
        if (volume == volume_)
            return;
        volume_ = volume;
        if (samples_.values.empty())
            return;
        // (from the one to the other in a hundredth of a second: a step would click)
        const auto was = std::exchange(loud_, atVolume(samples_, volume_));
        const size_t over = (size_t)samples_.rate / 100;
        for (size_t i = 0; i < over && written_ + i < loud_.values.size(); ++i) {
            auto& v = loud_.values[written_ + i];
            v = (int16_t)((was.values[written_ + i] * (int)(over - i) + v * (int)i) / (int)over);
        }
    }
    State state() override
    {
        std::lock_guard lock(mutex_);
        return state_;
    }

private:
    void run()
    {
        std::unique_ptr<Output> out;
        int rate = 0;
        std::vector<int16_t> piece;
        std::unique_lock lock(mutex_);
        while (!ended_) {
            if (drop_) {
                drop_ = false;
                if (out)
                    out->drop();
                continue;
            }
            if (samples_.values.empty() || paused_ || state_ != Playing) {
                auto wanted = [&] { return ended_ || drop_ || (!samples_.values.empty() && !paused_ && state_ == Playing); };
                if (!changed_.wait_for(lock, std::chrono::seconds(2), wanted) && out) {
                    lock.unlock();  // (nothing for a while: others may have the device)
                    out.reset();
                    lock.lock();
                }
                continue;
            }
            if (!out || rate != samples_.rate) {
                rate = samples_.rate;
                lock.unlock();
                out.reset();
                out = Pulse::open(rate);
                if (!out)
                    out = Alsa::open(rate);
                lock.lock();
                if (!out) {
                    state_ = Broken;
                    continue;
                }
                if (drop_ || rate != samples_.rate)
                    continue;
            }
            // A fiftieth of a second; after the end silence, until the last of it has been heard
            const size_t step = (size_t)rate / 50, size = samples_.values.size();
            piece.assign(step, 0);
            for (size_t i = 0; i < step && written_ + i < size; ++i)
                piece[i] = loud_.values[written_ + i];
            lock.unlock();
            const bool ok = out->write(piece.data(), step);
            const double behind = out->behind();
            lock.lock();
            if (drop_ || ended_)
                continue;
            if (!ok) {
                state_ = Broken;
                out.reset();
                continue;
            }
            written_ += step;
            heard_ = std::clamp(double(written_) / rate - behind, heard_, double(size) / rate);
            if (double(written_) / rate - behind >= double(size) / rate)
                state_ = Over;
        }
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    Samples samples_, loud_;  // as it came, and at the volume
    double volume_ = 1;
    size_t written_ = 0;
    double heard_ = 0;
    bool paused_ = false, drop_ = false, ended_ = false;
    State state_ = Over;
    std::thread thread_;  // (last: it uses the others)
};

} // namespace

std::unique_ptr<Sound> Sound::create()
{
    if (maker)
        return maker();
    return std::make_unique<LinuxSound>();
}

} // namespace on::gui
