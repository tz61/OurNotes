#include "gui/recent_reading.h"

#include <QDate>
#include <QDateTime>

#include <algorithm>

#include "core/library.h"
#include "core/reading_log.h"
#include "core/schema.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/reading_timer.h"

namespace on::gui {

namespace {

constexpr size_t kMost = 12;
constexpr int kDays = 30;  // of the reading time that is looked at
constexpr int kWords = 420;

bool isGone(const Json& item) { return jbool(item, "deleted") || jint(item, "deleted"); }

void remember(const char* list, Json now)
{
    auto& config = AppContext::get().config();
    now["time"] = (int64_t)QDateTime::currentSecsSinceEpoch();
    Json out = Json::array({now});
    if (auto all = config.get(list, Json::array()); all.is_array())
        for (auto& r : all)
            if (out.size() < kMost && r.is_object() && (jstr(r, "key") != jstr(now, "key") || jint(r, "library") != jint(now, "library")))
                out.push_back(r);
    config.set(list, out);
    config.save();
}

} // namespace

double RecentRead::progress() const
{
    return note || pages < 1 ? -1 : pages == 1 ? 1 : std::clamp(double(page) / (pages - 1), 0.0, 1.0);
}

void rememberPdf(const char* list, int64_t libraryId, const std::string& key, int page, int pages)
{
    remember(list, Json{{"library", libraryId}, {"key", key}, {"page", page}, {"pages", pages}});
}

void rememberNote(const char* list, int64_t libraryId, const std::string& key, int at)
{
    if (auto note = AppContext::get().library().item(libraryId, key); note && jstr(*note, "parentItem").empty())
        remember(list, Json{{"library", libraryId}, {"key", key}, {"at", at}});
}

std::vector<RecentRead> recentlyRead(const char* list, int64_t libraryId)
{
    auto& lib = AppContext::get().library();
    std::vector<RecentRead> read;
    auto of = [&](const std::string& key) -> RecentRead& {
        for (auto& r : read)
            if (r.key == key)
                return r;
        read.emplace_back();
        read.back().key = key;
        return read.back();
    };
    if (auto here = AppContext::get().config().get(list, Json::array()); here.is_array())
        for (auto& r : here)
            if (r.is_object() && jint(r, "library") == libraryId) {
                auto& e = of(jstr(r, "key"));
                e.time = jint(r, "time");
                e.page = r.contains("page") ? (int)jint(r, "page") : -1;
                e.pages = (int)jint(r, "pages");
                e.at = (int)jint(r, "at");
            }
    auto info = lib.library(libraryId);
    if (auto log = readingLogLibrary(lib); log && info) {
        auto today = QDate::currentDate();
        for (auto& s : readingSessions(lib, *log, readingDay(today.addDays(-kDays)), readingDay(today)))
            if (s.library == info->uid) {
                auto& e = of(s.attachment);
                e.time = std::max(e.time, s.end);
            }
    }
    std::stable_sort(read.begin(), read.end(), [](const RecentRead& a, const RecentRead& b) { return a.time > b.time; });

    std::vector<RecentRead> out;
    for (auto& r : read) {
        if (out.size() >= kMost)
            break;
        auto item = lib.item(libraryId, r.key);
        if (!item || isGone(*item))
            continue;
        const auto parentKey = jstr(*item, "parentItem");
        if (jstr(*item, "itemType") == "note") {
            if (!parentKey.empty())
                continue;
            const auto html = jstr(*item, "note");
            r.title = qs(noteTitle(html));
            if (r.title.isEmpty())
                continue;
            r.note = true;
            r.page = -1;
            r.pages = 0;
            const auto text = htmlToText(html);
            if (auto end = text.find('\n'); end != std::string::npos)
                r.words = qs(text).section('\n', 1).left(kWords);
            out.push_back(std::move(r));
            continue;
        }
        if (jstr(*item, "contentType") != "application/pdf")
            continue;
        auto parent = lib.item(libraryId, parentKey);
        if (parent && isGone(*parent))
            continue;
        auto& d = parent ? *parent : *item;
        r.title = jqs(d, "title");
        r.by = qs(creatorSummary(d.value("creators", Json::array()), schema::primaryCreatorType(jstr(d, "itemType"))));  // (as in the list)
        // (read further elsewhere: the page there)
        if (auto shared = lib.setting(libraryId, "lastPageIndex_" + r.key); shared.is_number_integer())
            r.page = shared.get<int>();
        r.file = lib.attachmentFile(libraryId, *item);
        out.push_back(std::move(r));
    }
    return out;
}

} // namespace on::gui
