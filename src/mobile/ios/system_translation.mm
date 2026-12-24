#include "mobile/translator.h"

#import <Foundation/Foundation.h>

#include <condition_variable>
#include <memory>
#include <mutex>

#include "core/util.h"

extern "C" void ournotes_system_translate(const char* text, const char* target, void* context,
                                          void (*done)(void*, const char* text, const char* source, const char* error));

namespace on::mobile {

namespace {
// Google's codes, which the app keeps, and the system's
std::string systemCode(const std::string& google)
{
    if (google == "zh-CN")
        return "zh-Hans";
    if (google == "zh-TW")
        return "zh-Hant";
    return google == "iw" ? "he" : google == "no" ? "nb" : google;
}
std::string googleCode(const std::string& system)
{
    if (system.rfind("zh", 0) == 0)
        return system.find("Hant") != std::string::npos ? "zh-TW" : "zh-CN";
    return system == "he" ? "iw" : system == "nb" ? "no" : system;
}

struct Answer {
    std::mutex mutex;
    std::condition_variable wake;
    bool there = false;
    std::string text, source, error;
};
} // namespace

// Called on a thread of its own; the system works on the main one.
formats::Translation systemTranslate(const std::string& text, const std::string& target)
{
    auto answer = std::make_shared<Answer>();
    auto* kept = new std::shared_ptr<Answer>(answer);  // (it may come after the wait has ended)
    ournotes_system_translate(text.c_str(), systemCode(target).c_str(), kept,
                              [](void* context, const char* translated, const char* source, const char* error) {
        std::unique_ptr<std::shared_ptr<Answer>> mine(static_cast<std::shared_ptr<Answer>*>(context));
        auto& a = **mine;
        std::lock_guard lock(a.mutex);
        a.text = translated ? translated : "";
        a.source = source ? source : "";
        a.error = error ? error : "";
        a.there = true;
        a.wake.notify_all();
    });
    std::unique_lock lock(answer->mutex);
    // (the first time a language is asked for, the system downloads it)
    if (!answer->wake.wait_for(lock, std::chrono::minutes(5), [&] { return answer->there; }))
        throw Error("The translation did not come.");
    if (!answer->error.empty())
        throw Error(answer->error);
    formats::Translation t;
    t.text = answer->text;
    t.source = googleCode(answer->source);
    t.target = target;
    return t;
}

} // namespace on::mobile
