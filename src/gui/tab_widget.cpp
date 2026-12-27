#include "gui/tab_widget.h"

#include <QApplication>
#include <QFontMetricsF>
#include <QContextMenuEvent>
#include <QCoreApplication>
#include <QHBoxLayout>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QTabBar>
#include <QToolTip>

#include <cmath>
#include <utility>

#include "gui/common.h"
#include "gui/flow_layout.h"
#include "gui/theme.h"

namespace on::gui {

// One tab of the strip: icon, elided title and a close button.
class TabButton : public QWidget {
public:
    TabButton(QTabWidget* tabs, QWidget* page, QWidget* parent) : QWidget(parent), tabs_(tabs), page_(page)
    {
        setObjectName("tabButton");
        setAttribute(Qt::WA_Hover);
        setMouseTracking(true);
        // wider than its hint when its row is shared out (the strip's rows are justified)
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    }

    QWidget* page() const { return page_; }
    int index() const { return tabs_->indexOf(page_); }
    bool closable() const
    {
        int i = index();
        return i >= 0 && tabs_->tabsClosable() && tabs_->tabBar()->tabButton(i, QTabBar::RightSide);
    }
    QString text() const { return tabs_->tabText(index()); }

    void sync()
    {
        setToolTip(asPlainText(tabs_->tabToolTip(index())));  // (titles)
        updateGeometry();
        update();
    }

    QSize sizeHint() const override
    {
        auto fm = fontMetrics();
        int w = kPad + kIcon + 6 + std::min(textWidth(), kMaxText) + (closable() ? 6 + kClose : 0) + kPad;
        return {w, std::max(fm.height(), kIcon) + 14};
    }
    // The title's width, rounded up: rounded to the nearest pixel (QFontMetrics), a
    // title that is a fraction wider (at 150 %, say) did not fit its own tab: "T…".
    int textWidth() const { return int(std::ceil(QFontMetricsF(font()).horizontalAdvance(text()))); }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        bool current = tabs_->currentWidget() == page_;
        QColor bg = current ? palette().color(QPalette::Base) : palette().color(QPalette::Window);
        if (!current && underMouse())
            bg = palette().color(QPalette::Midlight);
        p.fillRect(rect(), bg);
        p.setPen(palette().color(QPalette::Mid));
        p.drawLine(QPointF(width() - 0.5, 4), QPointF(width() - 0.5, height() - 4));
        if (current)
            paintTabMark(p);
        int x = kPad;
        tabs_->tabIcon(index()).paint(&p, QRect(x, (height() - kIcon) / 2, kIcon, kIcon));
        x += kIcon + 6;
        int right = width() - kPad - (closable() ? kClose + 6 : 0);
        p.setPen(palette().color(current ? QPalette::Text : QPalette::WindowText));
        QString shown = textWidth() <= right - x ? text() : fontMetrics().elidedText(text(), Qt::ElideRight, right - x);
        p.drawText(QRect(x, 0, right - x, height()), Qt::AlignVCenter | Qt::AlignLeft, shown);
        if (closable() && (current || underMouse())) {
            QRectF c = closeRect();
            if (closeHot_) {
                p.setPen(Qt::NoPen);
                p.setBrush(palette().color(QPalette::Mid));
                p.drawEllipse(c);
            }
            p.setPen(QPen(palette().color(QPalette::WindowText), 1.4, Qt::SolidLine, Qt::RoundCap));
            QPointF m = c.center();
            double d = c.width() * 0.22;
            p.drawLine(m + QPointF(-d, -d), m + QPointF(d, d));
            p.drawLine(m + QPointF(d, -d), m + QPointF(-d, d));
        }
    }

