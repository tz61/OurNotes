#include "gui/speaker.h"

#include <QCoreApplication>
#include <QHash>
#include <QJniEnvironment>
#include <QJniObject>

#include <iterator>
#include <mutex>

// Android: TextToSpeech, through org.ournotes.Voice (src/mobile/android/src).
namespace on::gui {

namespace {

constexpr const char* kVoice = "org/ournotes/Voice";

// What it is told is told in threads of the system, also when the speaker is just going away: it is
// known by a number there, not by its address
std::mutex g_mutex;
QHash<jlong, Speaker*> g_speakers;
jlong g_last = 0;

void tell(jlong to, std::function<void(Speaker*)> what)
{
    std::lock_guard lock(g_mutex);
    if (auto* speaker = g_speakers.value(to))
        QMetaObject::invokeMethod(speaker, [speaker, what = std::move(what)] { what(speaker); }, Qt::QueuedConnection);
}

void started(JNIEnv*, jclass, jlong to, jint id)
{
    tell(to, [id](Speaker* s) { emit s->started(id); });
}
void word(JNIEnv*, jclass, jlong to, jint id, jint from, jint length)
{
    tell(to, [id, from, length](Speaker* s) { emit s->word(id, from, length); });
}
void finished(JNIEnv*, jclass, jlong to, jint id)
{
    tell(to, [id](Speaker* s) { emit s->finished(id); });
}
void failed(JNIEnv*, jclass, jlong to, jboolean none)
{
    tell(to, [none](Speaker* s) {
        emit s->failed(none ? Speaker::tr("There is no voice on this device. One can be chosen in the system's settings, under Text-to-speech.")
                            : Speaker::tr("The voice of this device could not read this."));
    });
}
void interrupted(JNIEnv*, jclass, jlong to)
{
    tell(to, [](Speaker* s) { emit s->interrupted(); });
}

void commanded(JNIEnv*, jclass, jlong to, jboolean play)
{
    tell(to, [play](Speaker* s) { emit s->commanded(play); });
}

bool makeKnown()
{
    static const bool known = [] {
        const JNINativeMethod methods[] = {
            {"started", "(JI)V", reinterpret_cast<void*>(started)},
            {"word", "(JIII)V", reinterpret_cast<void*>(word)},
            {"finished", "(JI)V", reinterpret_cast<void*>(finished)},
            {"failed", "(JZ)V", reinterpret_cast<void*>(failed)},
            {"interrupted", "(J)V", reinterpret_cast<void*>(interrupted)},
            {"commanded", "(JZ)V", reinterpret_cast<void*>(commanded)},
        };
        QJniEnvironment env;
        return env.registerNativeMethods(kVoice, methods, int(std::size(methods)));
    }();
    return known;
}

class AndroidSpeaker : public Speaker {
public:
    AndroidSpeaker()
    {
        {
            std::lock_guard lock(g_mutex);
            number_ = ++g_last;
            g_speakers.insert(number_, this);
        }
        if (makeKnown())
            voice_ = QJniObject(kVoice, "(Landroid/content/Context;JZ)V", QNativeInterface::QAndroidApplication::context().object(), number_, jboolean(isQuiet()));
    }
    ~AndroidSpeaker() override
    {
        {
            std::lock_guard lock(g_mutex);
            g_speakers.remove(number_);
        }
        if (voice_.isValid())
            voice_.callMethod<void>("end");
    }
    void say(int id, const QString& text, const QString& language, double rate) override
    {
        if (!voice_.isValid()) {
            QMetaObject::invokeMethod(this, [this] { emit failed(tr("The voice of this device could not read this.")); }, Qt::QueuedConnection);
            return;
        }
        voice_.callMethod<void>("say", "(ILjava/lang/String;Ljava/lang/String;FF)V", jint(id), QJniObject::fromString(text).object<jstring>(),
                                QJniObject::fromString(language).object<jstring>(), jfloat(rate), jfloat(volume()));
    }
    void stop() override
    {
        if (voice_.isValid())
            voice_.callMethod<void>("stop");
    }
    void setUse(Use use) override
    {
        if (voice_.isValid())
            voice_.callMethod<void>("use", "(ILjava/lang/String;)V", jint(use), QJniObject::fromString(title_).object<jstring>());
    }
    void setTitle(const QString& title) override { title_ = title; }

private:
    jlong number_ = 0;
    QString title_;
    QJniObject voice_;
};

} // namespace

std::unique_ptr<Speaker> Speaker::create() { return std::make_unique<AndroidSpeaker>(); }

} // namespace on::gui
