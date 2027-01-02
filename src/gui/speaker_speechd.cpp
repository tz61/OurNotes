#include "gui/speaker.h"

#include <QLibrary>
#include <QPointer>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <deque>
#include <map>
#include <mutex>
#include <thread>

// Linux: Speech Dispatcher, which most desktops have. Its library is looked for when it is first
// needed, so that OurNotes starts without it; what is used of it is written down here (libspeechd.h).
namespace on::gui {

namespace {

using Told = void (*)(size_t message, size_t client, int type);
using Marked = void (*)(size_t message, size_t client, int type, char* mark);

struct Connection {  // (its first members; the others are its own)
    Told begin, end, cancel, pause, resume;
    Marked mark;
};

constexpr int kThreaded = 1, kAllNotifications = 0x3f, kSsml = 1, kMessage = 2;  // (messages wait for each other)

struct Voice {
    char *name, *language, *variant;
};

struct Library {
    Connection* (*open)(const char*, const char*, const char*, int, const void*, int, char**) = nullptr;
    int (*say)(Connection*, int, const char*) = nullptr;
    int (*cancel)(Connection*) = nullptr;
    int (*notify)(Connection*, int) = nullptr;
    int (*mode)(Connection*, int) = nullptr;
    int (*rate)(Connection*, int) = nullptr;
    int (*volume)(Connection*, int) = nullptr;
    int (*volumeNow)(Connection*) = nullptr;  // null: an old one has it not
    int (*language)(Connection*, const char*) = nullptr;
    char** (*modules)(Connection*) = nullptr;
    char* (*module)(Connection*) = nullptr;  // the one in use
    int (*use)(Connection*, const char*) = nullptr;
    Voice** (*voices)(Connection*) = nullptr;
    bool ok = false;

    Library()
    {
        QLibrary lib("speechd", 2);
        if (!lib.load())
            return;
        ok = true;
        auto find = [&](auto& f, const char* name) {
            f = reinterpret_cast<std::remove_reference_t<decltype(f)>>(lib.resolve(name));
            ok = ok && f;
        };
        find(open, "spd_open2");
        find(say, "spd_say");
        find(cancel, "spd_cancel");
        find(notify, "spd_set_notification_on");
        find(mode, "spd_set_data_mode");
        find(rate, "spd_set_voice_rate");
        find(volume, "spd_set_volume");
        find(language, "spd_set_language");
        find(modules, "spd_list_modules");
        find(module, "spd_get_output_module");
        find(use, "spd_set_output_module");
        find(voices, "spd_list_synthesis_voices");
        volumeNow = reinterpret_cast<decltype(volumeNow)>(lib.resolve("spd_get_volume"));
    }
};

QString missing(const QString& what)
{
    return Speaker::tr("%1\n\nOn Debian and Ubuntu, this installs it:\nsudo apt install speech-dispatcher speech-dispatcher-espeak-ng").arg(what);
}

// -100 … 100, as eSpeak has it: 100 is about three times as fast, -100 half as fast
int speechdRate(double rate) { return std::clamp((int)std::lround(rate >= 1 ? (rate - 1) / 2.1 * 100 : (rate - 1) / 0.52 * 100), -100, 100); }

// -100 … 100; 1: as it is set there (own), which is 100 if nobody has changed it
int speechdVolume(double volume, int own) { return std::clamp((int)std::lround((own + 100) * volume) - 100, -100, 100); }

// The service can have several synthesizers ("modules"). The best first: the one the user has made its
// own, if it is not eSpeak, which comes with it; then those that sound like someone; others the user
// has added; eSpeak, which speaks most languages, but as a machine. "dummy" says that there is none.
int rankOf(const QByteArray& module, const QByteArray& own)
{
    if (module == "dummy")
        return -1;
    static const char* const machines[] = {"espeak-ng", "espeak", "espeak-ng-mbrola", "espeak-mbrola", "flite", "cicero", "dtk"};
    for (int i = 0; i < (int)std::size(machines); ++i)
        if (module.startsWith(machines[i]))
            return module == machines[i] ? 20 - i : 10;
    if (module == own)
        return 100;
    static const char* const good[] = {"kokoro", "piper", "mimic3", "open_jtalk", "openjtalk", "rhvoice", "voxin", "ibmtts", "baratinoo", "kali", "swift", "pico", "festival"};
    for (int i = 0; i < (int)std::size(good); ++i)
        if (module.toLower().contains(good[i]))
            return 90 - i;
    return 50;
}

struct Module {
    QByteArray name;
    int rank = 0;
    std::vector<QByteArray> languages;  // "en", "zh"; none: not told
    bool speaks(const QByteArray& language) const
    {
        return languages.empty() || std::find(languages.begin(), languages.end(), language) != languages.end();
    }
};

// A word's place is the name of the mark before it
QByteArray ssml(const QString& text)
{
    QString out = "<speak>";
    int at = 0;
    for (auto [offset, length] : Speaker::words(text)) {
        out += text.mid(at, offset - at).toHtmlEscaped() + QString("<mark name=\"%1-%2\"/>").arg(offset).arg(length) + text.mid(offset, length).toHtmlEscaped();
        at = offset + length;
    }
    return (out + text.mid(at).toHtmlEscaped() + "</speak>").toUtf8();
}

struct Job {
    int id = -1;  // -1: be silent
    QByteArray text, language;
    int rate = 0;
    double volume = 1;
};

struct Event {
    size_t message = 0;
    char kind = 0;  // b(egin), e(nd), m(ark)
    int offset = 0, length = 0;
};

// What the speaker, the thread that talks to the service (its calls may take a while) and the
// thread the service answers in share. It outlives the speaker when the service hangs.
struct Line {
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<Job> jobs;
    bool closed = false, silent = false;  // silent: closed, and the service has been told to say no more
    QPointer<Speaker> speaker;     // used in its own thread only
    QObject* target = nullptr;     // null once it is gone
    std::map<size_t, int> ids;     // of its messages
    std::vector<Event> early;      // told before the message's number was known

