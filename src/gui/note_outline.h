#pragma once

#include <QListWidget>
#include <QTimer>

#include <vector>

#include "gui/note_marks.h"

class QTextEdit;

namespace on::gui {

// The headings of the note in `edit`, beside it: a click goes to one, and the one that is read
// is marked.
class NoteOutline : public QListWidget {
    Q_OBJECT
public:
    NoteOutline(QTextEdit* edit, QWidget* parent = nullptr);
    const std::vector<NoteHeading>& headings() const { return headings_; }
    void go(int index);
    void look();  // for the headings now, not a moment after the note changed
    QSize sizeHint() const override;

signals:
    void headingsChanged();

private:
    void follow();  // where the note is
    QTextEdit* edit_;
    std::vector<NoteHeading> headings_;
    QTimer later_;
};

} // namespace on::gui
