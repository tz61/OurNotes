#pragma once

#include <QWidget>

class QLabel;
class QSlider;

namespace on::gui {

// How loud PDFs are read aloud (Speaker::volume): moved, and it is heard at once; each of them goes
// with the others. As far as the voice that is chosen now gets
class VolumeSlider : public QWidget {
    Q_OBJECT
public:
    explicit VolumeSlider(QWidget* parent = nullptr);

private:
    void follow();

    QSlider* slider_;
    QLabel* said_;
};

} // namespace on::gui