    // The line over the tab shown
    void paintTabMark(QPainter& p) const
    {
        if (currentTheme() != Theme::Hud) {
            p.fillRect(QRectF(0, 0, width(), 2), palette().color(QPalette::Highlight));
            return;
        }
        double x = 0;
        for (double part : {4.0, 4.0, 14.0})  // "- - ---- --------------"
            p.fillRect(QRectF(std::exchange(x, x + part + 3), 0, part, 2), colors().second);
        p.fillRect(QRectF(x, 0, width() - x, 2), colors().second);
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::MiddleButton && closable()) {
            emit tabs_->tabCloseRequested(index());
            return;
        }
        if (e->button() != Qt::LeftButton)
            return;
        pressPos_ = e->position().toPoint();
        pressedClose_ = closable() && closeRect().contains(e->position());
        if (!pressedClose_)
            tabs_->setCurrentWidget(page_);
    }

    void mouseMoveEvent(QMouseEvent* e) override
    {
        bool hot = closable() && closeRect().contains(e->position());
        if (hot != closeHot_) {
            closeHot_ = hot;
            update();
        }
        // drag to reorder; the first tab (the library) stays first
        if (!(e->buttons() & Qt::LeftButton) || pressedClose_ || index() == 0 ||
            (e->position().toPoint() - pressPos_).manhattanLength() < QApplication::startDragDistance())
            return;
        auto* strip = parentWidget();
        auto* target = strip->childAt(mapTo(strip, e->position().toPoint()));
        while (target && target->parentWidget() != strip)
            target = target->parentWidget();
        if (auto* other = dynamic_cast<TabButton*>(target); other && other != this && other->index() > 0)
            tabs_->tabBar()->moveTab(index(), other->index());
    }

    void mouseReleaseEvent(QMouseEvent* e) override
    {
        if (e->button() == Qt::LeftButton && pressedClose_ && closeRect().contains(e->position()))
            emit tabs_->tabCloseRequested(index());
        pressedClose_ = false;
    }

    void leaveEvent(QEvent*) override
    {
        closeHot_ = false;
        update();
    }

    void contextMenuEvent(QContextMenuEvent* e) override
    {
        QMenu menu(this);
        int i = index();
        auto closeWhere = [this](auto pred) {
            for (int k = tabs_->count() - 1; k > 0; --k)
                if (pred(k))
                    emit tabs_->tabCloseRequested(k);
        };
        menu.addAction(tr("Close Tab"), this, [this] { emit tabs_->tabCloseRequested(index()); })->setEnabled(closable());
        menu.addAction(tr("Close Other Tabs"), this, [closeWhere, page = page_, this] {
            closeWhere([&](int k) { return tabs_->widget(k) != page; });
        });
        menu.addAction(tr("Close Tabs to the Right"), this, [closeWhere, i] { closeWhere([i](int k) { return k > i; }); })
            ->setEnabled(i < tabs_->count() - 1);
        if (auto* tabs = qobject_cast<TabWidget*>(tabs_); tabs && tabs->addToMenu)
            tabs->addToMenu(i, menu);
        menu.exec(e->globalPos());
    }

private:
    static constexpr int kPad = 10, kIcon = 16, kClose = 16, kMaxText = 220;
    QRectF closeRect() const { return QRectF(width() - kPad - kClose, (height() - kClose) / 2.0, kClose, kClose); }

    QTabWidget* tabs_;
    QWidget* page_;
    QPoint pressPos_;
    bool pressedClose_ = false;
    bool closeHot_ = false;
};

// In one row: "⋯ 5", the tabs left out, listed when it is clicked.
class MoreTabsButton : public QWidget {
public:
    MoreTabsButton(QTabWidget* tabs, QWidget* parent) : QWidget(parent), tabs_(tabs)
    {
        setObjectName("moreTabs");
        setAttribute(Qt::WA_Hover);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        hide();
    }

    void setPages(const QList<QWidget*>& pages)
    {
        if (pages == pages_)
            return;
        pages_ = pages;
        setToolTip(QCoreApplication::translate("TabWidget", "%n more tab(s): click for the list, = for all in rows",
                                               nullptr, int(pages.size())));
        setAccessibleName(toolTip());
        update();
    }
    const QList<QWidget*>& pages() const { return pages_; }

