#include "gui/continue_reading.h"

#include <QAbstractButton>
#include <QDateTime>
#include <QKeyEvent>
#include <QLinearGradient>
#include <QListWidget>
#include <QLocale>
#include <QMenu>
#include <QPainter>
#include <QPointer>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextLayout>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

#include "core/library.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/cover_image.h"
#include "gui/theme.h"

namespace on::gui {

namespace {

constexpr const char* kFolded = "/ui/continueReadingFolded";
constexpr int kInside = 7, kApart = 4;  // of a card to its cover; half of from card to card
constexpr double kCoverHeight = 1.32, kCoverRadius = 0.06;

struct Measures {
    int line, small, cover, coverWidth, card, width;
    explicit Measures(const QFont& font)
    {
        line = QFontMetrics(font).height();
        small = QFontMetrics(second(font)).height();
        cover = 2 * line + small + 14;
        coverWidth = int(cover / kCoverHeight);
        card = cover + 2 * kInside;
        width = coverWidth + 17 * QFontMetrics(font).averageCharWidth() + 10 * line + 2 * kInside;
        width = std::min(width, 21 * line);
    }
    static QFont second(QFont f)
    {
        if (f.pointSizeF() > 0)
            f.setPointSizeF(f.pointSizeF() * 0.9);
        else
            f.setPixelSize(std::max(8, int(f.pixelSize() * 0.9)));
        return f;
    }
};

// Text in so many lines at most, the last one cut with "…"; how high it is
int drawLines(QPainter& p, const QString& text, const QRect& r, int most)
{
    const QFontMetrics fm(p.font());
    QTextLayout layout(text, p.font());
    layout.beginLayout();
    int y = r.top();
    for (int i = 0; i < most; ++i) {
        auto line = layout.createLine();
        if (!line.isValid())
            break;
        line.setLineWidth(r.width());
        const int from = line.textStart();
        const bool last = i == most - 1;
        const auto words = last ? fm.elidedText(text.mid(from).simplified(), Qt::ElideRight, r.width()) : text.mid(from, line.textLength()).trimmed();
        p.drawText(QRect(r.left(), y, r.width(), fm.height()), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, words);
        y += fm.height();
    }
    layout.endLayout();
    return y - r.top();
}

class Heading : public QAbstractButton {
public:
    explicit Heading(QWidget* parent) : QAbstractButton(parent)
    {
        setObjectName("continueReadingHeading");
        setCheckable(true);  // (checked: the cards are shown)
        setFocusPolicy(Qt::NoFocus);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setText(QObject::tr("Continue Reading"));
    }
    QSize sizeHint() const override
    {
        auto f = font();
        f.setBold(true);
        return {QFontMetrics(f).horizontalAdvance(text()) + 30, fontMetrics().height() + 8};
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const auto& c = colors();
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        auto f = font();
        f.setBold(true);
        p.setFont(f);
        p.setPen(underMouse() ? c.accent : c.ink);
        p.drawText(rect().adjusted(8, 0, 0, 0), Qt::AlignLeft | Qt::AlignVCenter, text());
        p.translate(8 + QFontMetrics(f).horizontalAdvance(text()) + 11, height() / 2.0);
        p.rotate(isChecked() ? 0 : -90);
        p.setPen(QPen(underMouse() ? c.accent : c.soft, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF{{-3.5, -1.75}, {0, 1.75}, {3.5, -1.75}});
    }
};

class Card : public QStyledItemDelegate {
public:
    Card(ContinueReading* of, QObject* parent) : QStyledItemDelegate(parent), of_(of) {}
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        const Measures m(option.font);
        return {m.width + 2 * kApart, m.card};
    }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.row() >= (int)of_->read().size())
            return;
        const auto& r = of_->read()[size_t(index.row())];
        const auto& c = colors();
        const Measures m(option.font);
        const bool over = option.state & QStyle::State_MouseOver;
        const QRect card = option.rect.adjusted(kApart, 0, -kApart, 0);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        p->setPen(QPen(over ? c.accent : c.line, 1));
        p->setBrush(c.surface);
        p->drawRoundedRect(QRectF(card).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);

