#include "gui/reading_window.h"

#include <QApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QHelpEvent>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QToolTip>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>
#include <set>

#include "core/library.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/even_rows.h"
#include "gui/icons.h"
#include "gui/reading_timer.h"
#include "gui/theme.h"

namespace on::gui {

namespace {

int64_t startOf(QDate day) { return day.startOfDay().toSecsSinceEpoch(); }

QColor dimmed(QColor c, double alpha)
{
    c.setAlphaF(alpha * c.alphaF());
    return c;
}

enum { LibraryRole = Qt::UserRole + 1, KeyRole, TimeRole, AboutRole, PartRole, ColourRole };

QIcon kindIcon(bool note) { return icon(note ? "type-note" : "type-pdf"); }

// How reading is counted, for the pause set.
QString howCounted()
{
    int minutes = ReadingTimer::idleSeconds() / 60;
    return QObject::tr("Reading counts while a PDF or a note is shown in OurNotes, in front, until %1 pass without mouse "
                       "or keyboard input; the time after the last input is not counted.")
        .arg(minutes == 1 ? QObject::tr("a minute") : QObject::tr("%1 minutes").arg(minutes));
}

// What belongs together, on a card
class Card : public QWidget {
public:
    using QWidget::QWidget;

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.setPen(QPen(colors().line, 1));
        p.setBrush(colors().surface);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 10, 10);
    }
};

QLabel* words(const char* name, QWidget* parent, bool soft = false, double size = 1, bool bold = false)
{
    auto* l = new QLabel(parent);
    l->setObjectName(name);
    l->setTextFormat(Qt::PlainText);
    auto f = l->font();
    if (f.pointSizeF() > 0)
        f.setPointSizeF(f.pointSizeF() * size);
    f.setBold(bold);
    l->setFont(f);
    if (soft)
        l->setForegroundRole(QPalette::PlaceholderText);
    return l;
}

// A column with a round top, standing on the line below it
void drawColumn(QPainter& p, const QRectF& r, const QColor& colour, bool top = true)
{
    const double radius = top ? std::min({4.0, r.width() / 2, r.height()}) : 0;
    QPainterPath path;
    path.moveTo(r.bottomLeft());
    path.lineTo(r.left(), r.top() + radius);
    path.quadTo(r.topLeft(), {r.left() + radius, r.top()});
    path.lineTo(r.right() - radius, r.top());
    path.quadTo(r.topRight(), {r.right(), r.top() + radius});
    path.lineTo(r.bottomRight());
    path.closeSubpath();
    p.fillPath(path, colour);
}

} // namespace

// --- the days' bars ----------------------------------------------------------------------------

class DaysChart : public QWidget {
public:
    using QWidget::QWidget;
    std::vector<std::pair<QDate, int64_t>> days;  // oldest first
    QDate selected;
    std::function<void(QDate)> picked;

