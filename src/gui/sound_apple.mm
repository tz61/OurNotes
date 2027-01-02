#include "gui/sound.h"

#include <algorithm>
#include <cstring>

#import <AVFoundation/AVFoundation.h>
#import <AudioToolbox/AudioToolbox.h>

namespace on::gui {

namespace {

// The samples of a sound of any kind the system knows, such as MP3. Empty: it is none
Sound::Samples decoded(const std::string& sound)
{
    Sound::Samples out;
    AudioFileID file = nullptr;
    const auto read = [](void* from, SInt64 at, UInt32 wanted, void* to, UInt32* got) -> OSStatus {
        auto& sound = *static_cast<const std::string*>(from);
        *got = at < 0 || at >= (SInt64)sound.size() ? 0 : (UInt32)std::min<SInt64>(wanted, (SInt64)sound.size() - at);
        std::memcpy(to, sound.data() + (*got ? at : 0), *got);
        return noErr;
    };
    const auto size = [](void* from) -> SInt64 { return (SInt64)static_cast<const std::string*>(from)->size(); };
    if (AudioFileOpenWithCallbacks(const_cast<std::string*>(&sound), read, nullptr, size, nullptr, 0, &file) != noErr)
        return out;
    ExtAudioFileRef reader = nullptr;
    AudioStreamBasicDescription kind{};
    UInt32 length = sizeof kind;
    if (ExtAudioFileWrapAudioFileID(file, false, &reader) == noErr &&
        ExtAudioFileGetProperty(reader, kExtAudioFileProperty_FileDataFormat, &length, &kind) == noErr && kind.mSampleRate >= 4000) {
        const double rate = kind.mSampleRate;
        kind = {};
        kind.mSampleRate = rate;
        kind.mFormatID = kAudioFormatLinearPCM;
        kind.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
        kind.mChannelsPerFrame = 1;
        kind.mBitsPerChannel = 16;
        kind.mBytesPerFrame = kind.mBytesPerPacket = 2;
        kind.mFramesPerPacket = 1;
        bool ok = ExtAudioFileSetProperty(reader, kExtAudioFileProperty_ClientDataFormat, sizeof kind, &kind) == noErr;
        std::vector<int16_t> piece(8192);
        while (ok) {
            AudioBufferList list{};
            list.mNumberBuffers = 1;
            list.mBuffers[0].mNumberChannels = 1;
            list.mBuffers[0].mDataByteSize = (UInt32)(piece.size() * 2);
            list.mBuffers[0].mData = piece.data();
            UInt32 frames = (UInt32)piece.size();
            ok = ExtAudioFileRead(reader, &frames, &list) == noErr;
            if (!ok || frames == 0)
                break;
            out.values.insert(out.values.end(), piece.begin(), piece.begin() + frames);
        }
        out.rate = (int)rate;
        if (!ok)
            out = {};
    }
    if (reader)
        ExtAudioFileDispose(reader);
    AudioFileClose(file);
    return out;
}

// An AVAudioPlayer gets softer by itself. Louder than the sound is, it is given samples that are
class AppleSound : public Sound {
public:
    ~AppleSound() override { [player_ stop]; }

    bool takesMp3() const override { return true; }
    bool play(const std::string& sound) override
    {
        [player_ stop];
        paused_ = false;
        sound_ = sound;
        samples_ = {};
        player_ = make();
        if (!player_)
            return false;
        state_ = [player_ play] ? Playing : Broken;
        return true;
    }
    void setVolume(double volume) override
    {
        if (volume == volume_)
            return;
        volume_ = volume;
        if (!player_ || state() != Playing)
            return;
        if (glidesTo(volume_)) {
            if (!isQuiet())
                [player_ setVolume:(float)volume_ fadeDuration:0.02];
            return;
        }
        AVAudioPlayer* next = make();
        if (!next)
            return;
        [next prepareToPlay];
        next.currentTime = player_.currentTime;
        [player_ stop];
        player_ = next;
        if (!paused_ && ![player_ play])
            state_ = Broken;
    }
    bool glidesTo(double volume) const override { return volume <= 1 && loud_ == 1; }
    void stop() override
    {
        [player_ stop];
        player_ = nil;
        sound_.clear();
        samples_ = {};
        paused_ = false;
        state_ = Over;
    }
    void pause() override
    {
        paused_ = true;
        [player_ pause];
    }
    void resume() override
    {
        paused_ = false;
        if (player_ && ![player_ play])
            state_ = Broken;
    }
    double position() override
    {
        if (player_ && (player_.playing || paused_))
            at_ = player_.currentTime;
        return player_ ? at_ : 0;
    }
    State state() override
    {
        if (state_ == Playing && !paused_ && !player_.playing)
            state_ = Over;
        return state_;
    }

private:
    AVAudioPlayer* make()
    {
        loud_ = 1;
        NSData* data = nil;
        if (volume_ > 1) {
            if (samples_.values.empty())
                samples_ = decoded(sound_);
            if (!samples_.values.empty()) {
                const auto wav = wavOf(atVolume(samples_, volume_));
                data = [NSData dataWithBytes:wav.data() length:wav.size()];
                loud_ = volume_;
            }
        }
        if (!data)
            data = [NSData dataWithBytes:sound_.data() length:sound_.size()];
        AVAudioPlayer* player = [[AVAudioPlayer alloc] initWithData:data error:nil];
        player.volume = isQuiet() ? 0 : (float)std::min(volume_, 1.0);
        return player;
    }

    std::string sound_;
    Samples samples_;  // of it, once they are needed
    double volume_ = 1;
    double loud_ = 1;  // what the player was given is so much louder than the sound
    AVAudioPlayer* player_ = nil;
    bool paused_ = false;
    double at_ = 0;
    State state_ = Over;
};

} // namespace

std::unique_ptr<Sound> Sound::create()
{
    if (maker)
        return maker();
    return std::make_unique<AppleSound>();
}

} // namespace on::gui