    // (as wide for any number of tabs left out: which are depends on it)
    QSize sizeHint() const override
    {
        auto fm = fontMetrics();
        int digits = int(QString::number(tabs_->count()).size());
        return {kPad + kDots + 6 + fm.horizontalAdvance(QString(digits, '8')) + 6 + kArrow + kPad, std::max(fm.height(), 16) + 14};
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        p.fillRect(rect(), palette().color(underMouse() ? QPalette::Midlight : QPalette::Window));
        p.setPen(palette().color(QPalette::Mid));
        p.drawLine(QPointF(width() - 0.5, 4), QPointF(width() - 0.5, height() - 4));
        auto ink = palette().color(QPalette::WindowText);
        p.setPen(Qt::NoPen);
        p.setBrush(ink);
        double y = height() / 2.0;
        for (int i = 0; i < 3; ++i)
            p.drawEllipse(QPointF(kPad + 2 + i * 6, y), 1.6, 1.6);
        p.setPen(ink);
        int right = width() - kPad - kArrow - 6;
        p.drawText(QRect(kPad + kDots + 6, 0, right - kPad - kDots - 6, height()), Qt::AlignCenter,
                   QString::number(pages_.size()));
        p.setPen(QPen(ink, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        double x = width() - kPad - kArrow;
        p.setBrush(Qt::NoBrush);
        p.drawPolyline(QPolygonF{{x, y - 1.5}, {x + kArrow / 2.0, y + 2}, {x + kArrow, y - 1.5}});
    }

    void mousePressEvent(QMouseEvent* e) override
    {
        if (e->button() != Qt::LeftButton)
            return;
        auto* menu = new QMenu(this);
        menu->setObjectName("moreTabsMenu");
        menu->setAttribute(Qt::WA_DeleteOnClose);
        for (auto* page : pages_) {
            int i = tabs_->indexOf(page);
            if (i < 0)
                continue;
            auto title = menu->fontMetrics().elidedText(tabs_->tabToolTip(i).isEmpty() ? tabs_->tabText(i) : tabs_->tabToolTip(i),
                                                        Qt::ElideRight, 480);
            title.replace('&', "&&").replace('\t', ' ');
            menu->addAction(tabs_->tabIcon(i), title, tabs_, [tabs = tabs_, page = QPointer<QWidget>(page)] {
                if (page && tabs->indexOf(page) >= 0)
                    tabs->setCurrentWidget(page);
            });
        }
        menu->popup(mapToGlobal(QPoint(0, height())));
    }

private:
    static constexpr int kPad = 10, kDots = 16, kArrow = 7;
    QTabWidget* tabs_;
    QList<QWidget*> pages_;
};

// The rows of tabs.
class TabStrip : public QWidget {
public:
    TabStrip(QTabWidget* tabs, QWidget* parent) : QWidget(parent), tabs_(tabs)
    {
        setObjectName("tabStrip");
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(0, 0, 4, 0);
        row->setSpacing(4);
        area_ = new QWidget(this);
        flow_ = new FlowLayout(area_, 0);
        flow_->setJustified(true);  // rows of tabs reach the edge; only the last is short
        more_ = new MoreTabsButton(tabs, area_);
        area_->installEventFilter(this);
        row->addWidget(area_, 1);
        corner_ = new QHBoxLayout;
        row->addLayout(corner_);
        row->setAlignment(corner_, Qt::AlignTop);
        // at least one row, and as many as the tabs need at the width the strip gets (a
        // fixed height would be capped at one row)
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
    }

    void addCornerWidget(QWidget* w)
    {
        w->setParent(this);
        corner_->addWidget(w);
    }

    bool oneRow() const { return oneRow_; }
    void setOneRow(bool on)
    {
        if (on == oneRow_)
            return;
        oneRow_ = on;
        refresh();
    }

    // Coalesces the many changes of one operation (insert, then set the tooltip).
    void scheduleRefresh()
    {
        if (queued_)
            return;
        queued_ = true;
        QMetaObject::invokeMethod(this, [this] { refresh(); }, Qt::QueuedConnection);
    }

    // Buttons are kept per page, so a tab being dragged keeps the mouse while the
    // order changes.
    void refresh()
    {
        queued_ = false;
        QList<TabButton*> ordered;
        for (int i = 0; i < tabs_->count(); ++i) {
            TabButton* button = nullptr;
            for (auto* b : buttons_)
                if (b->page() == tabs_->widget(i))
                    button = b;
            if (!button)
                button = new TabButton(tabs_, tabs_->widget(i), area_);
            ordered << button;
        }
        for (auto* b : buttons_)
            if (!ordered.contains(b)) {
                b->hide();  // at once: deleted later, it would sit at its old place for a frame
                b->deleteLater();
            }
        while (auto* item = flow_->takeAt(0))
            delete item;
        for (auto* b : ordered) {
            flow_->addWidget(b);
            b->sync();
            if (b == ordered.first())
                flow_->addWidget(more_);  // (after the library)
        }
        flow_->setOneRow(oneRow_);
        buttons_ = ordered;
        updateGeometry();
        // Lay the tabs out now, and the window around the strip (it may need another row),
        // so the next frame shows them in place: laid out later, new tabs were drawn
        // before they had a place, and the others where they were.
        if (auto* outer = parentWidget() ? parentWidget()->layout() : nullptr)
            outer->activate();
        layout()->activate();
        chooseShown();
        flow_->activate();
    }

protected:
    // One row at another width: other tabs fit.
    bool eventFilter(QObject* watched, QEvent* e) override
    {
        if (watched == area_ && e->type() == QEvent::Resize && oneRow_) {
            chooseShown();
            flow_->setGeometry(area_->rect());
        }
        return QWidget::eventFilter(watched, e);
    }

    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Window));
        p.setPen(palette().color(QPalette::Mid));
        p.drawLine(0, height() - 1, width(), height() - 1);
    }

