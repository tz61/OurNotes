#pragma once

#include <QTimer>

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <string>

#include "gui/speaker.h"

namespace on::gui {

class Sound;

// Google's WaveNet voices (formats/speech.h): each sentence comes as a sound with the times of its
// words, those that come next while one is heard. What was fetched is kept for a while, so that a
// step back does not ask, and count, once more.
class GoogleSpeaker : public Speaker {
    Q_OBJECT
public:
    // Where the key is, and who counts for all devices. Set by the program; called in other
    // threads, and what they throw (an Error) ends the reading with this voice
    struct Access {
        std::function<bool()> there;               // is there a key? At once, as far as is known
        std::function<std::string(bool anew)> key;  // anew: Google did not take the one before
        std::function<void(int64_t characters)> reserve;
    };
    static Access access;
    static std::string origin;  // of Google's service; another for tests

    // The settings: with it if there is a key, or always the system's
    static bool isWanted();
    static void setWanted(bool wanted);
    static bool isAvailable() { return access.there && access.there(); }
    // The voice for a language: its name ("en-US-Wavenet-F"); empty: none for that language. One is
    // chosen for English of whatever country: a paper does not say of which it is
    static QString voiceFor(const QString& language);
    static void setVoiceFor(const QString& language, const QString& name);  // empty: the usual one
    // To choose from: languages by their codes ("en", "cmn"), the most read first, and their voices
    struct Choice {
        QString code, name;
    };
    static std::vector<Choice> languages();
    static std::vector<Choice> voices(const QString& language);
    static QString sampleOf(const QString& language);  // a few words to hear a voice by

    GoogleSpeaker();
    ~GoogleSpeaker() override;

    bool isSystems() const override { return false; }
    void say(int id, const QString& text, const QString& language, double rate) override;
    void stop() override;
    int lettersAhead() const override { return 260; }
    bool pause() override;
    void resume() override;
    void setUse(Use use) override;
    void setTitle(const QString& title) override;

private:
    struct Shop;
    struct Text {
        int id = 0;
        std::string wanted;  // what the shop has it under
        std::vector<std::pair<int, int>> words;
    };
    void later();
    void go();
    void tick();

    std::shared_ptr<Shop> shop_;
    std::unique_ptr<Sound> sound_;
    std::deque<Text> texts_;  // the first is being said, or is waited for
    std::vector<std::pair<size_t, double>> times_;  // of the words of the first
    size_t next_ = 0;
    bool playing_ = false, paused_ = false;
    int turn_ = 0;  // since the last stop()
    QTimer tick_;
    std::shared_ptr<Speaker> systems_;  // a phone: its lock screen and calls
};

} // namespace on::gui
