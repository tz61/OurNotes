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
    // Who has the key, and counts for all devices: the server that is synced with (sync::GoogleAccess).
    // Called in other threads; what they throw (an Error) ends the reading with this voice
    struct Access {
        // The key to ask Google with, so many characters counted; empty: there is none
        std::function<std::string(int64_t characters)> reserve;
        std::function<void(int64_t characters)> giveBack;   // nothing came of it
        std::function<bool(const std::string& key)> refused;  // by Google. True: there is another by now
    };
    static std::function<Access()> maker;  // for tests: another in its place

    // Is there a key? At once, as far as is known; look() asks the server, and
    // AppContext::googleVoicesChanged() tells of a change. sometimes: not if it was asked just now
    static bool isAvailable();
    static void look(bool sometimes = false);

    // The settings: with it if there is a key, or always the system's
    static bool isWanted();
    static void setWanted(bool wanted);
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
    bool isStale() const override;  // another server is in use by now
    void say(int id, const QString& text, const QString& language, double rate) override;
    void stop() override;
    bool followsVolume() const override { return true; }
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
    QTimer turning_;  // the volume
    std::shared_ptr<Speaker> systems_;  // a phone: its lock screen and calls
};

} // namespace on::gui
