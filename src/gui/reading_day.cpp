#include "gui/reading_day.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLocale>

#include <algorithm>
#include <cmath>
#include <set>

#include "core/library.h"
#include "core/util.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/reading_timer.h"

namespace on::gui {

namespace {

QString tr(const char* text) { return QCoreApplication::translate("Reading", text); }

// An item's title as a list has it: a note's first line, a PDF's file name without any other
QString titleOf(const Json& item)
{
    if (jstr(item, "itemType") == "note")
        return qs(noteTitle(jstr(item, "note")));
    auto title = jqs(item, "title");
    return title.isEmpty() ? jqs(item, "filename") : title;
}

QString titleIn(const ReadingSession& s, const std::string& key)
{
    auto& lib = AppContext::get().library();
    if (auto info = lib.libraryByUid(s.library))
        if (auto item = lib.item(info->id, key))
            return titleOf(*item);
    return {};
}

QString asItWas(const ReadingSession& s) { return s.title.empty() ? tr("(unknown)") : qs(s.title); }

void giveColours(std::vector<ReadItem>& items, ReadingColorsGiven& given)
{
    const auto shown = std::min<size_t>(items.size(), kReadingColors);
    std::set<int> taken;
    auto of = [](const ReadItem& i) { return std::pair(i.latest.library, i.latest.item); };
    for (size_t i = 0; i < shown; ++i)
        if (auto it = given.find(of(items[i])); it != given.end() && taken.insert(it->second).second)
            items[i].colour = it->second;
    for (size_t i = 0; i < shown; ++i) {
        if (items[i].colour >= 0)
            continue;
        int free = 0;
        while (taken.count(free))
            ++free;
        taken.insert(free);
        given[of(items[i])] = items[i].colour = free;
    }
}

} // namespace

QString readTitle(const ReadingSession& s)
{
    auto title = titleIn(s, s.note ? s.attachment : s.item);
    if (title.isEmpty())
        title = titleIn(s, s.attachment);
    return title.isEmpty() ? asItWas(s) : title;
}

std::pair<qint64, QString> readWhere(const ReadingSession& s)
{
    auto& lib = AppContext::get().library();
    auto info = lib.libraryByUid(s.library);
    return info && lib.item(info->id, s.attachment) ? std::pair((qint64)info->id, qs(s.attachment)) : std::pair(qint64(0), QString());
}

ReadingDay readOn(QDate date, const std::vector<ReadingSession>& sessions, ReadingColorsGiven& given)
{
    ReadingDay day;
    day.date = date;
    day.from = date.startOfDay().toSecsSinceEpoch();
    day.to = date.addDays(1).startOfDay().toSecsSinceEpoch();
    for (auto& s : sessions)
        if (s.end > day.from && s.start < day.to)
            day.sessions.push_back(s);
    day.seconds = readingSeconds(day.sessions, day.from, day.to);

    std::array<int64_t, 25> hours{};
    for (int h = 0; h < 24; ++h)
        hours[h] = QDateTime(date, QTime(h, 0)).toSecsSinceEpoch();
    hours[24] = day.to;
    std::map<std::pair<std::string, std::string>, int> at;
    for (auto& p : papersRead(day.sessions, day.from, day.to)) {
        ReadItem item;
        item.latest = p.latest;
        item.seconds = p.seconds;
        item.notes = p.notes;
        item.sessions = p.sessions;
        item.note = p.latest.note && p.latest.item == p.latest.attachment;
        item.title = titleIn(p.latest, p.latest.item);
        if (item.title.isEmpty())
            item.title = asItWas(p.latest);
        std::tie(item.libraryId, item.key) = readWhere(p.latest);
        at[{p.latest.library, p.latest.item}] = (int)day.items.size();
        day.items.push_back(std::move(item));
    }
    giveColours(day.items, given);
    for (auto& s : day.sessions) {
        auto it = at.find({s.library, s.item});  // (none: begun and ended at the same second)
        day.itemOf.push_back(it == at.end() ? -1 : it->second);
        if (it == at.end())
            continue;
        auto& item = day.items[it->second];
        for (int h = 0; h < 24; ++h)
            item.hours[h] += std::max<int64_t>(0, std::min(s.end, hours[h + 1]) - std::max(s.start, hours[h]));
    }
    for (int h = 0; h < 24; ++h) {
        int64_t sum = 0;
        for (auto& i : day.items)
            sum += i.hours[h];
        day.fullest = std::max(day.fullest, sum);
    }
    return day;
}

const std::array<QColor, kReadingColors>& readingColors(Theme theme)
{
    static const std::array<QColor, kReadingColors> light{QColor("#257de0"), QColor("#f47230"), QColor("#00b894"),
                                                          QColor("#f2a600"), QColor("#ee7fac"), QColor("#6a4ce2")};
    static const std::array<QColor, kReadingColors> dark{QColor("#338ced"), QColor("#e76624"), QColor("#00a888"),
                                                         QColor("#d28e05"), QColor("#e24d8b"), QColor("#9887ef")};
    return themeColors(theme).dark ? dark : light;
}

QColor readingColor(int colour, Theme theme)
{
    if (colour >= 0 && colour < kReadingColors)
        return readingColors(theme)[colour];
    return themeColors(theme).faint;
}

QString notesPart(const ReadItem& item)
{
    return item.notes > 0 && item.notes < item.seconds ? tr("%1 in notes").arg(readingDuration(item.notes)) : QString();
}

QString sharePart(const ReadItem& item, const ReadingDay& day)
{
    int64_t all = 0;
    for (auto& i : day.items)
        all += i.seconds;
    if (!all)
        return {};
    const auto share = std::lround(100.0 * item.seconds / all);
    return share < 1 ? tr("<1%") : tr("%1%").arg(share);
}

QString readingSpan(int64_t start, int64_t end, bool now)
{
    auto clock = [](int64_t seconds) {
        return QLocale().toString(QDateTime::fromSecsSinceEpoch(seconds).time(), QLocale::ShortFormat);
    };
    const auto from = clock(start), to = now ? tr("now") : clock(end);
    return from == to ? from : from + QString::fromUtf8(" \u2013 ") + to;
}

} // namespace on::gui