    // (with the mutex held)
    void tell(std::function<void(Speaker*)> what)
    {
        if (target)
            QMetaObject::invokeMethod(target, [s = speaker, what = std::move(what)] {
                if (s)
                    what(s);
            }, Qt::QueuedConnection);
    }
    void pass(const Event& e, int id)
    {
        if (e.kind == 'b')
            tell([id](Speaker* s) { emit s->started(id); });
        else if (e.kind == 'e')
            tell([id](Speaker* s) { emit s->finished(id); });
        else
            tell([id, e](Speaker* s) { emit s->word(id, e.offset, e.length); });
    }
};

std::mutex g_mutex;
std::shared_ptr<Line> g_line;  // the one in use: what is called back is not told whose it is

void hear(const Event& e)
{
    std::shared_ptr<Line> line;
    {
        std::lock_guard lock(g_mutex);
        line = g_line;
    }
    if (!line)
        return;
    std::lock_guard lock(line->mutex);
    auto it = line->ids.find(e.message);
    if (it == line->ids.end()) {
        line->early.push_back(e);
        return;
    }
    line->pass(e, it->second);
    if (e.kind == 'e')
        line->ids.erase(it);
}

void talk(std::shared_ptr<Line> line)
{
    static const Library lib;
    Connection* to = nullptr;
    std::vector<Module> modules;
    QByteArray module;  // in use
    int ownVolume = 100;
    auto fail = [&](const QString& message) {
        std::lock_guard lock(line->mutex);
        line->jobs.clear();
        line->tell([message](Speaker* s) { emit s->failed(message); });
    };
    auto open = [&]() -> bool {
        if (!lib.ok) {
            fail(missing(Speaker::tr("Reading aloud needs Speech Dispatcher, which is not installed.")));
            return false;
        }
        char* error = nullptr;
        to = lib.open("ournotes", "reader", nullptr, kThreaded, nullptr, 1, &error);
        if (!to) {
            // (what it says is long: "Error: Can't connect to unix socket ...: No such file. Autospawn: ...")
            qWarning("Speech Dispatcher: %s", error ? error : "no connection");
            fail(missing(Speaker::tr("Speech Dispatcher, which reads aloud, does not answer.")));
            return false;
        }
        modules.clear();
        const QByteArray own = lib.module(to);
        if (char** names = lib.modules(to))
            for (; *names; ++names)
                if (const int rank = rankOf(*names, own); rank >= 0)
                    modules.push_back({*names, rank, {}});
        std::stable_sort(modules.begin(), modules.end(), [](auto& a, auto& b) { return a.rank > b.rank; });
        module.clear();
        if (modules.size() > 1)
            for (auto& m : modules)
                if (lib.use(to, m.name.constData()) == 0)
                    if (Voice** voices = lib.voices(to))
                        for (; *voices; ++voices)
                            m.languages.push_back(QByteArray((*voices)->language).split('-').value(0).split('_').value(0).toLower());
        if (modules.empty()) {
            to = nullptr;  // (looked at again the next time)
            fail(missing(Speaker::tr("Speech Dispatcher has no voice to read aloud with.")));
            return false;
        }
        to->begin = [](size_t m, size_t, int) { hear({m, 'b'}); };
        to->end = [](size_t m, size_t, int) { hear({m, 'e'}); };
        to->cancel = to->pause = to->resume = [](size_t, size_t, int) {};
        to->mark = [](size_t m, size_t, int, char* mark) {
            const auto parts = QByteArray(mark).split('-');
            if (parts.size() == 2)
                hear({m, 'm', parts[0].toInt(), parts[1].toInt()});
        };
        lib.notify(to, kAllNotifications);
        lib.mode(to, kSsml);
        ownVolume = lib.volumeNow ? std::clamp(lib.volumeNow(to), -100, 100) : 100;
        return true;
    };
    QByteArray language;
    int rate = 0;
    double volume = 1;
    for (;;) {
        Job job;
        {
            std::unique_lock lock(line->mutex);
            line->wake.wait(lock, [&] { return line->closed || !line->jobs.empty(); });
            if (line->jobs.empty())
                break;
            job = std::move(line->jobs.front());
            line->jobs.pop_front();
        }
        if (job.id < 0) {
            if (to)
                lib.cancel(to);
            continue;
        }
        for (bool again : {true, false}) {
            const bool fresh = !to;
            if (fresh && !open())
                break;
            const auto speaks = std::find_if(modules.begin(), modules.end(), [&](auto& m) { return m.speaks(job.language.split('-').value(0)); });
            const auto& best = speaks != modules.end() ? *speaks : modules.front();
            const bool other = best.name != module;
            if (other)
                lib.use(to, best.name.constData());
            module = best.name;
            if (fresh || other || job.language != language)
                lib.language(to, job.language.constData());
            if (fresh || job.rate != rate)
                lib.rate(to, job.rate);
            if (Speaker::isQuiet() ? fresh : job.volume != (fresh ? 1 : volume))
                lib.volume(to, Speaker::isQuiet() ? -100 : speechdVolume(job.volume, ownVolume));
            language = job.language;
            rate = job.rate;
            volume = job.volume;
            const int message = lib.say(to, kMessage, job.text.constData());
            if (message >= 0) {
                std::lock_guard lock(line->mutex);
                line->ids[(size_t)message] = job.id;
                for (auto& e : line->early)
                    if (e.message == (size_t)message)
                        line->pass(e, job.id);
                line->early.clear();
                break;
            }
            to = nullptr;  // the service was ended meanwhile: once more
            if (!again)
                fail(missing(Speaker::tr("Speech Dispatcher, which reads aloud, does not answer.")));
        }
    }
    if (to)
        lib.cancel(to);  // (the connection is closed with the program: closing it has been seen to hang)
    std::lock_guard lock(line->mutex);
    line->silent = true;
    line->wake.notify_all();
}

class SpeechdSpeaker : public Speaker {
public:
    SpeechdSpeaker() : line_(std::make_shared<Line>())
    {
        line_->speaker = this;
        line_->target = this;
        {
            std::lock_guard lock(g_mutex);
            g_line = line_;
        }
        std::thread(talk, line_).detach();
    }
    ~SpeechdSpeaker() override
    {
        {
            std::lock_guard lock(line_->mutex);
            line_->jobs.clear();
            line_->closed = true;
            line_->target = nullptr;
        }
        line_->wake.notify_all();
        {   // (when the program ends now, the service would go on speaking without it)
            std::unique_lock lock(line_->mutex);
            line_->wake.wait_for(lock, std::chrono::milliseconds(400), [&] { return line_->silent; });
        }
        std::lock_guard lock(g_mutex);
        if (g_line == line_)
            g_line.reset();
    }
    void say(int id, const QString& text, const QString& language, double rate) override
    {
        // ("en-US" is a voice's of eSpeak, "zh-CN" is not known to every service)
        push({id, ssml(text), (language.startsWith("en") ? language : language.section('-', 0, 0)).toUtf8(), speechdRate(rate), volume()});
    }
    void stop() override
    {
        {
            std::lock_guard lock(line_->mutex);
            line_->jobs.clear();
            line_->ids.clear();
        }
        push({});
    }

private:
    void push(Job job)
    {
        {
            std::lock_guard lock(line_->mutex);
            line_->jobs.push_back(std::move(job));
        }
        line_->wake.notify_all();
    }
    std::shared_ptr<Line> line_;
};

} // namespace

std::unique_ptr<Speaker> Speaker::create() { return std::make_unique<SpeechdSpeaker>(); }

} // namespace on::gui
