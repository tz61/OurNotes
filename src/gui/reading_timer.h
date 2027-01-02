#pragma once

#include <QDate>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <optional>
#include <vector>

#include "core/reading_log.h"

namespace on::gui {

// Counts the time PDFs and notes are read, or written: while the app is in front with a PDF's
// or a note's tab shown (or a note written in beside the library), from the first input (the
// mouse, the keyboard, a touch) on. A page takes its time: so many minutes without input count as
// well (Preferences, 3 at first), and what is beyond them does not, until the next input. A PDF
// read aloud is being read, without any. Leaving it (another tab, another window or program, the
// window minimized) ends the session there and then. Sessions are written to the reading log
// (core/reading_log.h) when they end, and every few minutes while they go on.
class ReadingTimer : public QObject {
    Q_OBJECT
public:
    struct Target {
        int64_t libraryId = 0;
        QString attachmentKey;  // the PDF's, or the note's
        QString title;          // (empty: as the library has it)
        bool operator==(const Target& o) const { return libraryId == o.libraryId && attachmentKey == o.attachmentKey; }
    };

    explicit ReadingTimer(QObject* parent = nullptr);
    ~ReadingTimer() override;

    // What is being read now: none unless the app is in front with a PDF or a note shown.
    std::function<std::optional<Target>()> target;
    // Whether that is read aloud just now: as good as an input.
    std::function<bool()> listening;
    // Milliseconds since the epoch (the wall clock: the computer's sleep is time going by).
    std::function<int64_t()> clock;

    void activity();  // an input; or the PDF shown, the app brought to the front, left
    void check();     // what may have ended meanwhile (no input for a while); every kCheckEveryMs by itself
    void stop();      // the app quits: the session ends
    bool reading() const { return current_.has_value(); }
    // The session going on, up to now; none when not reading.
    std::optional<ReadingSession> session() const;

    // Every computer's sessions of the days from `first` to `last` (both counted), the
    // session going on with them.
    std::vector<ReadingSession> sessions(QDate first, QDate last) const;
    int64_t secondsOn(QDate day) const;  // read that day here (local time), on every computer

    static void setDeviceName(const QString& name);  // in the log, for the computer's own (a phone's: "localhost")
    static bool enabled();
    static int idleMinutes();  // without input, that count: the same on every device (core/reading_log.h)
    static void setIdleMinutes(int minutes);
    static int idleSeconds() { return idleMinutes() * 60; }
    static constexpr int kIdleMinutes = 3;  // unless set
    static constexpr int kShortestSeconds = 5;  // a session shorter is not kept (a tab passed through)
    static constexpr int kSaveEveryMs = 5 * 60 * 1000;
    static constexpr int kCheckEveryMs = 10 * 1000;
    static constexpr int kAsleepMs = 60 * 1000;  // not checked for so long: the computer slept, which is no reading

signals:
    void changed();  // a session started, ended, was written, or went on a while

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    struct Current {
        Target target;
        ReadingSession session;
        int64_t last = 0;     // ms of the last input
        int64_t seen = 0;     // ms it was last checked
        int64_t savedAt = 0;  // ms it was last written, 0 before
    };
    void evaluate(int64_t now, bool input);
    void end(int64_t at);
    int64_t countedTo(int64_t now) const;  // of the session going on
    void save(const ReadingSession& s);

    std::optional<Current> current_;
    QTimer tick_;
};

// The local date of a moment as the reading log names days: YYYYMMDD.
std::string readingDay(QDate date);
// "1 h 23 min", "23 min"
QString readingDuration(int64_t seconds);

} // namespace on::gui
