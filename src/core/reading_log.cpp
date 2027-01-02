#include "core/reading_log.h"

#include <algorithm>
#include <map>
#include <utility>

#include "core/library.h"
#include "core/util.h"

namespace on {

std::optional<int64_t> readingLogLibrary(Library& lib)
{
    for (auto& l : lib.libraries())
        if (l.type == "user")
            return l.id;
    return std::nullopt;
}

static constexpr const char* kIdleMinutes = "readingIdleMinutes";

std::optional<int> readingIdleMinutes(Library& lib)
{
    if (auto id = readingLogLibrary(lib))
        if (auto minutes = lib.setting(*id, kIdleMinutes); minutes.is_number())
            return int(std::clamp(minutes.get<double>(), 1.0, 30.0));
    return std::nullopt;
}

void setReadingIdleMinutes(Library& lib, int minutes)
{
    if (auto id = readingLogLibrary(lib))
        lib.setSetting(*id, kIdleMinutes, std::clamp(minutes, 1, 30));
}

std::string readingLogKey(const std::string& day, const std::string& deviceId)
{
    return kReadingLogPrefix + day + "_" + deviceId;
}

std::vector<PaperRead> papersRead(const std::vector<ReadingSession>& sessions, int64_t from, int64_t to)
{
    struct Read {
        PaperRead paper;
        std::vector<ReadingSession> all, notes;
    };
    std::map<std::pair<std::string, std::string>, Read> papers;
    for (auto& s : sessions) {
        if (!readingSeconds({s}, from, to))
            continue;
        auto& read = papers[{s.library, s.item}];
        read.all.push_back(s);
        if (s.note)
            read.notes.push_back(s);
        auto& p = read.paper;
        ++p.sessions;
        if (s.end >= p.last) {
            p.last = s.end;
            p.latest = s;
        }
    }
    std::vector<PaperRead> out;
    for (auto& [key, read] : papers) {
        read.paper.seconds = readingSeconds(read.all, from, to);  // (on two computers at once: once)
        read.paper.notes = readingSeconds(read.notes, from, to);
        out.push_back(read.paper);
    }
    std::stable_sort(out.begin(), out.end(), [](const PaperRead& a, const PaperRead& b) { return a.seconds > b.seconds; });
    return out;
}

std::vector<ReadingStretch> readingStretches(const std::vector<ReadingSession>& sessions, int64_t gap)
{
    std::vector<ReadingStretch> out;
    std::map<std::string, size_t> last;  // of each device
    for (auto& s : sessions) {
        auto it = last.find(s.device);
        if (it != last.end()) {
            auto& before = out[it->second];
            if (before.session.library == s.library && before.session.attachment == s.attachment &&
                s.start - before.session.end <= gap) {
                before.seconds += s.seconds();
                before.session.end = std::max(before.session.end, s.end);
                before.session.title = s.title;
                ++before.sessions;
                continue;
            }
        }
        last[s.device] = out.size();
        out.push_back({s, s.seconds(), 1});
    }
    return out;
}

Json toJson(const ReadingSession& s)
{
    Json j{{"start", epochToIso(s.start)}, {"end", epochToIso(s.end)}, {"library", s.library},
           {"item", s.item},           {"attachment", s.attachment}, {"title", s.title}};
    if (s.note)
        j["type"] = "note";
    return j;
}

std::optional<ReadingSession> readingSessionFromJson(const Json& j)
{
    if (!j.is_object())
        return std::nullopt;
    ReadingSession s;
    s.start = isoToEpoch(jstr(j, "start"));
    s.end = isoToEpoch(jstr(j, "end"));
    s.library = jstr(j, "library");
    s.item = jstr(j, "item");
    s.attachment = jstr(j, "attachment");
    s.title = jstr(j, "title");
    s.note = jstr(j, "type") == "note";
    if (s.start <= 0 || s.end < s.start)
        return std::nullopt;
    return s;
}

void mergeReadingSession(std::vector<ReadingSession>& sessions, const ReadingSession& session)
{
    for (auto& s : sessions)
        if (s.continues(session)) {
            auto device = s.device;
            s = session;
            if (s.device.empty())
                s.device = device;
            return;
        }
    sessions.push_back(session);
}

void recordReadingSession(Library& lib, int64_t libraryId, const std::string& day, const std::string& deviceId,
                          const std::string& deviceName, const ReadingSession& session)
{
    auto key = readingLogKey(day, deviceId);
    auto record = lib.setting(libraryId, key);
    if (!record.is_object())
        record = Json::object();
    std::vector<ReadingSession> sessions;
    if (record.contains("sessions") && record["sessions"].is_array())
        for (auto& j : record["sessions"])
            if (auto s = readingSessionFromJson(j))
                sessions.push_back(*s);
    mergeReadingSession(sessions, session);
    std::stable_sort(sessions.begin(), sessions.end(),
                     [](const ReadingSession& a, const ReadingSession& b) { return a.start < b.start; });
    Json list = Json::array();
    for (auto& s : sessions)
        list.push_back(toJson(s));
    record["device"] = deviceName;
    record["sessions"] = std::move(list);
    lib.setSetting(libraryId, key, record);
}

std::vector<std::pair<std::string, std::vector<ReadingSession>>> readingByDay(Library& lib, int64_t libraryId,
                                                                              const std::string& firstDay, const std::string& lastDay)
{
    std::map<std::string, std::vector<ReadingSession>> days;
    // the names of a day's records are readingLog_<day>_<device>, and '~' comes after '_'
    for (auto& [key, record] : lib.settingsBetween(libraryId, kReadingLogPrefix + firstDay,
                                                   kReadingLogPrefix + lastDay + "~")) {
        if (!record.is_object() || !record.contains("sessions") || !record["sessions"].is_array())
            continue;
        auto device = jstr(record, "device");
        for (auto& j : record["sessions"])
            if (auto s = readingSessionFromJson(j)) {
                s->device = device;
                days[key.substr(std::char_traits<char>::length(kReadingLogPrefix), 8)].push_back(std::move(*s));
            }
    }
    for (auto& [day, sessions] : days)
        std::stable_sort(sessions.begin(), sessions.end(),
                         [](const ReadingSession& a, const ReadingSession& b) { return a.start < b.start; });
    return {days.begin(), days.end()};
}

std::vector<ReadingSession> readingSessions(Library& lib, int64_t libraryId, const std::string& firstDay,
                                            const std::string& lastDay)
{
    std::vector<ReadingSession> out;
    for (auto& [day, sessions] : readingByDay(lib, libraryId, firstDay, lastDay))
        out.insert(out.end(), sessions.begin(), sessions.end());
    std::stable_sort(out.begin(), out.end(),
                     [](const ReadingSession& a, const ReadingSession& b) { return a.start < b.start; });
    return out;
}

int64_t readingSeconds(const std::vector<ReadingSession>& sessions, int64_t from, int64_t to)
{
    std::vector<std::pair<int64_t, int64_t>> spans;
    for (auto& s : sessions) {
        auto a = std::max(s.start, from), b = std::min(s.end, to);
        if (b > a)
            spans.emplace_back(a, b);
    }
    std::sort(spans.begin(), spans.end());
    int64_t total = 0, reached = from;
    for (auto [a, b] : spans) {
        a = std::max(a, reached);
        if (b > a) {
            total += b - a;
            reached = b;
        }
    }
    return total;
}

} // namespace on
