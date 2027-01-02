#include "gui/speaker.h"

#include <QPointer>

#include <algorithm>
#include <cmath>
#include <iterator>

#import <AVFoundation/AVFoundation.h>
#if TARGET_OS_IPHONE
#import <MediaPlayer/MediaPlayer.h>
#import <UIKit/UIKit.h>
#endif

// macOS and iOS: AVSpeechSynthesizer, with the voices of the system's settings.

@interface OurNotesUtterance : AVSpeechUtterance
@property(nonatomic) int number;
@end
@implementation OurNotesUtterance
@end

@interface OurNotesVoice : NSObject <AVSpeechSynthesizerDelegate> {
@public
    QPointer<on::gui::Speaker> speaker;
    AVSpeechSynthesizer* synthesizer;
    BOOL reading;
}
@end

namespace {

// AVSpeechUtterance's rate goes from 0 to 1 and is not in proportion to how fast it speaks. 0.5: as
// fast as the voice speaks by itself. As measured with an English voice on macOS 26
float appleRate(double speed)
{
    struct { double speed; float rate; } const known[] = {{0.5, 0.f}, {0.67, 0.15f}, {0.77, 0.3f}, {0.91, 0.43f}, {1, 0.5f}, {1.12, 0.525f}, {1.29, 0.55f}, {1.43, 0.575f}, {1.59, 0.6f}, {1.83, 0.65f}, {2.11, 0.7f}, {2.49, 0.75f}, {2.81, 0.8f}, {3.12, 0.85f}};
    if (speed <= known[0].speed)
        return known[0].rate;
    for (size_t i = 1; i < std::size(known); ++i)
        if (speed <= known[i].speed) {
            const double part = (speed - known[i - 1].speed) / (known[i].speed - known[i - 1].speed);
            return float(known[i - 1].rate + part * (known[i].rate - known[i - 1].rate));
        }
    return known[std::size(known) - 1].rate;
}

// The best that is installed: one of those that were downloaded in the settings ("enhanced",
// "premium") before the one that comes with the system. Null: the system's own choice
AVSpeechSynthesisVoice* voiceFor(NSString* language)
{
    static NSMutableDictionary<NSString*, id>* known = [NSMutableDictionary new];
    if (id voice = known[language])
        return voice == NSNull.null ? nil : voice;
    AVSpeechSynthesisVoice* best = [AVSpeechSynthesisVoice voiceWithLanguage:language];
    if (!best)
        best = [AVSpeechSynthesisVoice voiceWithLanguage:[language componentsSeparatedByString:@"-"].firstObject];
    for (AVSpeechSynthesisVoice* voice in AVSpeechSynthesisVoice.speechVoices)
        if ([voice.language isEqualToString:best ? best.language : language] && voice.quality > (best ? best.quality : 0))
            best = voice;
    known[language] = best ? best : (id)NSNull.null;
    return best;
}

} // namespace

@implementation OurNotesVoice

- (instancetype)initFor:(on::gui::Speaker*)to
{
    if ((self = [super init])) {
        speaker = to;
        synthesizer = [AVSpeechSynthesizer new];
        synthesizer.delegate = self;
#if TARGET_OS_IPHONE
        NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
        AVAudioSession* session = AVAudioSession.sharedInstance;
        [center addObserver:self selector:@selector(interrupted:) name:AVAudioSessionInterruptionNotification object:session];
        [center addObserver:self selector:@selector(rerouted:) name:AVAudioSessionRouteChangeNotification object:session];
        MPRemoteCommandCenter* remote = MPRemoteCommandCenter.sharedCommandCenter;
        [remote.playCommand addTarget:self action:@selector(play:)];
        [remote.pauseCommand addTarget:self action:@selector(pause:)];
        [remote.togglePlayPauseCommand addTarget:self action:@selector(toggle:)];
#endif
    }
    return self;
}

// (told in whatever thread; the speaker lives in the main one)
- (void)tell:(std::function<void(on::gui::Speaker*)>)what
{
    dispatch_async(dispatch_get_main_queue(), ^{
      if (self->speaker)
          what(self->speaker);
    });
}

- (void)speechSynthesizer:(AVSpeechSynthesizer*)synthesizer didStartSpeechUtterance:(AVSpeechUtterance*)utterance
{
    const int number = ((OurNotesUtterance*)utterance).number;
    [self tell:[number](on::gui::Speaker* s) { emit s->started(number); }];
}
- (void)speechSynthesizer:(AVSpeechSynthesizer*)synthesizer didFinishSpeechUtterance:(AVSpeechUtterance*)utterance
{
    const int number = ((OurNotesUtterance*)utterance).number;
    [self tell:[number](on::gui::Speaker* s) { emit s->finished(number); }];
}
- (void)speechSynthesizer:(AVSpeechSynthesizer*)synthesizer willSpeakRangeOfSpeechString:(NSRange)range utterance:(AVSpeechUtterance*)utterance
{
    const int number = ((OurNotesUtterance*)utterance).number;
    if (range.location != NSNotFound && range.length > 0)
        [self tell:[number, range](on::gui::Speaker* s) { emit s->word(number, int(range.location), int(range.length)); }];
}