    QSize sizeHint() const override
    {
        int h = fontMetrics().height();
        return {h * 26, h * 7};
    }
    QSize minimumSizeHint() const override { return {fontMetrics().height() * 16, fontMetrics().height() * 6}; }

protected:
    QRectF column(int i, const QRectF& area) const
    {
        double w = area.width() / std::max<size_t>(days.size(), 1);
        return {area.left() + i * w, area.top(), w, area.height()};
    }
    QRectF area() const
    {
        int h = fontMetrics().height();
        return QRectF(rect()).adjusted(0, h, 0, -h - 6);
    }
    int dayAt(QPointF p) const
    {
        auto a = area();
        for (int i = 0; i < (int)days.size(); ++i)
            if (p.x() >= column(i, a).left() && p.x() < column(i, a).right())
                return i;
        return -1;
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        auto a = area();
        int64_t most = 3600;
        for (auto& [day, seconds] : days)
            most = std::max(most, seconds);
        int64_t hours = (most + 3599) / 3600;
        auto& c = colors();
        // the scale: a line at the top, at so many hours
        p.setPen(QPen(c.line, 1));
        p.drawLine(QPointF(a.left(), a.top() + 0.5), QPointF(a.right(), a.top() + 0.5));
        p.setPen(c.faint);
        p.drawText(QRectF(a.left(), 0, a.width(), a.top()), Qt::AlignRight | Qt::AlignVCenter, tr("%1 h").arg(hours));
        auto today = QDate::currentDate();
        for (int i = 0; i < (int)days.size(); ++i) {
            auto [day, seconds] = days[i];
            auto place = column(i, a);
            const bool on = day == selected;
            double barWidth = std::clamp(place.width() * 0.6, 3.0, 24.0);
            double h = std::max(2.0, a.height() * seconds / double(hours * 3600));
            if (seconds > 0)
                drawColumn(p, {place.center().x() - barWidth / 2, a.bottom() - h, barWidth, h}, on ? c.accent : dimmed(c.accent, 0.42));
            else
                p.fillRect(QRectF(place.center().x() - barWidth / 2, a.bottom() - 1, barWidth, 1), c.border);
            QFont f = font();
            f.setBold(on);
            p.setFont(f);
            const QRectF number(place.left(), a.bottom() + 4, place.width(), height() - a.bottom() - 4);
            p.setPen(on ? c.accent : day == today ? c.ink : c.soft);
            p.drawText(number, Qt::AlignCenter, QString::number(day.day()));
        }
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        int i = dayAt(e->position());
        if (i >= 0 && picked)
            picked(days[i].first);
    }
    bool event(QEvent* e) override
    {
        if (e->type() == QEvent::ToolTip) {
            auto* help = static_cast<QHelpEvent*>(e);
            int i = dayAt(help->pos());
            if (i >= 0)
                QToolTip::showText(help->globalPos(),
                                   QLocale().toString(days[i].first, QLocale::LongFormat) + "\n" +
                                       readingDuration(days[i].second),
                                   this);
            else
                QToolTip::hideText();
            return true;
        }
        return QWidget::event(e);
    }
};

// --- a day's hours -----------------------------------------------------------------------------

// A column for each hour, of what was read in it, and under them, on a line through the day,
// when exactly
class HoursChart : public QWidget {
public:
    using QWidget::QWidget;
    ReadingDay day;
    int lit = -1;

    QSize sizeHint() const override
    {
        int h = fontMetrics().height();
        return {h * 30, h * 9};
    }
    QSize minimumSizeHint() const override { return {fontMetrics().height() * 20, fontMetrics().height() * 8}; }

protected:
    static constexpr int kStrip = 8;  // the line through the day
    double left() const { return fontMetrics().horizontalAdvance(tr("%1 min").arg(60)) + 10; }
    QRectF columns() const
    {
        int h = fontMetrics().height();
        return QRectF(rect()).adjusted(left(), h / 2.0, 0, -(h + 4.0 + kStrip + 8));
    }
    QRectF strip() const
    {
        auto a = columns();
        return {a.left(), a.bottom() + 6, a.width(), kStrip};
    }
    double full() const { return std::max<int64_t>(3600, day.fullest); }
    QColor colourOf(int item) const
    {
        auto c = readingColor(item < 0 ? -1 : day.items[item].colour, currentTheme());
        return lit < 0 || lit == item ? c : dimmed(c, 0.2);
    }
    QRectF block(const ReadingSession& s) const
    {
        auto t = strip();
        const double length = double(day.to - day.from);
        const double a = double(std::max(s.start, day.from) - day.from) / length, b = double(std::min(s.end, day.to) - day.from) / length;
        return {t.left() + a * t.width(), t.top(), std::max(1.5, (b - a) * t.width()), t.height()};
    }
    int hourAt(QPointF p) const
    {
        auto a = columns();
        if (p.x() < a.left() || p.x() >= a.right() || p.y() > a.bottom() + 3)
            return -1;
        return std::clamp(int((p.x() - a.left()) / a.width() * 24), 0, 23);
    }
    static QString hourName(int hour)
    {
        const bool half = QLocale().timeFormat(QLocale::ShortFormat).contains('a', Qt::CaseInsensitive);
        return QLocale().toString(QTime(hour % 24, 0), half ? "h AP" : "HH:mm");
    }

