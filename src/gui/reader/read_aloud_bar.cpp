#include "gui/reader/read_aloud_bar.h"

#include <QActionGroup>
#include <QEvent>
#include <QHBoxLayout>
#include <QMenu>
#include <QToolButton>
#include <QToolTip>
#include <QWidgetAction>

#include <algorithm>
#include <cmath>

#include "gui/icons.h"
#include "gui/read_aloud.h"
#include "gui/volume_slider.h"

namespace on::gui {

ReadAloudBar::ReadAloudBar(ReadAloud* reader, QWidget* parent) : QFrame(parent), reader_(reader)
{
    setObjectName("readAloudBar");
    setFrameShape(QFrame::StyledPanel);
    setAutoFillBackground(true);
    setBackgroundRole(QPalette::Base);
    setCursor(Qt::ArrowCursor);
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(6, 4, 6, 4);
    row->setSpacing(4);
    auto button = [&](const char* name, const char* picture, const QString& tip) {
        auto* b = new QToolButton(this);
        b->setObjectName(name);
        if (*picture)
            b->setIcon(icon(picture));
        b->setIconSize(QSize(18, 18));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);  // (the page keeps the keys)
        row->addWidget(b);
        return b;
    };
    connect(button("readAloudBack", "sentence-back", tr("This sentence again, or the one before")), &QToolButton::clicked, this, [this] {
        emit used();
        reader_->step(-1);
    });
    play_ = button("readAloudPlay", "pause", {});
    connect(play_, &QToolButton::clicked, this, [this] {
        emit used();
        reader_->toggle();
    });
    connect(button("readAloudOn", "sentence-on", tr("The next sentence")), &QToolButton::clicked, this, [this] {
        emit used();
        reader_->step(1);
    });
    speed_ = button("readAloudSpeed", "", tr("How fast it is read"));
    speed_->setPopupMode(QToolButton::InstantPopup);
    speeds_ = new QMenu(speed_);
    speed_->setMenu(speeds_);
    connect(speeds_, &QMenu::aboutToShow, this, &ReadAloudBar::fillSpeeds);
    auto* volume = button("readAloudVolume", "read-aloud", tr("How loud it is read"));
    volume->setPopupMode(QToolButton::InstantPopup);
    auto* louder = new QMenu(volume);
    auto* slider = new QWidgetAction(louder);
    auto* within = new VolumeSlider(louder);
    within->layout()->setContentsMargins(12, 8, 12, 8);
    slider->setDefaultWidget(within);
    louder->addAction(slider);
    volume->setMenu(louder);
    connect(button("readAloudEnd", "close", tr("Stop reading aloud (Esc)")), &QToolButton::clicked, reader_, &ReadAloud::stop);
    connect(reader_, &ReadAloud::stateChanged, this, &ReadAloudBar::follow);
    connect(reader_, &ReadAloud::speedChanged, this, &ReadAloudBar::follow);
    connect(reader_, &ReadAloud::switched, this, &ReadAloudBar::tell);
    fillSpeeds();
    follow();
    hide();
}

void ReadAloudBar::changeEvent(QEvent* e)
{
    QFrame::changeEvent(e);
    if (e->type() == QEvent::FontChange || e->type() == QEvent::StyleChange)
        follow();
}

// A word over the bar, which goes by itself: that another voice reads, and why
void ReadAloudBar::tell(const QString& text)
{
    QToolTip::showText(mapToGlobal(QPoint(0, -height() - 12)), text, this, {}, 7000);
}

void ReadAloudBar::follow()
{
    const bool reads = reader_->state() == ReadAloud::Reading;
    play_->setIcon(icon(reader_->isGettingReady() ? "waiting" : reads ? "pause" : "play"));
    play_->setToolTip(reader_->isGettingReady() ? tr("The voice is getting ready…") : reads ? tr("Pause (Space)") : tr("Go on (Space)"));
    speed_->setText(ReadAloud::speedName(reader_->speed()));
    adjustSize();
}

void ReadAloudBar::fillSpeeds()
{
    speeds_->clear();
    auto* group = new QActionGroup(speeds_);
    const double now = reader_->speed();
    auto all = ReadAloud::speeds();
    if (std::none_of(all.begin(), all.end(), [&](double s) { return std::fabs(s - now) < 0.005; })) {  // (set by hand)
        all.push_back(now);
        std::sort(all.begin(), all.end());
    }
    for (double s : all) {
        auto* a = group->addAction(ReadAloud::speedName(s));
        a->setData(s);
        a->setCheckable(true);
        a->setChecked(std::fabs(s - now) < 0.005);
        connect(a, &QAction::triggered, this, [this, s] { reader_->setSpeed(s); });
    }
    speeds_->addActions(group->actions());
    speeds_->addSeparator();
    auto* own = speeds_->addAction(tr("For This PDF Only"));
    own->setObjectName("readAloudOwnSpeed");
    own->setCheckable(true);
    own->setChecked(reader_->ownSpeed().has_value());
    own->setToolTip(tr("Off: the speed is that of all PDFs, also in Preferences."));
    connect(own, &QAction::toggled, this, [this](bool on) {
        reader_->setOwnSpeed(on ? std::optional<double>(reader_->speed()) : std::nullopt);
    });
}

} // namespace on::gui
