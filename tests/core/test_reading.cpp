#include <doctest.h>

#include "core/library.h"
#include "core/reading_log.h"
#include "test_helpers.h"

using namespace on;

namespace {

ReadingSession session(int64_t start, int64_t end, const std::string& attachment = "ATTACH01")
{
    ReadingSession s;
    s.start = start;
    s.end = end;
    s.library = "LIB";
    s.attachment = attachment;
    s.item = "PARENT01";
    s.title = "A Paper";
    return s;
}

} // namespace

TEST_CASE("reading log: kept in the user's own library, never a group's")
{
    TempDir tmp;
    Library lib(tmp.path);
    auto group = lib.createLibrary("Shared", "group");
    CHECK_FALSE(readingLogLibrary(lib));  // (only a group's)
    auto own = lib.createLibrary("Mine", "user");
    REQUIRE(readingLogLibrary(lib));
    CHECK(*readingLogLibrary(lib) == own);
    CHECK(group != own);
    CHECK(readingLogKey("20261107", "DEVICE01") == "readingLog_20261107_DEVICE01");
}

TEST_CASE("reading log: a day's record of a computer, a session gone on written in place of itself")
{
    TempDir tmp;
    Library lib(tmp.path);
    auto id = lib.defaultLibrary();
    auto t = isoToEpoch("2026-11-07T09:00:00Z");
    recordReadingSession(lib, id, "20261107", "DEVICE01", "desk", session(t + 3600, t + 3700, "LATER001"));
    recordReadingSession(lib, id, "20261107", "DEVICE01", "desk", session(t, t + 300));
    recordReadingSession(lib, id, "20261107", "DEVICE01", "desk", session(t, t + 900));  // the same, longer

    auto record = lib.setting(id, "readingLog_20261107_DEVICE01");
    CHECK(record["device"] == "desk");
    REQUIRE(record["sessions"].size() == 2);
    CHECK(record["sessions"][0] == Json{{"start", "2026-11-07T09:00:00Z"}, {"end", "2026-11-07T09:15:00Z"},
                                        {"library", "LIB"},  {"item", "PARENT01"},
                                        {"attachment", "ATTACH01"}, {"title", "A Paper"}});
    CHECK(record["sessions"][1]["attachment"] == "LATER001");
    // a synced setting, sent at the next sync
    bool dirty = false;
    for (auto& o : lib.dirtyObjects(id))
        dirty = dirty || (o.type == "setting" && o.key == "readingLog_20261107_DEVICE01");
    CHECK(dirty);
}

TEST_CASE("reading log: every computer's sessions of some days; a time read on two at once counts once")
{
    TempDir tmp;
    Library lib(tmp.path);
    auto id = lib.defaultLibrary();
    auto t = isoToEpoch("2026-11-07T09:00:00Z");
    recordReadingSession(lib, id, "20261106", "DEVICE01", "desk", session(t - 86400, t - 86400 + 600));
    recordReadingSession(lib, id, "20261107", "DEVICE01", "desk", session(t, t + 600));
    recordReadingSession(lib, id, "20261107", "DEVICE02", "laptop", session(t + 300, t + 1200, "OTHER001"));
    recordReadingSession(lib, id, "20261108", "DEVICE01", "desk", session(t + 86400, t + 86400 + 60));
    lib.setSetting(id, "readingLogs", Json{{"sessions", Json::array({toJson(session(t, t + 5))})}});  // (not one)

    auto day = readingSessions(lib, id, "20261107", "20261107");
    REQUIRE(day.size() == 2);
    CHECK(day[0].device == "desk");
    CHECK(day[0].seconds() == 600);
    CHECK(day[1].device == "laptop");
    CHECK(day[1].attachment == "OTHER001");
    CHECK(readingSeconds(day, t, t + 86400) == 1200);  // 09:00 to 09:20, the overlap once
    CHECK(readingSeconds(day, t + 900, t + 86400) == 300);  // (cut where asked)
    CHECK(readingSessions(lib, id, "20261106", "20261108").size() == 4);
    CHECK(readingSessions(lib, id, "20261109", "20261130").empty());

    // the session going on, with those written
    auto merged = day;
    mergeReadingSession(merged, session(t, t + 700));
    CHECK(merged.size() == 2);
    CHECK(merged[0].seconds() == 700);
    CHECK(merged[0].device == "desk");
    mergeReadingSession(merged, session(t + 5000, t + 5060));
    CHECK(merged.size() == 3);

    // a note's: said so in the record, a PDF's not
    auto note = session(t, t + 60, "NOTE0001");
    note.note = true;
    CHECK(toJson(note)["type"] == "note");
    CHECK(readingSessionFromJson(toJson(note))->note);
    CHECK_FALSE(toJson(session(t, t + 60)).contains("type"));
    CHECK_FALSE(readingSessionFromJson(toJson(session(t, t + 60)))->note);

    // what is no session is passed over
    CHECK_FALSE(readingSessionFromJson(Json{{"start", "2026-11-07T09:00:00Z"}, {"end", "2026-11-07T08:00:00Z"}}));
    CHECK_FALSE(readingSessionFromJson(Json::array()));
}

