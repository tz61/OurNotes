#pragma once

#include <QDialog>

#include "core/config.h"

class QLabel;
class QLineEdit;
class QPushButton;
class QTimer;

namespace on::gui {

struct SignInCode;

// Makes a window as high as its texts need at its width, now that they have changed. (Qt does that
// for lines that wrap only as a window opens.)
void fitHeight(QWidget* window);

// A code that signs one more device in to a server, as the user signed in here: a QR code for a
// phone's camera, and its link for a computer.
class SignInCodeDialog : public QDialog {
    Q_OBJECT
public:
    explicit SignInCodeDialog(const SyncTarget& target, QWidget* parent = nullptr);

private:
    void make();
    void take(const SignInCode& code);
    void tick();

    SyncTarget target_;
    QLabel* picture_;
    QLabel* about_;
    QLabel* left_;
    QLineEdit* link_;
    QPushButton* copy_;
    QPushButton* again_;
    QTimer* clock_;
    qint64 until_ = 0;  // ms since the epoch
};

// The key of Google Cloud that a server has for all devices signed in to it: whether there is one,
// what was used with it, and another in its place. The key itself is never shown.
class GoogleKeyDialog : public QDialog {
    Q_OBJECT
public:
    explicit GoogleKeyDialog(const SyncTarget& target, QWidget* parent = nullptr);

private:
    void look();
    void set();
    void remove();
    void waits(bool on);

    SyncTarget target_;
    QLabel* state_;
    QLabel* used_;
    QLabel* said_;
    QLineEdit* key_;
    QPushButton* set_;
    QPushButton* remove_;
};

} // namespace on::gui