#if TARGET_OS_IPHONE
- (void)interrupted:(NSNotification*)note  // a call, another app's sound
{
    if ([note.userInfo[AVAudioSessionInterruptionTypeKey] unsignedIntegerValue] == AVAudioSessionInterruptionTypeBegan)
        [self tell:[](on::gui::Speaker* s) { emit s->interrupted(); }];
}
- (void)rerouted:(NSNotification*)note  // the headphones are out
{
    if ([note.userInfo[AVAudioSessionRouteChangeReasonKey] unsignedIntegerValue] == AVAudioSessionRouteChangeReasonOldDeviceUnavailable)
        [self tell:[](on::gui::Speaker* s) { emit s->interrupted(); }];
}
- (MPRemoteCommandHandlerStatus)play:(MPRemoteCommandEvent*)event
{
    [self tell:[](on::gui::Speaker* s) { emit s->commanded(true); }];
    return MPRemoteCommandHandlerStatusSuccess;
}
- (MPRemoteCommandHandlerStatus)pause:(MPRemoteCommandEvent*)event
{
    [self tell:[](on::gui::Speaker* s) { emit s->commanded(false); }];
    return MPRemoteCommandHandlerStatusSuccess;
}
- (MPRemoteCommandHandlerStatus)toggle:(MPRemoteCommandEvent*)event
{
    const bool goesOn = !reading;
    [self tell:[goesOn](on::gui::Speaker* s) { emit s->commanded(goesOn); }];
    return MPRemoteCommandHandlerStatusSuccess;
}
- (void)leave
{
    [NSNotificationCenter.defaultCenter removeObserver:self];
    MPRemoteCommandCenter* remote = MPRemoteCommandCenter.sharedCommandCenter;
    [remote.playCommand removeTarget:self];
    [remote.pauseCommand removeTarget:self];
    [remote.togglePlayPauseCommand removeTarget:self];
}
#endif

@end

namespace on::gui {

namespace {

class AppleSpeaker : public Speaker {
public:
    AppleSpeaker() : voice_([[OurNotesVoice alloc] initFor:this]) {}
    ~AppleSpeaker() override
    {
        voice_->speaker = nullptr;
        voice_->synthesizer.delegate = nil;
        [voice_->synthesizer stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
#if TARGET_OS_IPHONE
        setUse(Use::None);
        [voice_ leave];
#endif
    }
    void say(int id, const QString& text, const QString& language, double rate) override
    {
        OurNotesUtterance* utterance = [[OurNotesUtterance alloc] initWithString:text.toNSString()];
        utterance.number = id;
        utterance.voice = voiceFor(language.toNSString());
        utterance.rate = appleRate(rate);
        utterance.volume = isQuiet() ? 0 : (float)std::min(volume(), 1.0);
        [voice_->synthesizer speakUtterance:utterance];
    }
    void stop() override
    {
        // (all that waits goes as well; one that was paused is stopped only like this)
        [voice_->synthesizer stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
    }
    bool pause() override { return [voice_->synthesizer pauseSpeakingAtBoundary:AVSpeechBoundaryImmediate]; }
    void resume() override { [voice_->synthesizer continueSpeaking]; }
#if TARGET_OS_IPHONE
    void setUse(Use use) override
    {
        if (use == use_)
            return;
        use_ = use;
        voice_->reading = use == Use::Reading;
        UIApplication.sharedApplication.idleTimerDisabled = use == Use::Reading;
        AVAudioSession* session = AVAudioSession.sharedInstance;
        MPNowPlayingInfoCenter* now = MPNowPlayingInfoCenter.defaultCenter;
        if (use == Use::Reading) {
            // (heard with the switch at the side on silent as well, and with the screen locked. Over the
            // music of another app if there is some: it plays on. The buttons of the lock screen are
            // that app's then, so only then)
            const AVAudioSessionCategoryOptions beside = session.otherAudioPlaying ? AVAudioSessionCategoryOptionMixWithOthers : 0;
            [session setCategory:AVAudioSessionCategoryPlayback mode:AVAudioSessionModeSpokenAudio options:beside error:nil];
            [session setActive:YES error:nil];
        }
        if (use == Use::None) {
            now.nowPlayingInfo = nil;
            // (once it is silent; what another app played goes on)
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, int64_t(0.3 * NSEC_PER_SEC)), dispatch_get_main_queue(), ^{
              if (!voicesInUse())
                  [AVAudioSession.sharedInstance setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nil];
            });
        } else {
            now.nowPlayingInfo = @{
                MPMediaItemPropertyTitle : title_.toNSString(),
                MPMediaItemPropertyArtist : @"OurNotes",
                MPNowPlayingInfoPropertyPlaybackRate : @(use == Use::Reading ? 1.0 : 0.0),
            };
        }
        inUse() = use != Use::None;
    }
    void setTitle(const QString& title) override { title_ = title; }

private:
    static bool& inUse()
    {
        static bool on = false;
        return on;
    }
    static bool voicesInUse() { return inUse(); }
    Use use_ = Use::None;
    QString title_;
#endif

private:
    OurNotesVoice* voice_;
};

} // namespace

std::unique_ptr<Speaker> Speaker::create() { return std::make_unique<AppleSpeaker>(); }

} // namespace on::gui
