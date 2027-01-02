#include "gui/volume_slider.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QSignalBlocker>
#include <QSlider>

#include <algorithm>
#include <cmath>

#include "gui/app_context.h"
#include "gui/speaker.h"

namespace on::gui {

namespace {
constexpr int kSteps = 20;  // from nothing to 1: one is 5%
}

VolumeSlider::VolumeSlider(QWidget* parent) : QWidget(parent), slider_(new QSlider(Qt::Horizontal, this)), said_(new QLabel(this))
{
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(0, 0, 0, 0);
    row->setSpacing(8);
    row->addWidget(slider_);
    row->addWidget(said_);
    slider_->setObjectName("volume");
    slider_->setFixedWidth(160);
    slider_->setPageStep(2);
    said_->setObjectName("volumeSaid");
    said_->setMinimumWidth(said_->fontMetrics().horizontalAdvance("300%") + 2);
    said_->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    follow();
    connect(slider_, &QSlider::valueChanged, this, [this](int at) { Speaker::setVolume(double(at) / kSteps, !slider_->isSliderDown()); });
    connect(slider_, &QSlider::sliderReleased, this, [] { Speaker::setVolume(Speaker::volume()); });
    connect(&AppContext::get(), &AppContext::readAloudVolumeChanged, this, &VolumeSlider::follow);
    connect(&AppContext::get(), &AppContext::googleVoicesChanged, this, &VolumeSlider::follow);
}

void VolumeSlider::follow()
{
    const double loudest = Speaker::loudest(), volume = std::min(Speaker::volume(), loudest);
    {
        const QSignalBlocker blocker(slider_);
        slider_->setRange((int)std::lround(Speaker::kSoftest * kSteps), (int)std::lround(loudest * kSteps));
        slider_->setValue((int)std::lround(volume * kSteps));
    }
    said_->setText(QString("%1%").arg(std::lround(volume * 100)));
    const auto tip = tr("How loud PDFs are read aloud, on this computer: to hear it over music, or under it.");
    setToolTip(loudest > 1 ? tip : tip + "\n" + tr("This computer's voice is at its loudest at 100%; Google's voices can be made louder than that."));
}

} // namespace on::gui
