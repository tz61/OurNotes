#include "gui/sound.h"

#import <AVFoundation/AVFoundation.h>

namespace on::gui {

namespace {

class AppleSound : public Sound {
public:
    ~AppleSound() override { [player_ stop]; }

    bool takesMp3() const override { return true; }
    bool play(const std::string& sound) override
    {
        [player_ stop];
        paused_ = false;
        NSError* error = nil;
        player_ = [[AVAudioPlayer alloc] initWithData:[NSData dataWithBytes:sound.data() length:sound.size()] error:&error];
        if (!player_)
            return false;
        if (isQuiet())
            player_.volume = 0;
        state_ = [player_ play] ? Playing : Broken;
        return true;
    }
    void stop() override
    {
        [player_ stop];
        player_ = nil;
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