TEST_CASE("reading log: a paper's notes are the paper's; sessions with a short look away between them are one")
{
    auto t = isoToEpoch("2026-11-07T09:00:00Z");
    auto on = [](ReadingSession s, const char* device, const char* item = "PARENT01", bool note = false) {
        s.device = device;
        s.item = item;
        s.note = note;
        return s;
    };
    std::vector<ReadingSession> all{
        on(session(t, t + 100), "desk"),
        on(session(t + 160, t + 260), "desk"),                             // a minute later: the same
        on(session(t + 200, t + 500, "OTHER001"), "phone", "PARENT02"),    // elsewhere meanwhile
        on(session(t + 300, t + 400), "desk"),                             // still the same
        on(session(t + 410, t + 450, "NOTE0001"), "desk", "PARENT01", true),
        on(session(t + 460, t + 470), "desk"),                             // after the note: another
        on(session(t + 2000, t + 2100), "desk"),                           // long after: another
    };
    auto stretches = readingStretches(all, 300);
    REQUIRE(stretches.size() == 5);
    CHECK(stretches[0].session.start == t);
    CHECK(stretches[0].session.end == t + 400);
    CHECK(stretches[0].seconds == 300);  // (the time read, not that away)
    CHECK(stretches[0].sessions == 3);
    CHECK(stretches[1].session.device == "phone");
    CHECK(stretches[2].session.note);
    CHECK(stretches[4].seconds == 100);

    auto papers = papersRead(all, t, t + 1000);
    REQUIRE(papers.size() == 2);
    CHECK(papers[0].seconds == 350);
    CHECK(papers[0].notes == 40);
    CHECK(papers[0].sessions == 5);  // (the one long after is not in that time)
    CHECK(papers[1].seconds == 300);
    CHECK(papers[1].notes == 0);
}

TEST_CASE("reading log: a paper open on two computers at once has its time once, and its notes theirs")
{
    const int64_t t = 1'800'000'000;
    auto at = [&](int64_t from, int64_t to, const char* attachment, const char* item, bool note, const char* device) {
        ReadingSession s;
        s.start = t + from;
        s.end = t + to;
        s.library = "LIB1";
        s.attachment = attachment;
        s.item = item;
        s.note = note;
        s.device = device;
        return s;
    };
    // the PDF on one, its note on the other for a part of it, and another paper there after
    auto papers = papersRead({at(0, 600, "PDF1", "ITEM1", false, "desk"), at(300, 700, "NOTE1", "ITEM1", true, "laptop"),
                              at(400, 500, "NOTE1", "ITEM1", true, "desk"), at(650, 900, "PDF2", "ITEM2", false, "desk")},
                             t, t + 3600);
    REQUIRE(papers.size() == 2);
    CHECK(papers[0].seconds == 700);
    CHECK(papers[0].notes == 400);
    CHECK(papers[0].sessions == 3);
    CHECK(papers[0].last == t + 700);
    CHECK(papers[1].seconds == 250);
    CHECK(papers[1].notes == 0);
}
