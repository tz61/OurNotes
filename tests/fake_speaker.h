#pragma once

#include <functional>
#include <memory>
#include <vector>

#include "gui/speaker.h"

// A voice for tests: it keeps what it was given, and is told by the test how far it has come.
class FakeSpeaker : public on::gui::Speaker {
public:
    struct Text {
        int id;
        QString text, language;
        double rate, volume;
    };
    std::vector<Text> texts;  // not said yet; the first is being said
    std::vector<Text> all;    // ever given
    int stops = 0;
    bool pauses = false, paused = false, awake = false;  // pauses: it can within a word
    bool systems = true;
    QString failure;  // it does not speak

    // The one in use; null: none is
    static FakeSpeaker*& last()
    {
        static FakeSpeaker* speaker = nullptr;
        return speaker;
    }
    // While this is there, what reads aloud gets fake voices
    struct InTests {
        InTests() { on::gui::Speaker::maker = on::gui::Speaker::systemsMaker = [] { return std::make_unique<FakeSpeaker>(); }; }
        ~InTests() { on::gui::Speaker::maker = on::gui::Speaker::systemsMaker = nullptr; }
    };

    FakeSpeaker() { last() = this; }
    ~FakeSpeaker() override
    {
        if (last() == this)
            last() = nullptr;
    }

    void say(int id, const QString& text, const QString& language, double rate) override
    {
        if (!failure.isEmpty()) {
            QMetaObject::invokeMethod(this, [this] { emit failed(failure); }, Qt::QueuedConnection);
            return;
        }
        texts.push_back({id, text, language, rate, volume()});
        all.push_back(texts.back());
    }
    void stop() override
    {
        ++stops;
        texts.clear();
        begun_ = false;
        next_ = 0;
        paused = false;
    }
    bool pause() override { return paused = pauses; }
    void resume() override { paused = false; }
    void setUse(Use use) override { awake = use == Use::Reading; }
    bool isSystems() const override { return systems; }

    // Says the next word; the end of a text and the beginning of the next go with it. False: all is said
    bool next()
    {
        while (!texts.empty() && !paused) {
            const auto now = texts.front();  // (what it tells may change them)
            if (!begun_) {
                begun_ = true;
                next_ = 0;
                emit started(now.id);
                if (texts.empty() || texts.front().id != now.id)
                    continue;
            }
            const auto all = words(now.text);
            if (next_ < (int)all.size()) {
                const auto [offset, length] = all[(size_t)next_++];
                emit word(now.id, offset, length);
                return true;
            }
            begun_ = false;
            texts.erase(texts.begin());
            emit finished(now.id);
        }
        return false;
    }
    void say(int words)
    {
        while (words-- > 0 && next()) {}
    }

private:
    bool begun_ = false;
    int next_ = 0;
};
