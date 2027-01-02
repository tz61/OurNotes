#pragma once

#include <QFrame>

class QMenu;
class QToolButton;

namespace on::gui {

class ReadAloud;

// Over the page while it is read aloud: a sentence back, pause, a sentence on, how fast, how loud, and the end.
class ReadAloudBar : public QFrame {
    Q_OBJECT
public:
    ReadAloudBar(ReadAloud* reader, QWidget* parent);

signals:
    void used();  // a button of it: before it does what it does

protected:
    void changeEvent(QEvent* e) override;

private:
    void follow();
    void tell(const QString& text);
    void fillSpeeds();

    ReadAloud* reader_;
    QToolButton* play_;
    QToolButton* speed_;
    QMenu* speeds_;
};

} // namespace on::gui
