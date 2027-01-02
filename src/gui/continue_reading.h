#pragma once

#include <QHash>
#include <QPixmap>
#include <QSet>
#include <QThreadPool>
#include <QTimer>
#include <QWidget>

#include <optional>
#include <vector>

#include "gui/recent_reading.h"

class QAbstractButton;
class QListWidget;

namespace on::gui {

// "Continue Reading" over the list of a whole library: what was read last, on every device
// (recent_reading.h), in a row of cards. A click opens one where it was left; the heading
// folds them away, which is kept.
class ContinueReading : public QWidget {
    Q_OBJECT
public:
    static constexpr const char* kList = "/reading/recent";  // what was read on this computer
    explicit ContinueReading(QWidget* parent = nullptr);
    ~ContinueReading() override;

    // Of which library; none: not wanted (a collection, a search). Hidden with nothing read, too.
    void showFor(std::optional<int64_t> libraryId);
    void refresh();
    const std::vector<RecentRead>& read() const { return read_; }
    // What the card of `row` says, but its title; its pages, if they are known by now
    QString about(int row) const;
    int pages(int row) const;
    QPixmap cover(int row, QSize size) const;  // null: none (yet)

signals:
    void openRequested(qint64 libraryId, const QString& key);
    void showRequested(qint64 libraryId, const QString& key);  // in the list

protected:
    void showEvent(QShowEvent* e) override;

private:
    void fold(bool folded);
    void place();  // shown or hidden, folded or not
    void wantCovers();
    std::optional<int64_t> library_;
    std::vector<RecentRead> read_;
    QAbstractButton* heading_;
    QListWidget* cards_;
    QTimer later_;
    bool folded_ = false;
    // the covers, by their names; drawn on a thread of its own
    QHash<QString, QImage> covers_;
    QSet<QString> asked_;
    mutable QHash<QString, QPixmap> cut_;  // as they are shown
    std::vector<QString> names_;           // of read_'s
    QThreadPool pool_;
};

} // namespace on::gui
