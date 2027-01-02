#pragma once

#include <QColor>
#include <QDate>
#include <QString>

#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "core/reading_log.h"
#include "gui/colors.h"

// A day's reading as it is shown, on the desktop and on phones: what the time went to, in which
// hours, each paper or note in a colour of its own.
namespace on::gui {

// A paper with its notes, or a note under no item
struct ReadItem {
    ReadingSession latest;  // as it was read last
    QString title;          // as it is called in the library now, or as it was then
    bool note = false;
    int64_t seconds = 0;
    int64_t notes = 0;  // of these, in the paper's notes
    int sessions = 0;
    int colour = -1;    // of readingColors(); -1: together with the others
    qint64 libraryId = 0;  // what opens it: the PDF or note read last; 0, none: it is gone
    QString key;
    std::array<int64_t, 24> hours{};  // seconds in each, by the clock there
};

struct ReadingDay {
    QDate date;
    int64_t from = 0, to = 0;  // the day's bounds
    int64_t seconds = 0;       // (read on two devices at once: once)
    int64_t fullest = 0;       // the hour with the most, of all items
    std::vector<ReadItem> items;  // the most first
    std::vector<ReadingSession> sessions;
    std::vector<int> itemOf;  // the item each session is of
};

// Which colour an item was given: it keeps it as the day goes on, and on the days looked at after
using ReadingColorsGiven = std::map<std::pair<std::string, std::string>, int>;
ReadingDay readOn(QDate date, const std::vector<ReadingSession>& sessions, ReadingColorsGiven& given);

// Told apart also by those who see few colours, next to each other in this order; and that of
// all the others together
constexpr int kReadingColors = 6;
const std::array<QColor, kReadingColors>& readingColors(Theme theme);
QColor readingColor(int colour, Theme theme);

// What was read in a session: the note's title, or its paper's
QString readTitle(const ReadingSession& s);
// Where it is still in the library: (library, key); (0, "") if it is gone
std::pair<qint64, QString> readWhere(const ReadingSession& s);
// "12 min in notes", where a paper was read as well; else nothing
QString notesPart(const ReadItem& item);
// "45 %" of the items' time
QString sharePart(const ReadItem& item, const ReadingDay& day);

// "7:36 AM – 8:01 AM"; "… – now" as long as it goes on
QString readingSpan(int64_t start, int64_t end, bool now = false);
// The sessions as listed: looks away of a few minutes do not make another one
constexpr int64_t kSameStretch = 5 * 60;

} // namespace on::gui
