#include "gui/speaker.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <sapi.h>

#include <algorithm>
#include <cmath>
#include <deque>
#include <map>
#include <mutex>
#include <string>
#include <thread>

// Windows: SAPI, with the voices of the system's settings. In a thread of its own, which owns the voice.
namespace on::gui {

namespace {

template <class T>
class Com {
public:
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    ~Com() { reset(); }
    void reset()
    {
        if (p_)
            p_->Release();
        p_ = nullptr;
    }
    T** put()
    {
        reset();
        return &p_;
    }
    T* get() const { return p_; }
    T* operator->() const { return p_; }
    explicit operator bool() const { return p_ != nullptr; }

private:
    T* p_ = nullptr;
};

struct Job {
    enum What { Say, Stop, Pause, Resume, End } what = Say;
    int id = 0;
    std::wstring text, language;
    long rate = 0;
    USHORT volume = 100;
};

// -10 … 10: a third as fast, three times as fast
long sapiRate(double rate) { return std::clamp(std::lround(10 * std::log(rate) / std::log(3.0)), -10L, 10L); }

class SapiSpeaker : public Speaker {
public:
    SapiSpeaker() : wake_(CreateEventW(nullptr, FALSE, FALSE, nullptr)), thread_([this] { talk(); }) {}
    ~SapiSpeaker() override
    {
        push({Job::End, 0, {}, {}, 0}, true);
        thread_.join();
        CloseHandle(wake_);
    }
    void say(int id, const QString& text, const QString& language, double rate) override
    {
        push({Job::Say, id, text.toStdWString(), language.toStdWString(), sapiRate(rate), USHORT(isQuiet() ? 0 : std::lround(100 * std::min(volume(), 1.0)))});
    }
    void stop() override { push({Job::Stop, 0, {}, {}, 0}, true); }
    bool pause() override
    {
        push({Job::Pause, 0, {}, {}, 0});
        return true;
    }
    void resume() override { push({Job::Resume, 0, {}, {}, 0}); }

private:
    void push(Job job, bool alone = false)
    {
        {
            std::lock_guard lock(mutex_);
            if (alone)
                jobs_.clear();
            jobs_.push_back(std::move(job));
        }
        SetEvent(wake_);
    }
    template <class F>
    void tell(F what)
    {
        QMetaObject::invokeMethod(this, [this, what] { what(this); }, Qt::QueuedConnection);
    }

    // The first voice of a language that is installed: a classic one, or one of those that came with a
    // language of Windows
    static void findVoice(const std::wstring& language, Com<ISpObjectToken>& token)
    {
        const LCID exact = LocaleNameToLCID(language.c_str(), 0);
        if (exact == 0)
            return;
        wchar_t wanted[32];
        swprintf_s(wanted, L"Language=%x", (unsigned)exact);
        for (const wchar_t* where : {SPCAT_VOICES, L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices"}) {
            Com<ISpObjectTokenCategory> category;
            if (FAILED(CoCreateInstance(__uuidof(SpObjectTokenCategory), nullptr, CLSCTX_ALL, __uuidof(ISpObjectTokenCategory),
                                        reinterpret_cast<void**>(category.put()))) ||
                FAILED(category->SetId(where, FALSE)))
                continue;
            Com<IEnumSpObjectTokens> tokens;
            if (SUCCEEDED(category->EnumTokens(wanted, nullptr, tokens.put())) && tokens && tokens->Next(1, token.put(), nullptr) == S_OK)
                return;
            token.reset();
        }
    }

    void talk()
    {
        const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
        {
            Com<ISpVoice> voice;
            std::map<ULONG, int> ids;  // of the texts it was given
            std::wstring language;
            bool paused = false;
            HANDLE told = nullptr;
            auto open = [&] {
                if (voice)
                    return true;
                if (FAILED(CoCreateInstance(__uuidof(SpVoice), nullptr, CLSCTX_ALL, __uuidof(ISpVoice), reinterpret_cast<void**>(voice.put()))))
                    return false;
                const ULONGLONG events = SPFEI(SPEI_START_INPUT_STREAM) | SPFEI(SPEI_END_INPUT_STREAM) | SPFEI(SPEI_WORD_BOUNDARY);
                voice->SetInterest(events, events);
                voice->SetNotifyWin32Event();
                told = voice->GetNotifyEventHandle();
                return true;
            };
            for (bool on = true; on;) {
                HANDLE both[] = {wake_, told};
                WaitForMultipleObjects(told ? 2 : 1, both, FALSE, INFINITE);
                std::deque<Job> jobs;
                {
                    std::lock_guard lock(mutex_);
                    jobs.swap(jobs_);
                }
                for (auto& job : jobs) {
                    if (job.what == Job::Say) {
                        if (!open()) {
                            tell([](Speaker* s) { emit s->failed(Speaker::tr("Windows has no voice to read aloud with. One can be added in its settings, under Speech.")); });
                            break;
                        }
                        if (job.language != language) {
                            language = job.language;
                            Com<ISpObjectToken> token;
                            findVoice(language, token);
                            voice->SetVoice(token.get());  // (null: the one of the settings)
                        }
                        voice->SetRate(job.rate);
                        voice->SetVolume(job.volume);
                        ULONG stream = 0;
                        if (SUCCEEDED(voice->Speak(job.text.c_str(), SPF_ASYNC | SPF_IS_NOT_XML, &stream)))
                            ids[stream] = job.id;
                        else
                            tell([](Speaker* s) { emit s->failed(Speaker::tr("Windows could not read this aloud: is there a voice in its settings, under Speech, and a loudspeaker?")); });
                    } else if (job.what == Job::End) {
                        on = false;
                    }
                    if (!voice)
                        continue;
                    if (job.what == Job::Pause && !paused) {
                        voice->Pause();
                        paused = true;
                    } else if (paused && job.what != Job::Pause && job.what != Job::Say) {
                        if (job.what != Job::Resume)
                            voice->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
                        voice->Resume();
                        paused = false;
                    }
                    if (job.what == Job::Stop || job.what == Job::End) {
                        voice->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
                        ids.clear();
                    }
                }
                SPEVENT event = {};
                ULONG count = 0;
                while (voice && voice->GetEvents(1, &event, &count) == S_OK && count == 1) {
                    auto it = ids.find(event.ulStreamNum);
                    if (it == ids.end())
                        continue;
                    const int id = it->second;
                    if (event.eEventId == SPEI_START_INPUT_STREAM) {
                        tell([id](Speaker* s) { emit s->started(id); });
                    } else if (event.eEventId == SPEI_WORD_BOUNDARY) {
                        const int from = int(event.lParam), length = int(event.wParam);
                        tell([id, from, length](Speaker* s) { emit s->word(id, from, length); });
                    } else if (event.eEventId == SPEI_END_INPUT_STREAM) {
                        ids.erase(it);
                        tell([id](Speaker* s) { emit s->finished(id); });
                    }
                }
            }
        }
        if (com)
            CoUninitialize();
    }

    HANDLE wake_;
    std::mutex mutex_;
    std::deque<Job> jobs_;
    std::thread thread_;  // (the last: it uses the others)
};

} // namespace

std::unique_ptr<Speaker> Speaker::create() { return std::make_unique<SapiSpeaker>(); }

} // namespace on::gui
