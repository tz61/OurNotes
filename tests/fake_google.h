#pragma once

#include <httplib.h>

#include <QByteArray>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "core/json.h"
#include "gui/sound.h"
#include "gui/speaker_google.h"
#include "sync/google_service.h"

// A sound whose time the test tells
class FakeSound : public on::gui::Sound {
public:
    static FakeSound*& last()
    {
        static FakeSound* sound = nullptr;
        return sound;
    }
    struct InTests {
        InTests() { on::gui::Sound::maker = [] { return std::make_unique<FakeSound>(); }; }
        ~InTests() { on::gui::Sound::maker = nullptr; }
    };
    FakeSound() { last() = this; }
    ~FakeSound() override { last() = nullptr; }
    bool play(const std::string& sound) override
    {
        played.push_back(sound);
        at = 0;
        now = Playing;
        return sound != "bad";
    }
    void stop() override { now = Over; }
    void pause() override { paused = true; }
    void resume() override { paused = false; }
    double position() override { return at; }
    State state() override { return now; }
    void setVolume(double to) override { volume = to; }
    std::vector<std::string> played;
    double at = 0, volume = 1;
    bool paused = false;
    State now = Over;
};

// Google's service, as it answers: the sound is the text itself, a word begins every second
struct FakeVoices {
    httplib::Server server;
    std::thread thread;
    std::mutex mutex;
    std::vector<std::string> asked;  // the texts, without the marks
    std::vector<std::string> keys;
    std::vector<on::Json> bodies;
    std::string good = "key";
    std::atomic<bool> holds{false};
    std::string before;
    int port = 0;

    FakeVoices()
    {
        server.Post("/v1beta1/text:synthesize", [this](const httplib::Request& q, httplib::Response& a) {
            while (holds)
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            const auto j = on::Json::parse(q.body);
            std::string ssml = j["input"]["ssml"], text;
            on::Json times = on::Json::array();
            for (size_t i = 0; i < ssml.size(); ++i) {
                if (ssml[i] != '<') {
                    text += ssml[i];
                    continue;
                }
                const auto end = ssml.find('>', i);
                if (ssml.compare(i, 5, "<mark") == 0) {
                    const auto name = ssml.substr(i + 12, end - i - 14);
                    times.push_back({{"markName", name}, {"timeSeconds", (double)times.size()}});
                }
                i = end;
            }
            std::lock_guard lock(mutex);
            keys.push_back(q.get_header_value("X-Goog-Api-Key"));
            if (keys.back() != good) {
                a.status = 400;
                a.set_content(R"({"error":{"message":"API key not valid.","details":[{"reason":"API_KEY_INVALID"}]}})", "application/json");
                return;
            }
            asked.push_back(text);
            bodies.push_back(j);
            a.set_content(on::Json{{"audioContent", QByteArray::fromStdString(text).toBase64().toStdString()}, {"timepoints", times}}.dump(), "application/json");
        });
        port = server.bind_to_any_port("127.0.0.1");
        thread = std::thread([this] { server.listen_after_bind(); });
        server.wait_until_ready();
        before = std::exchange(on::sync::googleAddresses().speech, "http://127.0.0.1:" + std::to_string(port));
    }
    ~FakeVoices()
    {
        holds = false;
        server.stop();
        thread.join();
        on::sync::googleAddresses().speech = before;
        on::gui::GoogleSpeaker::maker = nullptr;
    }
    size_t count()
    {
        std::lock_guard lock(mutex);
        return asked.size();
    }
};