    void paintEvent(QPaintEvent*) override
    {
        if (!day.date.isValid())
            return;
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        auto& c = colors();
        const auto a = columns(), t = strip();
        const int line = fontMetrics().height();
        for (int minutes : {30, 60}) {
            const double y = std::round(a.bottom() - a.height() * minutes * 60 / full()) + 0.5;
            p.setPen(QPen(c.line, 1));
            p.drawLine(QPointF(a.left(), y), QPointF(a.right(), y));
            p.setPen(c.faint);
            p.drawText(QRectF(0, y - line / 2.0, a.left() - 8, line), Qt::AlignRight | Qt::AlignVCenter, tr("%1 min").arg(minutes));
        }
        const double slot = a.width() / 24, width = std::clamp(slot * 0.66, 3.0, 24.0);
        for (int hour = 0; hour < 24; ++hour) {
            const double x = a.left() + (hour + 0.5) * slot - width / 2;
            struct Part {
                double height;
                int item;
            };
            std::vector<Part> parts;
            for (int i = 0; i < (int)day.items.size(); ++i)
                if (auto s = day.items[i].hours[hour])
                    parts.push_back({a.height() * s / full(), i});
            double y = a.bottom();
            for (size_t i = 0; i < parts.size(); ++i) {
                const bool top = i + 1 == parts.size();
                // (a gap to the next, but for the slightest and between the others, which are as one)
                const bool same = !top && day.items[parts[i].item].colour < 0 && day.items[parts[i + 1].item].colour < 0;
                const double gap = top || same || parts[i].height < 4 ? 0 : 2;
                const double h = std::max(parts[i].height, top && parts.size() == 1 ? 2.0 : 0.0);
                drawColumn(p, {x, y - h + gap, width, h - gap}, colourOf(parts[i].item), top);
                y -= h;
            }
        }
        // when exactly
        QPainterPath round;
        round.addRoundedRect(t, kStrip / 2.0, kStrip / 2.0);
        p.save();
        p.setClipPath(round);
        p.fillRect(t, c.fill);
        for (size_t i = 0; i < day.sessions.size(); ++i)
            p.fillRect(block(day.sessions[i]), colourOf(day.itemOf[i]));
        p.restore();
        p.setPen(c.soft);
        for (int hour = 0; hour <= 24; hour += 3) {
            const auto text = hourName(hour);
            const int w = fontMetrics().horizontalAdvance(text);
            const double x = std::clamp(t.left() + t.width() * hour / 24.0 - w / 2.0, t.left(), t.right() - w);
            p.drawText(QRectF(x, t.bottom() + 6, w + 1, line), Qt::AlignLeft | Qt::AlignVCenter, text);
        }
    }
    bool event(QEvent* e) override
    {
        if (e->type() != QEvent::ToolTip)
            return QWidget::event(e);
        auto* help = static_cast<QHelpEvent*>(e);
        const QPointF at = help->pos();
        QString text;
        if (const int hour = hourAt(at); hour >= 0) {
            int64_t sum = 0;
            QStringList lines;
            for (auto& i : day.items)
                if (auto s = i.hours[hour]) {
                    sum += s;
                    lines << QString::fromUtf8("<span style=\"color:%1\">\u25a0</span>&nbsp;%2 \u00b7 %3")
                                 .arg(readingColor(i.colour, currentTheme()).name(), i.title.left(80).toHtmlEscaped(), readingDuration(s).toHtmlEscaped());
                }
            if (sum)
                text = QString::fromUtf8("<b>%1 \u2013 %2</b> \u00b7 %3<br>").arg(hourName(hour), hourName(hour + 1), readingDuration(sum).toHtmlEscaped()) +
                       lines.join("<br>");
        } else if (strip().adjusted(0, -3, 0, 6).contains(at)) {
            for (size_t i = 0; i < day.sessions.size(); ++i)
                if (auto& s = day.sessions[i]; block(s).adjusted(-2, -3, 2, 6).contains(at)) {
                    text = QString::fromUtf8("<b>%1</b> \u00b7 %2<br>").arg(readingSpan(s.start, s.end), readingDuration(s.seconds()).toHtmlEscaped()) +
                           readTitle(s).toHtmlEscaped();
                    break;
                }
        }
        if (text.isEmpty())
            QToolTip::hideText();
        else
            QToolTip::showText(help->globalPos(), "<div style=\"white-space:pre\">" + text + "</div>", this);
        return true;
    }
};

