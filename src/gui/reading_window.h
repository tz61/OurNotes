#pragma once

#include <QDate>
#include <QDialog>
#include <QTimer>
#include <QToolButton>

#include <vector>

#include "core/reading_log.h"
#include "gui/reading_day.h"

class QLabel;
class QListWidget;
class QTreeWidget;

namespace on::gui {

class DaysChart;
class HoursChart;
class ReadingTimer;

// Today's reading time at the right of the status bar, dimmed while not counting; a click
// shows the Reading Time window.
class ReadingStatusButton : public QToolButton {
    Q_OBJECT
public:
    ReadingStatusButton(ReadingTimer* timer, QWidget* parent = nullptr);
    void refresh();

private:
    ReadingTimer* timer_;
    QTimer later_;   // after a sync brought another computer's
    QTimer minute_;  // a new day, while not reading
};

// The reading time of the last days, a bar for each, and what the time of the day picked went
// to: in which hours, each paper and note in its colour; how long each; its sessions. And what
// was read most.
class ReadingWindow : public QDialog {
    Q_OBJECT
public:
    ReadingWindow(ReadingTimer* timer, QWidget* parent = nullptr);
    void reload();
    void selectDay(QDate day);
    QDate selectedDay() const { return selected_; }
    static constexpr int kDays = 14;       // bars
    static constexpr int kPaperDays = 30;  // the papers read most, of these days

signals:
    void openRequested(qint64 libraryId, const QString& key);

protected:
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    void showDay();
    void light(int item);  // its marks in the day's chart, the others' pale; -1: all

    ReadingTimer* timer_;
    QDate selected_;
    std::vector<ReadingSession> sessions_;  // the last kPaperDays days'
    ReadingColorsGiven colours_;
    QLabel* today_;
    QLabel* week_;
    QLabel* month_;
    DaysChart* days_;
    QLabel* dayTitle_;
    QLabel* dayTime_;
    HoursChart* hours_;
    QListWidget* items_;
    QTreeWidget* list_;
    QTreeWidget* papers_;
    QTimer later_;
};

} // namespace on::gui
