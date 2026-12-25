#include "gui/sound.h"

#include <QDir>
#include <QFile>
#include <QJniEnvironment>
#include <QJniObject>
#include <QStandardPaths>

#include <algorithm>

// Android: a MediaPlayer, which plays MP3 from a file. One for each sentence, as its states go
namespace on::gui {

namespace {

class AndroidSound : public Sound {
public:
    ~AndroidSound() override
    {
        release();
        if (!file_.isEmpty())
            QFile::remove(file_);
    }

    bool takesMp3() const override { return true; }
    bool play(const std::string& sound) override
    {
        release();
        const auto dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
        QDir().mkpath(dir);
        file_ = dir + "/reading-aloud.mp3";
        QFile f(file_);
        if (!f.open(QIODevice::WriteOnly) || f.write(sound.data(), (qint64)sound.size()) != (qint64)sound.size())
            return false;
        f.close();
        QJniEnvironment env;
        player_ = QJniObject("android/media/MediaPlayer");
        if (!player_.isValid())
            return false;
        player_.callMethod<void>("setDataSource", "(Ljava/lang/String;)V", QJniObject::fromString(file_).object<jstring>());
        bool ok = !env.checkAndClearExceptions();
        if (ok) {
            player_.callMethod<void>("prepare");
            ok = !env.checkAndClearExceptions();
        }
        if (!ok) {
            release();
            return false;
        }
        if (isQuiet())
            player_.callMethod<void>("setVolume", "(FF)V", 0.0f, 0.0f);
        player_.callMethod<void>("start");
        state_ = env.checkAndClearExceptions() ? Broken : Playing;
        return true;
    }
    void stop() override { release(); }
    void pause() override
    {
        if (state_ != Playing)
            return;
        paused_ = true;
        QJniEnvironment env;
        player_.callMethod<void>("pause");
        env.checkAndClearExceptions();
    }
    void resume() override
    {
        if (state_ != Playing)
            return;
        paused_ = false;
        QJniEnvironment env;
        player_.callMethod<void>("start");
        if (env.checkAndClearExceptions())
            state_ = Broken;
    }
    double position() override
    {
        if (state_ == Playing) {
            QJniEnvironment env;
            const double at = player_.callMethod<jint>("getCurrentPosition") / 1000.0;
            if (!env.checkAndClearExceptions())
                at_ = std::max(at_, at);
        }
        return at_;
    }
    State state() override
    {
        if (state_ == Playing && !paused_) {
            QJniEnvironment env;
            const bool plays = player_.callMethod<jboolean>("isPlaying");
            if (env.checkAndClearExceptions())
                state_ = Broken;
            else if (!plays)
                state_ = Over;
        }
        return state_;
    }

private:
    void release()
    {
        if (player_.isValid()) {
            QJniEnvironment env;
            player_.callMethod<void>("release");
            env.checkAndClearExceptions();
        }
        player_ = {};
        paused_ = false;
        at_ = 0;
        state_ = Over;
    }

    QJniObject player_;
    QString file_;
    bool paused_ = false;
    double at_ = 0;
    State state_ = Over;
};

} // namespace

std::unique_ptr<Sound> Sound::create()
{
    if (maker)
        return maker();
    return std::make_unique<AndroidSound>();
}

} // namespace on::gui