// --- how long each was read ----------------------------------------------------------------------

namespace {

// A paper or note: its title and its time, and under them its part of the day as a bar in the
// colour it has in the day's chart
class ItemRow : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        return {100, option.fontMetrics.height() * 2 + 18};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        auto o = option;
        initStyleOption(&o, index);
        o.text.clear();
        o.icon = {};
        o.features &= ~QStyleOptionViewItem::HasDecoration;
        auto* style = o.widget ? o.widget->style() : QApplication::style();
        style->drawControl(QStyle::CE_ItemViewItem, &o, p, o.widget);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        auto& c = colors();
        const auto r = QRectF(o.rect).adjusted(10, 7, -12, -7);
        const double line = o.fontMetrics.height(), size = std::min(line, 18.0), left = r.left() + size + 10;
        index.data(Qt::DecorationRole).value<QIcon>().paint(p, QRectF(r.left(), r.top() + (line - size) / 2, size, size).toAlignedRect());
        const auto time = index.data(TimeRole).toString(), about = index.data(AboutRole).toString();
        const double timeWidth = o.fontMetrics.horizontalAdvance(time) + 1;
        p->setFont(o.font);
        p->setPen(c.ink);
        p->drawText(QRectF(r.right() - timeWidth, r.top(), timeWidth, line), Qt::AlignRight | Qt::AlignVCenter, time);
        const double room = r.right() - timeWidth - 16 - left;
        p->drawText(QRectF(left, r.top(), room, line), Qt::AlignLeft | Qt::AlignVCenter,
                    o.fontMetrics.elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, int(room)));
        const double second = r.bottom() - line, aboutWidth = o.fontMetrics.horizontalAdvance(about) + 1;
        p->setPen(c.soft);
        p->drawText(QRectF(r.right() - aboutWidth, second, aboutWidth, line), Qt::AlignRight | Qt::AlignVCenter, about);
        // (all the bars as long as each other, whatever is said beside them)
        const QRectF track(left, second + line / 2 - 3, std::max(40.0, r.right() - left - o.fontMetrics.averageCharWidth() * 30.0), 6);
        p->setPen(Qt::NoPen);
        p->setBrush(c.fill);
        p->drawRoundedRect(track, 3, 3);
        auto bar = track;
        bar.setWidth(std::max(6.0, track.width() * index.data(PartRole).toDouble()));
        p->setBrush(readingColor(index.data(ColourRole).toInt(), currentTheme()));
        p->drawRoundedRect(bar, 3, 3);
        p->restore();
    }
};

} // namespace

// --- the status bar's -------------------------------------------------------------------------

ReadingStatusButton::ReadingStatusButton(ReadingTimer* timer, QWidget* parent) : QToolButton(parent), timer_(timer)
{
    setObjectName("readingTime");
    setAutoRaise(true);
    setToolButtonStyle(Qt::ToolButtonTextOnly);
    setFocusPolicy(Qt::NoFocus);
    connect(timer_, &ReadingTimer::changed, this, &ReadingStatusButton::refresh);
    later_.setSingleShot(true);
    later_.setInterval(300);
    connect(&later_, &QTimer::timeout, this, &ReadingStatusButton::refresh);
    connect(&AppContext::get(), &AppContext::changed, this,
            [this](qint64, const QString& type, const QString&, const QStringList&) {
                if (type == "setting" || type == "*")
                    later_.start();
            });
    connect(&AppContext::get(), &AppContext::readingSettingsChanged, this, &ReadingStatusButton::refresh);
    minute_.setInterval(60000);
    connect(&minute_, &QTimer::timeout, this, &ReadingStatusButton::refresh);
    minute_.start();
    refresh();
}