        const QRect cover(card.left() + kInside, card.top() + kInside, m.coverWidth, m.cover);
        drawCover(*p, r, index.row(), cover);

        const QRect words(cover.right() + 10, cover.top() - 1, card.right() - kInside - 2 - cover.right() - 10, cover.height() + 2);
        p->setFont(option.font);
        p->setPen(c.ink);
        const int high = drawLines(*p, r.title, words, 2);
        p->setFont(Measures::second(option.font));
        p->setPen(c.soft);
        const auto about = QFontMetrics(p->font()).elidedText(of_->about(index.row()), Qt::ElideRight, words.width());
        p->drawText(QRect(words.left(), words.top() + high + 1, words.width(), m.small), Qt::AlignLeft | Qt::AlignVCenter | Qt::TextSingleLine, about);
        if (const int pages = of_->pages(index.row()); pages > 0 && r.page >= 0) {
            auto known = r;
            known.pages = pages;
            const QRectF track(words.left(), cover.bottom() - 2, words.width(), 3);
            p->setPen(Qt::NoPen);
            p->setBrush(c.fill);
            p->drawRoundedRect(track, 1.5, 1.5);
            p->setBrush(c.accent);
            p->drawRoundedRect(QRectF(track.topLeft(), QSizeF(std::max(3.0, track.width() * known.progress()), 3)), 1.5, 1.5);
        }
        p->restore();
    }

private:
    // The first page; a note's first words; the sign of its kind, while there is no page
    void drawCover(QPainter& p, const RecentRead& r, int row, const QRect& place) const
    {
        const auto& c = colors();
        const double radius = kCoverRadius * place.width();
        const QRectF edge = QRectF(place).adjusted(0.5, 0.5, -0.5, -0.5);
        if (const auto page = r.note ? QPixmap() : of_->cover(row, place.size()); !page.isNull()) {
            p.setOpacity(c.dark ? 0.88 : 1);
            p.drawPixmap(place, page);
            p.setOpacity(1);
        } else {
            p.setPen(Qt::NoPen);
            p.setBrush(c.paper);
            p.drawRoundedRect(edge, radius, radius);
            if (r.note) {  // lines as of writing, over them its colour
                p.setBrush(QColor("#e0b01c"));
                p.drawRoundedRect(QRectF(place.left() + 6, place.top() + 8, place.width() * 0.5, 3), 1.5, 1.5);
                p.setBrush(c.border);
                const int lines = std::max(2, (place.height() - 22) / 6);
                for (int i = 0; i < lines; ++i)
                    p.drawRoundedRect(QRectF(place.left() + 6, place.top() + 16 + 6 * i, place.width() - 12 - (i % 3 == 2 ? place.width() * 0.3 : 0), 1.6), 0.8, 0.8);
            } else {
                auto f = p.font();
                f.setBold(true);
                f.setPixelSize(std::max(8, place.width() / 4));
                p.setFont(f);
                p.setPen(c.faint);
                p.drawText(place, Qt::AlignCenter, "PDF");
            }
        }
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(c.line, 1));
        p.drawRoundedRect(edge, radius, radius);
    }
    ContinueReading* of_;
};