private:
    void chooseShown()
    {
        QSet<TabButton*> shown(buttons_.begin(), buttons_.end());
        QList<QWidget*> left;
        int room = area_->width(), all = 0, n = int(buttons_.size());
        for (auto* b : buttons_)
            all += b->sizeHint().width();
        if (oneRow_ && n > 2 && all > room) {
            shown = {buttons_[0]};
            int used = buttons_[0]->sizeHint().width() + more_->sizeHint().width();
            // the one in front always, else the last; narrower when there is no room
            int kept = tabs_->currentIndex() > 0 && tabs_->currentIndex() < n ? tabs_->currentIndex() : n - 1;
            shown.insert(buttons_[kept]);
            used += buttons_[kept]->sizeHint().width();
            for (int i = n - 1; i > 0; --i) {
                if (i == kept)
                    continue;
                used += buttons_[i]->sizeHint().width();
                if (used > room)
                    break;
                shown.insert(buttons_[i]);
            }
            for (auto* b : buttons_)
                if (!shown.contains(b))
                    left << b->page();
        }
        more_->setPages(left);
        more_->setVisible(!left.isEmpty());
        for (auto* b : buttons_)
            b->setVisible(shown.contains(b));
    }

    QTabWidget* tabs_;
    MoreTabsButton* more_;
    bool oneRow_ = false;
    QWidget* area_;  // the tabs, in wrapping rows
    FlowLayout* flow_;
    QHBoxLayout* corner_;
    QList<TabButton*> buttons_;
    bool queued_ = false;
};

TabWidget::TabWidget(QWidget* parent) : QTabWidget(parent)
{
    strip_ = new TabStrip(this, parent);
    tabBar()->hide();
    // Hidden, QTabWidget still asks for the bar's minimum width, and macOS's bar (no scroll
    // buttons) is as wide as all its tabs: the window grew wider than the screen with each
    // tab and could not go full screen. With scroll buttons and elided titles it is narrow.
    tabBar()->setUsesScrollButtons(true);
    tabBar()->setElideMode(Qt::ElideRight);
    connect(this, &QTabWidget::currentChanged, strip_, &TabStrip::scheduleRefresh);
    connect(tabBar(), &QTabBar::tabMoved, strip_, &TabStrip::refresh);
}

QWidget* TabWidget::tabStrip() const { return strip_; }

void TabWidget::addStripCornerWidget(QWidget* widget) { strip_->addCornerWidget(widget); }

void TabWidget::tabTextsChanged() { strip_->scheduleRefresh(); }

void TabWidget::setOneRow(bool on) { strip_->setOneRow(on); }

bool TabWidget::isOneRow() const { return strip_->oneRow(); }

void TabWidget::tabInserted(int index)
{
    QTabWidget::tabInserted(index);
    tabBar()->hide();
    strip_->scheduleRefresh();
}

void TabWidget::tabRemoved(int index)
{
    QTabWidget::tabRemoved(index);
    strip_->scheduleRefresh();
}

} // namespace on::gui