void ReadingStatusButton::refresh()
{
    auto& cfg = AppContext::get().config();
    bool shown = ReadingTimer::enabled() && cfg.get("/reading/showInStatusBar", true).get<bool>();
    setVisible(shown);
    if (!shown)
        return;
    setText(tr("Read today: %1").arg(readingDuration(timer_->secondsOn(QDate::currentDate()))));
    auto pal = QToolButton::palette();
    pal.setColor(QPalette::ButtonText, palette().color(QPalette::Active, timer_->reading() ? QPalette::WindowText
                                                                                            : QPalette::PlaceholderText));
    setPalette(pal);
    QString state;
    if (auto s = timer_->session())
        state = tr("Counting: “%1”, %2 so far.").arg(asPlainText(readTitle(*s)), readingDuration(s->seconds()));
    else
        state = tr("Paused.") + " " + howCounted();
    setToolTip(state + "\n" + tr("Click to see your reading time."));
}

// --- the window -------------------------------------------------------------------------------

ReadingWindow::ReadingWindow(ReadingTimer* timer, QWidget* parent) : QDialog(parent), timer_(timer)
{
    setWindowTitle(tr("Reading Time"));
    const int h = fontMetrics().height();
    resize(std::max(760, h * 46), std::max(720, h * 42));
    auto* v = new QVBoxLayout(this);
    v->setSpacing(10);

    auto* top = new QHBoxLayout;
    top->setSpacing(10);
    auto* sums = new Card(this);
    auto* s = new QGridLayout(sums);
    s->setContentsMargins(16, 12, 16, 12);
    s->setHorizontalSpacing(18);
    s->setVerticalSpacing(3);
    auto* today = words("readingTodayWords", sums, true);
    today->setText(tr("Today"));
    today_ = words("readingToday", sums, false, 1.7, true);
    s->addWidget(today, 0, 0, 1, 2);
    s->addWidget(today_, 1, 0, 1, 2);
    s->setRowStretch(2, 1);
    week_ = words("readingWeek", sums);
    month_ = words("readingMonth", sums);
    int row = 3;
    for (auto [label, days] : {std::pair{week_, 7}, std::pair{month_, kPaperDays}}) {
        auto* what = words("", sums, true);
        what->setText(tr("Last %1 days").arg(days));
        s->addWidget(what, row, 0);
        s->addWidget(label, row, 1, Qt::AlignRight);
        ++row;
    }
    top->addWidget(sums);
    auto* bars = new Card(this);
    auto* b = new QVBoxLayout(bars);
    b->setContentsMargins(14, 8, 14, 8);
    days_ = new DaysChart(bars);
    days_->setObjectName("readingDays");
    days_->picked = [this](QDate day) { selectDay(day); };
    b->addWidget(days_);
    top->addWidget(bars, 1);
    v->addLayout(top);

    auto* day = new Card(this);
    auto* d = new QGridLayout(day);
    d->setContentsMargins(16, 12, 16, 10);
    d->setVerticalSpacing(8);
    dayTitle_ = words("readingDay", day, false, 1, true);
    dayTime_ = words("readingDayTime", day, false, 1, true);
    d->addWidget(dayTitle_, 0, 0);
    d->addWidget(dayTime_, 0, 1, Qt::AlignRight);
    hours_ = new HoursChart(day);
    hours_->setObjectName("readingHours");
    d->addWidget(hours_, 1, 0, 1, 2);
    v->addWidget(day);

    auto* tabs = new QTabWidget(this);
    tabs->setObjectName("readingTabs");
    items_ = new QListWidget(tabs);
    items_->setObjectName("readingItems");
    items_->setItemDelegate(new ItemRow(items_));
    items_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    items_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    items_->setMouseTracking(true);
    items_->viewport()->installEventFilter(this);
    connect(items_, &QListWidget::itemEntered, this, [this](QListWidgetItem* i) { light(items_->row(i)); });
    connect(items_, &QListWidget::viewportEntered, this, [this] { light(-1); });
    tabs->addTab(items_, tr("Papers and Notes"));
    list_ = new QTreeWidget(tabs);
    list_->setObjectName("readingSessions");
    list_->setHeaderLabels({tr("Time"), tr("Read"), tr("Paper or Note"), tr("Device")});
    list_->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    papers_ = new QTreeWidget(tabs);
    papers_->setObjectName("readingPapers");
    papers_->setHeaderLabels({tr("Paper or Note"), tr("Read"), tr("Sessions"), tr("Last read")});
    for (auto [tree, title] : {std::pair{list_, 2}, std::pair{papers_, 0}}) {
        tree->setRootIsDecorated(false);
        tree->setUniformRowHeights(true);
        EvenRows::in(tree);
        tree->header()->setStretchLastSection(false);
        for (int c = 0; c < 4; ++c)
            tree->header()->setSectionResizeMode(c, c == title ? QHeaderView::Stretch : QHeaderView::ResizeToContents);
        connect(tree, &QTreeWidget::itemActivated, this, [this](QTreeWidgetItem* item) {
            auto key = item->data(0, KeyRole).toString();
            if (!key.isEmpty())
                emit openRequested(item->data(0, LibraryRole).toLongLong(), key);
        });
    }
    connect(items_, &QListWidget::itemActivated, this, [this](QListWidgetItem* item) {
        auto key = item->data(KeyRole).toString();
        if (!key.isEmpty())
            emit openRequested(item->data(LibraryRole).toLongLong(), key);
    });
    tabs->addTab(list_, tr("Sessions"));
    tabs->addTab(papers_, tr("Most Read, %1 Days").arg(kPaperDays));
    v->addWidget(tabs, 1);

    auto* hint = new QLabel(this);
    hint->setObjectName("readingHint");
    hint->setWordWrap(true);
    hint->setForegroundRole(QPalette::PlaceholderText);
    v->addWidget(hint);
    auto setHint = [hint] {
        auto& lib = AppContext::get().library();
        auto id = readingLogLibrary(lib);
        auto info = id ? lib.library(*id) : std::nullopt;
        hint->setText(howCounted() + " " + (info ? tr("Kept in “%1” and synced with it.").arg(asPlainText(qs(info->name)))
                                        : tr("Not kept: there is no library of your own.")));
    };
    setHint();
    connect(&AppContext::get(), &AppContext::readingSettingsChanged, this, setHint);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::close);
    v->addWidget(buttons);

    later_.setSingleShot(true);
    later_.setInterval(300);
    connect(&later_, &QTimer::timeout, this, [this] {
        if (isVisible())
            reload();
    });
    connect(timer_, &ReadingTimer::changed, &later_, qOverload<>(&QTimer::start));
    connect(&AppContext::get(), &AppContext::changed, this,
            [this](qint64, const QString& type, const QString&, const QStringList&) {
                if (type == "setting" || type == "*" || type == "item")
                    later_.start();
            });
    reload();
}