// One row; the wheel moves it sideways, and an end where there is more fades out
class Cards : public QListWidget {
public:
    explicit Cards(QWidget* parent) : QListWidget(parent)
    {
        setObjectName("continueReadingCards");
        setAccessibleName(QObject::tr("Continue Reading"));
        setFrameShape(QFrame::NoFrame);
        setFlow(QListView::LeftToRight);
        setWrapping(false);
        setUniformItemSizes(true);
        setSelectionMode(QAbstractItemView::NoSelection);
        setFocusPolicy(Qt::NoFocus);
        setMouseTracking(true);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        setContextMenuPolicy(Qt::CustomContextMenu);
        setAutoScroll(false);
        viewport()->setAutoFillBackground(false);
        auto clear = palette();
        clear.setColor(QPalette::Base, Qt::transparent);
        setPalette(clear);
    }

protected:
    void wheelEvent(QWheelEvent* e) override
    {
        const auto by = e->pixelDelta().isNull() ? e->angleDelta() / 2 : e->pixelDelta();
        const int along = std::abs(by.x()) > std::abs(by.y()) ? by.x() : by.y();
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - along);
        e->accept();
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        QListWidget::mouseMoveEvent(e);
        viewport()->setCursor(itemAt(e->position().toPoint()) ? Qt::PointingHandCursor : Qt::ArrowCursor);
    }
    void paintEvent(QPaintEvent* e) override
    {
        QListWidget::paintEvent(e);
        const auto* bar = horizontalScrollBar();
        const auto ground = window()->palette().color(QPalette::Window);
        auto clear = ground;
        clear.setAlpha(0);
        constexpr int kFade = 28;
        QPainter p(viewport());
        auto fade = [&](int from, int to) {
            QLinearGradient g(from, 0, to, 0);
            g.setColorAt(0, ground);
            g.setColorAt(1, clear);
            p.fillRect(QRect(std::min(from, to), 0, kFade, viewport()->height()), g);
        };
        if (bar->value() > bar->minimum())
            fade(0, kFade);
        if (bar->value() < bar->maximum())
            fade(viewport()->width(), viewport()->width() - kFade);
    }
};

} // namespace

ContinueReading::ContinueReading(QWidget* parent) : QWidget(parent)
{
    setObjectName("continueReading");
    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);  // (folded: the list has the room)
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(0, 0, 0, 2);
    v->setSpacing(2);
    heading_ = new Heading(this);
    v->addWidget(heading_, 0, Qt::AlignLeft);
    cards_ = new Cards(this);
    cards_->setItemDelegate(new Card(this, cards_));
    v->addWidget(cards_);
    pool_.setMaxThreadCount(1);
    pool_.setThreadPriority(QThread::LowPriority);

    auto folded = AppContext::get().config().get(kFolded, false);
    folded_ = folded.is_boolean() && folded.get<bool>();
    heading_->setChecked(!folded_);
    connect(heading_, &QAbstractButton::toggled, this, [this](bool open) { fold(!open); });
    connect(cards_, &QListWidget::itemClicked, this, [this](QListWidgetItem* i) {
        if (const int row = cards_->row(i); library_ && row >= 0 && row < (int)read_.size())
            emit openRequested(*library_, qs(read_[size_t(row)].key));
    });
    connect(cards_, &QWidget::customContextMenuRequested, this, [this](const QPoint& at) {
        const int row = cards_->row(cards_->itemAt(at));
        if (!library_ || row < 0 || row >= (int)read_.size())
            return;
        const auto key = qs(read_[size_t(row)].key);
        QMenu menu(this);
        menu.addAction(tr("Open"), this, [=, lib = *library_] { emit openRequested(lib, key); });
        menu.addAction(tr("Show in the List"), this, [=, lib = *library_] { emit showRequested(lib, key); });
        menu.exec(cards_->viewport()->mapToGlobal(at));
    });
    later_.setSingleShot(true);
    later_.setInterval(400);
    connect(&later_, &QTimer::timeout, this, &ContinueReading::refresh);
    connect(&AppContext::get(), &AppContext::changed, this, [this](qint64, const QString& type, const QString&, const QStringList&) {
        if (library_ && (type == "item" || type == "setting" || type == "*"))
            later_.start();
    });
    connect(&AppContext::get(), &AppContext::appearanceChanged, this, [this] { place(); });
    hide();
}

ContinueReading::~ContinueReading()
{
    pool_.clear();
    pool_.waitForDone();
}

void ContinueReading::showFor(std::optional<int64_t> libraryId)
{
    if (library_ == libraryId)
        return;
    library_ = libraryId;
    refresh();
}

