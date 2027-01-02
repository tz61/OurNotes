#pragma once

#include <QObject>
#include <QString>

#include <functional>
#include <memory>
#include <utility>
#include <vector>

namespace on::gui {

// The voices of the system, to read text aloud: macOS and iOS (speaker_apple.mm), Android
// (speaker_android.cpp), Windows (speaker_sapi.cpp), and Speech Dispatcher on Linux
// (speaker_speechd.cpp). What it tells comes in the thread it lives in. Another voice can be one
// too, such as one that comes over the network as sound with the times of its words: what it is
// given ahead it can fetch meanwhile, it may begin late, and it tells its words by its own clock.
class Speaker : public QObject {
    Q_OBJECT
public:
    // The voice to read with: here it is chosen, Google's (speaker_google.h) if there is a key and the
    // settings want it, else the system's. One for the program, made when it is first asked for and
    // gone with who asked last
    static std::shared_ptr<Speaker> shared();
    static std::shared_ptr<Speaker> systems();  // when that one fails and is not the system's
    virtual bool isSystems() const { return true; }
    virtual bool isStale() const { return false; }  // another is to be made in its place
    // For tests: others in their place
    static std::function<std::unique_ptr<Speaker>()> maker, systemsMaker;

    // Says a text, after those given before it; it need not begin at once (started()). id: how it is
    // spoken of; each has its own. language: "en-US", "zh-CN"; rate: 1 is as fast as the voice speaks
    // by itself. At most ReadAloud::kMostBytes of text.
    virtual void say(int id, const QString& text, const QString& language, double rate) = 0;
    virtual void stop() = 0;  // at once, and what was to come as well
    // Follows volume() in what it is saying as well. False: in what it is given next
    virtual bool followsVolume() const { return false; }
    virtual int lettersAhead() const { return 60; }  // how much it wants of what comes next
    // Within a word, to go on from there. False: this one cannot, stop it and say the rest again
    virtual bool pause() { return false; }
    virtual void resume() {}
    // A phone: the screen stays on while it is read. Music of another app that plays as it begins
    // plays on beside it; else the sound is the app's own until the end. What is read, for the lock
    // screen
    enum class Use { None, Paused, Reading };
    virtual void setUse(Use) {}
    virtual void setTitle(const QString&) {}

    // Where the words of a text are: offset and length. Chinese and Japanese, written without
    // spaces: a few letters at a time
    static std::vector<std::pair<int, int>> words(const QString& text);
    // How loud, beside what else is heard (music): 1 as the voice is by itself. One for the program, on
    // this device alone, like all in its Config. AppContext::readAloudVolumeChanged() tells
    static double volume();
    static void setVolume(double volume, bool kept = true);  // kept: false while it is being moved
    static constexpr double kSoftest = 0.1, kLoudest = 3;
    // As loud as the voice that is chosen now gets: kLoudest, or 1. Most systems' voices are at their
    // loudest by themselves; a sound that is ours to play, and all of Android's, can be made louder
    static double loudest();

    static bool isQuiet();  // OURNOTES_QUIET_SPEECH, to try it: all but the sound

signals:
    void started(int id);
    void word(int id, int offset, int length);  // is said now. Not every voice tells
    void finished(int id);
    void failed(const QString& message);
    void interrupted();         // by a call, or the headphones are out: it should pause
    void commanded(bool play);  // the buttons of the lock screen or the headphones

private:
    static std::unique_ptr<Speaker> create();  // the system's (each has its own file)
};

} // namespace on::gui