bool ReadingWindow::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == items_->viewport() && e->type() == QEvent::Leave)
        light(-1);
    return QDialog::eventFilter(watched, e);
}

void ReadingWindow::light(int item)
{
    if (hours_->lit == item)
        return;
    hours_->lit = item;
    hours_->update();
}

void ReadingWindow::reload()
{
    auto today = QDate::currentDate();
    sessions_ = timer_->sessions(today.addDays(1 - kPaperDays), today);
    if (!selected_.isValid() || selected_ > today || selected_ <= today.addDays(-kDays))
        selected_ = today;
    days_->days.clear();
    for (int i = kDays - 1; i >= 0; --i) {
        auto day = today.addDays(-i);
        days_->days.emplace_back(day, readingSeconds(sessions_, startOf(day), startOf(day.addDays(1))));
    }
    auto end = startOf(today.addDays(1));
    for (auto [label, days] : {std::pair{today_, 1}, std::pair{week_, 7}, std::pair{month_, kPaperDays}})
        label->setText(readingDuration(readingSeconds(sessions_, startOf(today.addDays(1 - days)), end)));

    // what was read most: its time in these days
    papers_->clear();
    for (auto& p : papersRead(sessions_, startOf(today.addDays(1 - kPaperDays)), end)) {
        auto* row = new QTreeWidgetItem(papers_);
        const bool note = p.latest.note && p.latest.item == p.latest.attachment;
        auto whole = p.latest;  // (its paper's title, also where a note of it was read last)
        whole.note = note;
        row->setText(0, readTitle(whole));
        row->setIcon(0, kindIcon(note));
        row->setToolTip(0, asPlainText(row->text(0)));
        row->setText(1, readingDuration(p.seconds));
        row->setText(2, QString::number(p.sessions));
        row->setText(3, QLocale().toString(QDateTime::fromSecsSinceEpoch(p.last).date(), QLocale::ShortFormat));
        auto [library, key] = readWhere(p.latest);
        row->setData(0, LibraryRole, library);
        row->setData(0, KeyRole, key);
    }
    showDay();
}