void ContinueReading::refresh()
{
    later_.stop();
    read_ = library_ ? recentlyRead(kList, *library_) : std::vector<RecentRead>();
    names_.clear();
    for (auto& r : read_)
        names_.push_back(r.note ? QString() : coverId(qs(r.key), r.file));
    const int scroll = cards_->horizontalScrollBar()->value();
    while (cards_->count() > (int)read_.size())
        delete cards_->takeItem(cards_->count() - 1);
    while (cards_->count() < (int)read_.size())
        new QListWidgetItem(cards_);
    for (int i = 0; i < cards_->count(); ++i) {
        auto& r = read_[size_t(i)];
        cards_->item(i)->setToolTip(asPlainText(r.title + "\n" + about(i)));
        cards_->item(i)->setData(Qt::AccessibleTextRole, r.title);
    }
    place();
    cards_->horizontalScrollBar()->setValue(scroll);
    cards_->viewport()->update();
    if (!isHidden() && !folded_)
        wantCovers();
}

void ContinueReading::place()
{
    cards_->setFixedHeight(Measures(cards_->font()).card);
    cards_->setVisible(!folded_);
    setVisible(!read_.empty());
}

void ContinueReading::fold(bool folded)
{
    if (folded_ == folded)
        return;
    folded_ = folded;
    auto& config = AppContext::get().config();
    config.set(kFolded, folded);
    config.save();
    place();
    if (!folded_)
        wantCovers();
}

void ContinueReading::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (library_ && !e->spontaneous())
        later_.start(0);  // (back from a tab: it is the last read now)
}

void ContinueReading::wantCovers()
{
    const auto dir = AppContext::get().library().dataDir() / "covers";
    for (size_t i = 0; i < read_.size(); ++i) {
        const auto name = names_[i];
        if (name.isEmpty() || asked_.contains(name))
            continue;
        asked_ << name;
        pool_.start([this, dir, name, file = read_[i].file] {
            auto image = coverImage(dir, name, file);
            QMetaObject::invokeMethod(this, [this, name, image] {
                covers_[name] = image;
                for (int row = 0; row < cards_->count(); ++row)  // (its pages are known now)
                    cards_->item(row)->setToolTip(asPlainText(read_[size_t(row)].title + "\n" + about(row)));
                cards_->viewport()->update();
            });
        });
    }
}

int ContinueReading::pages(int row) const
{
    auto& r = read_[size_t(row)];
    return r.note ? 0 : r.pages > 0 ? r.pages : coverPages(covers_.value(names_[size_t(row)]));
}

QString ContinueReading::about(int row) const
{
    auto& r = read_[size_t(row)];
    QStringList out;
    if (r.note) {
        out << tr("Note");
        const auto when = QDateTime::fromSecsSinceEpoch(r.time);
        const auto days = when.date().daysTo(QDate::currentDate());
        out << (days <= 0 ? tr("today") : days == 1 ? tr("yesterday") : QLocale(QLocale::English).toString(when.date(), "d MMM"));
        return out.join(" \u00b7 ");
    }
    if (!r.by.isEmpty())
        out << r.by;
    if (const int all = pages(row); r.page >= 0)
        out << (all > 0 ? tr("page %1 of %2").arg(std::min(r.page + 1, all)).arg(all) : tr("page %1").arg(r.page + 1));
    return out.join(" \u00b7 ");
}

QPixmap ContinueReading::cover(int row, QSize size) const
{
    const auto name = names_[size_t(row)];
    const auto image = covers_.value(name);
    if (image.isNull())
        return {};
    const qreal dpr = devicePixelRatioF();
    auto& cut = cut_[name + QString("@%1x%2").arg(size.width()).arg(dpr)];
    if (cut.isNull()) {
        cut = QPixmap::fromImage(coverCut(image, double(size.height()) / size.width(), kCoverRadius, qRound(size.width() * dpr)));
        cut.setDevicePixelRatio(dpr);
    }
    return cut;
}

} // namespace on::gui