void ReadingWindow::selectDay(QDate day)
{
    selected_ = day;
    showDay();
}

void ReadingWindow::showDay()
{
    days_->selected = selected_;
    days_->update();
    const auto day = readOn(selected_, sessions_, colours_);
    dayTitle_->setText(QLocale().toString(selected_, QLocale::LongFormat));
    dayTime_->setText(day.sessions.empty() ? tr("Nothing read") : readingDuration(day.seconds));
    hours_->day = day;
    hours_->lit = -1;
    hours_->update();

    // (it is made anew every few seconds while something is read: where it was, it stays)
    const auto current = items_->currentItem() ? items_->currentItem()->data(KeyRole).toString() : QString();
    const int scrolled = items_->verticalScrollBar()->value(), listed = list_->verticalScrollBar()->value();
    items_->clear();
    for (auto& i : day.items) {
        auto* row = new QListWidgetItem(kindIcon(i.note), i.title, items_);
        const auto time = readingDuration(i.seconds), notes = notesPart(i), share = sharePart(i, day);
        row->setData(TimeRole, time);
        row->setData(AboutRole, notes.isEmpty() ? share : notes + QString::fromUtf8(" \u00b7 ") + share);
        row->setData(PartRole, double(i.seconds) / double(day.items[0].seconds));
        row->setData(ColourRole, i.colour);
        row->setData(LibraryRole, i.libraryId);
        row->setData(KeyRole, i.key);
        row->setData(Qt::AccessibleTextRole, QStringList{i.title, time, share}.join(", "));
        row->setToolTip(asPlainText(i.title));
        if (!i.key.isEmpty() && i.key == current)
            items_->setCurrentItem(row);
    }
    items_->verticalScrollBar()->setValue(scrolled);

    list_->clear();
    std::set<std::string> devices;
    auto now = timer_->session();
    for (auto& s : readingStretches(day.sessions, kSameStretch)) {
        auto* row = new QTreeWidgetItem(list_);
        const bool on = now && now->attachment == s.session.attachment && now->end == s.session.end;
        row->setText(0, readingSpan(s.session.start, s.session.end, on));
        row->setText(1, readingDuration(s.seconds));
        row->setText(2, readTitle(s.session));
        row->setIcon(2, kindIcon(s.session.note));
        row->setToolTip(2, asPlainText(row->text(2)));
        row->setText(3, qs(s.session.device));
        devices.insert(s.session.device);
        auto [library, key] = readWhere(s.session);
        row->setData(0, LibraryRole, library);
        row->setData(0, KeyRole, key);
    }
    list_->setColumnHidden(3, devices.size() < 2);
    list_->verticalScrollBar()->setValue(listed);
}

} // namespace on::gui
