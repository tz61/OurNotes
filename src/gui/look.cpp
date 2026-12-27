#include "gui/look.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QStyleOption>
#include <QTextEdit>
#include <QTreeView>
#include <QtMath>

#include "gui/theme.h"

namespace on::gui {

namespace {

double radius(double usual) { return currentTheme() == Theme::Hud ? 2 : usual; }

QColor with(QColor c, double alpha)
{
    c.setAlphaF(float(c.alphaF() * alpha));
    return c;
}

QColor mixed(const QColor& a, const QColor& b, double part)
{
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * part), float(a.greenF() + (b.greenF() - a.greenF()) * part),
                            float(a.blueF() + (b.blueF() - a.blueF()) * part));
}

// A line's width that is whole pixels of the screen at any scale, and an outline on them:
// thin lines are not smeared over two at 150 %.
double hairline(const QPainter* p)
{
    double scale = std::max(1.0, p->device() ? p->device()->devicePixelRatio() : 1.0);
    return std::max(1.0, std::floor(scale)) / scale;
}

QRectF onPixels(const QPainter* p, const QRectF& r)
{
    const auto toScreen = p->deviceTransform();  // (with the widget's place in its window)
    if (toScreen.type() > QTransform::TxScale)
        return r;
    const auto s = toScreen.mapRect(r);
    return toScreen.inverted().mapRect(QRectF(QPointF(std::round(s.left()), std::round(s.top())),
                                              QPointF(std::round(s.right()), std::round(s.bottom()))));
}

// Where the square or circle of a check box or radio button is: in the middle of its place and
// not over its edge, where it would be cut off. (QRect::center() is half a point too far left.)
QRectF squareIn(const QPainter* p, const QRect& place)
{
    const double side = std::min(place.width(), place.height());
    QRectF r(0, 0, side, side);
    r.moveCenter(QRectF(place).center());
    return onPixels(p, r);
}

void box(QPainter* p, const QRectF& rect, const QBrush& fill, const QColor& border, double corner, double width = 0)
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    double w = width > 0 ? width : hairline(p);
    auto r = onPixels(p, rect);
    if (border.alpha() > 0) {
        r.adjust(w / 2, w / 2, -w / 2, -w / 2);
        p->setPen(QPen(border, w));
    } else {
        p->setPen(Qt::NoPen);
    }
    p->setBrush(fill);
    p->drawRoundedRect(r, corner, corner);
    p->restore();
}

void line(QPainter* p, const QRectF& along, const QColor& color)
{
    auto r = onPixels(p, along);
    double h = hairline(p);
    if (along.width() > along.height())
        r.setHeight(h);
    else
        r.setWidth(h);
    p->fillRect(r, color);
}

// "v", turned: 0 down, 1 left, 2 up, 3 right
void chevron(QPainter* p, const QPointF& center, double size, int turned, const QColor& color, double width = 1.5)
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->translate(center);
    p->rotate(turned * 90);
    p->setPen(QPen(color, width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    p->drawPolyline(QPolygonF{{-size, -size / 2}, {0, size / 2}, {size, -size / 2}});
    p->restore();
}

void check(QPainter* p, const QRectF& r, const QColor& color)
{
    p->save();
    p->setRenderHint(QPainter::Antialiasing);
    p->setPen(QPen(color, r.width() * 0.13, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    p->setBrush(Qt::NoBrush);
    auto at = [&](double x, double y) { return QPointF(r.left() + x * r.width(), r.top() + y * r.height()); };
    p->drawPolyline(QPolygonF{at(0.24, 0.53), at(0.43, 0.71), at(0.77, 0.32)});
    p->restore();
}

// The button that a dialog is about: its default one, in the row at its foot, and not Close or
// Cancel. (Any other button of a dialog is "the default" too while it has the focus.)
bool isMain(const QStyleOptionButton* o, const QWidget* w)
{
    if (!o || !(o->features & QStyleOptionButton::DefaultButton) || (o->features & QStyleOptionButton::Flat) ||
        !(o->state & QStyle::State_Enabled))
        return false;
    auto* row = w ? qobject_cast<const QDialogButtonBox*>(w->parentWidget()) : nullptr;
    auto* button = qobject_cast<const QAbstractButton*>(w);
    return row && button && row->buttonRole(const_cast<QAbstractButton*>(button)) != QDialogButtonBox::RejectRole;
}

// What a scroll bar's slider can move in, and where it is
QRect slider(const QStyleOptionSlider* o, int least)
{
    bool lying = o->orientation == Qt::Horizontal;
    int length = lying ? o->rect.width() : o->rect.height(), range = o->maximum - o->minimum;
    int size = length;
    if (range > 0) {
        size = int(qint64(o->pageStep) * length / (qint64(range) + o->pageStep));
        size = std::min(length, std::max(size, least));
    }
    int start = QStyle::sliderPositionFromValue(o->minimum, o->maximum, o->sliderPosition, length - size, o->upsideDown);
    return lying ? QRect(o->rect.left() + start, o->rect.top(), size, o->rect.height())
                 : QRect(o->rect.left(), o->rect.top() + start, o->rect.width(), size);
}

} // namespace

Look::Look() : QProxyStyle(QStringLiteral("Fusion")) { setObjectName(QStringLiteral("ournotes")); }

void Look::polish(QWidget* widget)
{
    QProxyStyle::polish(widget);
    if (auto* view = qobject_cast<QAbstractItemView*>(widget))
        view->viewport()->setAttribute(Qt::WA_Hover);  // (the row the pointer is over)
}

void Look::drawPrimitive(PrimitiveElement element, const QStyleOption* o, QPainter* p, const QWidget* w) const
{
    const auto& c = colors();
    const bool enabled = o->state & State_Enabled, hover = enabled && (o->state & State_MouseOver),
               down = o->state & State_Sunken, on = o->state & State_On;
    switch (element) {
    case PE_FrameDefaultButton:
    case PE_FrameStatusBarItem: return;
    case PE_PanelButtonBevel:
    case PE_PanelButtonCommand: {
        auto* button = qstyleoption_cast<const QStyleOptionButton*>(o);
        if (button && (button->features & QStyleOptionButton::Flat)) {
            if (hover || down || on)
                box(p, o->rect, c.fill, Qt::transparent, radius(6));
            return;
        }
        if (isMain(button, w)) {
            box(p, o->rect, down ? mixed(c.accent, c.ink, 0.18) : hover ? mixed(c.accent, c.paper, 0.12) : c.accent,
                Qt::transparent, radius(6));
            return;
        }
        QColor fill = !enabled ? mixed(c.raised, c.sheet, 0.7) : down || on ? c.fill : hover ? mixed(c.raised, c.fill, 0.6) : c.raised;
        bool written = enabled && (o->state & State_HasFocus) && (o->state & State_KeyboardFocusChange);
        box(p, o->rect, fill, written ? c.accent : enabled ? c.border : with(c.border, 0.6), radius(6));
        return;
    }
    case PE_PanelButtonTool:
        if (on)
            box(p, o->rect, c.tint, Qt::transparent, radius(6));
        if (down || hover)
            box(p, o->rect, on ? c.tint : down ? mixed(c.fill, c.border, 0.6) : c.fill, Qt::transparent, radius(6));
        else if (!on && !(o->state & State_AutoRaise))
            box(p, o->rect, c.raised, c.border, radius(6));
        return;
    case PE_PanelLineEdit:
    case PE_FrameLineEdit: {
        // (inside a list of choices or a number's field, that one draws it)
        if (w && (qobject_cast<QComboBox*>(w->parentWidget()) || qobject_cast<QAbstractSpinBox*>(w->parentWidget())))
            return;
        auto* frame = qstyleoption_cast<const QStyleOptionFrame*>(o);
        bool framed = frame && frame->lineWidth > 0, writes = (o->state & State_HasFocus) && enabled;
        box(p, o->rect, o->palette.brush(QPalette::Base),
            writes ? c.accent : framed ? c.border : QColor(Qt::transparent), radius(framed ? 6 : 4), writes ? 1.5 : 0);
        return;
    }
    case PE_Frame: {
        auto* frame = qstyleoption_cast<const QStyleOptionFrame*>(o);
        if (frame && frame->lineWidth <= 0)
            return;
        // (a text's own ground is outline enough, as a field's is)
        bool text = qobject_cast<const QPlainTextEdit*>(w) || qobject_cast<const QTextEdit*>(w);
        box(p, o->rect, Qt::NoBrush, !text ? c.border : (o->state & State_HasFocus) ? c.accent : w->palette().color(QPalette::Base), 0);
        return;
    }
    case PE_FrameFocusRect:
        if (!(o->state & State_KeyboardFocusChange))
            return;  // (come to with the mouse)
        box(p, QRectF(o->rect).adjusted(0.5, 0.5, -0.5, -0.5), Qt::NoBrush,
            with(c.accent, qobject_cast<const QAbstractItemView*>(w) ? 0.35 : 0.55), radius(4));
        return;
    case PE_PanelMenu: box(p, o->rect, c.raised, c.border, 0); return;  // (Fusion's has no width for a frame)
    case PE_FrameMenu: box(p, o->rect, Qt::NoBrush, c.border, 0); return;
    case PE_PanelMenuBar: return;
    case PE_PanelTipLabel: box(p, o->rect, o->palette.brush(QPalette::ToolTipBase), c.border, 0); return;
    case PE_PanelItemViewItem:
        if (hover && !(o->state & State_Selected))
            p->fillRect(o->rect, with(c.ink, 0.05));
        break;
    case PE_IndicatorBranch:
        if (o->state & State_Children)
            chevron(p, QRectF(o->rect).center(), 3.5, o->state & State_Open ? 0 : o->direction == Qt::RightToLeft ? 1 : 3,
                    hover ? c.ink : c.faint);
        return;
    case PE_IndicatorCheckBox:
    case PE_IndicatorItemViewItemCheck: {
        const auto r = squareIn(p, o->rect);
        const double side = r.width();
        bool some = o->state & State_NoChange;
        if (on || some) {
            box(p, r, enabled ? c.accent : c.border, Qt::transparent, radius(4));
            if (on)
                check(p, r, c.overAccent);
            else
                p->fillRect(QRectF(r.left() + side * 0.25, r.center().y() - side * 0.07, side * 0.5, side * 0.14), c.overAccent);
        } else {
            box(p, r, enabled ? hover ? c.fill : c.raised : c.sheet, mixed(c.border, c.ink, enabled ? 0.25 : 0), radius(4));
        }
        return;
    }
    case PE_IndicatorRadioButton: {
        const auto r = squareIn(p, o->rect);
        const double side = r.width();
        box(p, r, on ? enabled ? c.accent : c.border : c.raised, on ? QColor(Qt::transparent) : mixed(c.border, c.ink, 0.25), side / 2);
        if (on)
            box(p, r.adjusted(side * 0.32, side * 0.32, -side * 0.32, -side * 0.32), c.overAccent, Qt::transparent, side);
        return;
    }
    case PE_IndicatorArrowDown:
    case PE_IndicatorArrowLeft:
    case PE_IndicatorArrowUp:
    case PE_IndicatorArrowRight: {
        int turned = element == PE_IndicatorArrowDown ? 0 : element == PE_IndicatorArrowLeft ? 1 : element == PE_IndicatorArrowUp ? 2 : 3;
        double size = std::clamp(std::min(o->rect.width(), o->rect.height()) * 0.3, 2.0, 4.0);
        chevron(p, QRectF(o->rect).center(), size, turned, enabled ? c.soft : c.border, size < 3 ? 1.2 : 1.5);
        return;
    }
    case PE_IndicatorHeaderArrow:
        if (auto* header = qstyleoption_cast<const QStyleOptionHeader*>(o); header && header->sortIndicator != QStyleOptionHeader::None)
            chevron(p, QRectF(o->rect).center(), 3.2, header->sortIndicator == QStyleOptionHeader::SortUp ? 2 : 0, c.accent);
        return;
    case PE_FrameTabWidget:
        line(p, QRectF(o->rect.left(), o->rect.top(), o->rect.width(), 1), c.border);
        return;
    case PE_FrameTabBarBase: return;
    case PE_FrameGroupBox: box(p, o->rect, with(c.raised, 0.5), c.border, radius(8)); return;
    case PE_IndicatorToolBarSeparator:
        line(p, QRectF(o->rect.center().x(), o->rect.top() + 5, 1, o->rect.height() - 10), c.border);
        return;
    default: break;
    }
    QProxyStyle::drawPrimitive(element, o, p, w);
}

void Look::drawControl(ControlElement element, const QStyleOption* o, QPainter* p, const QWidget* w) const
{
    const auto& c = colors();
    const bool enabled = o->state & State_Enabled, hover = enabled && (o->state & State_MouseOver),
               selected = o->state & State_Selected;
    switch (element) {
    case CE_PushButtonLabel:
        if (auto* button = qstyleoption_cast<const QStyleOptionButton*>(o);
            isMain(button, w)) {
            QStyleOptionButton mine(*button);
            mine.palette.setColor(QPalette::ButtonText, c.overAccent);
            QProxyStyle::drawControl(element, &mine, p, w);
            return;
        }
        break;
    case CE_HeaderSection:
    case CE_HeaderEmptyArea: {
        p->fillRect(o->rect, o->state & State_Sunken ? c.fill : o->palette.color(QPalette::Base));
        QRectF r(o->rect);
        line(p, QRectF(r.left(), r.bottom() - 1, r.width(), 1), c.border);
        if (element == CE_HeaderSection)
            line(p, QRectF(r.right() - 1, r.top() + 5, 1, r.height() - 10), c.border);
        return;
    }
    case CE_HeaderLabel:
        if (auto* header = qstyleoption_cast<const QStyleOptionHeader*>(o)) {
            QStyleOptionHeaderV2 mine;
            if (auto* v2 = qstyleoption_cast<const QStyleOptionHeaderV2*>(o))
                mine = *v2;
            else
                static_cast<QStyleOptionHeader&>(mine) = *header;
            mine.palette.setColor(QPalette::ButtonText, c.soft);
            QProxyStyle::drawControl(element, &mine, p, w);
            return;
        }
        break;
    case CE_Splitter:
        if (hover || (o->state & State_Sunken)) {
            QRectF r(o->rect);
            bool upright = r.width() < r.height();
            p->fillRect(upright ? QRectF(r.center().x() - 1, r.top(), 2, r.height()) : QRectF(r.left(), r.center().y() - 1, r.width(), 2),
                        with(c.accent, 0.7));
        }
        return;
    case CE_TabBarTabShape:
        if (auto* tab = qstyleoption_cast<const QStyleOptionTab*>(o)) {
            QRectF r(tab->rect);
            if (hover && !selected)
                box(p, r.adjusted(2, 3, -2, -3), c.fill, Qt::transparent, radius(6));
            if (selected)
                box(p, QRectF(r.left() + 8, r.bottom() - 2.5, r.width() - 16, 2.5), c.accent, Qt::transparent, 1.2);
            return;
        }
        break;
    case CE_TabBarTabLabel:
        if (auto* tab = qstyleoption_cast<const QStyleOptionTab*>(o); tab && !selected && enabled) {
            QStyleOptionTab mine(*tab);
            mine.palette.setColor(QPalette::WindowText, c.soft);
            QProxyStyle::drawControl(element, &mine, p, w);
            return;
        }
        break;
    case CE_MenuBarEmptyArea: p->fillRect(o->rect, o->palette.window()); return;
    case CE_MenuBarItem:
        if (auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(o)) {
            p->fillRect(o->rect, o->palette.window());
            if (enabled && (selected || (o->state & State_Sunken)))
                box(p, QRectF(o->rect).adjusted(1, 1, -1, -1), c.fill, Qt::transparent, radius(6));
            int flags = Qt::AlignCenter | Qt::TextDontClip | Qt::TextSingleLine |
                        (proxy()->styleHint(SH_UnderlineShortcut, o, w) ? Qt::TextShowMnemonic : Qt::TextHideMnemonic);
            proxy()->drawItemText(p, item->rect, flags, item->palette, enabled, item->text, QPalette::WindowText);
            return;
        }
        break;
    case CE_MenuItem:
        if (auto* item = qstyleoption_cast<const QStyleOptionMenuItem*>(o)) {
            if (item->menuItemType == QStyleOptionMenuItem::Separator && item->text.isEmpty()) {
                line(p, QRectF(o->rect.left() + 8, o->rect.center().y(), o->rect.width() - 16, 1), c.border);
                return;
            }
            if (selected && enabled) {
                box(p, o->rect, c.tint, Qt::transparent, radius(5));
                QStyleOptionMenuItem mine(*item);
                mine.state &= ~State_Selected;
                QProxyStyle::drawControl(element, &mine, p, w);
                return;
            }
        }
        break;
    case CE_ToolBar: p->fillRect(o->rect, o->palette.window()); return;
    case CE_ShapedFrame:
        if (auto* frame = qstyleoption_cast<const QStyleOptionFrame*>(o)) {
            if (frame->frameShape == QFrame::HLine) {
                line(p, QRectF(o->rect.left(), o->rect.center().y(), o->rect.width(), 1), c.border);
                return;
            }
            if (frame->frameShape == QFrame::VLine) {
                line(p, QRectF(o->rect.center().x(), o->rect.top(), 1, o->rect.height()), c.border);
                return;
            }
        }
        break;
    case CE_SizeGrip: return;
    default: break;
    }
    QProxyStyle::drawControl(element, o, p, w);
}

void Look::drawComplexControl(ComplexControl control, const QStyleOptionComplex* o, QPainter* p, const QWidget* w) const
{
    const auto& c = colors();
    const bool enabled = o->state & State_Enabled, hover = enabled && (o->state & State_MouseOver),
               writes = enabled && (o->state & State_HasFocus);
    switch (control) {
    case CC_ToolButton:
        // One that opens a menu has a short line under its icon, wider under the pointer; not an
        // arrow over the icon's corner. (One of dots only says so by itself.)
        if (auto* button = qstyleoption_cast<const QStyleOptionToolButton*>(o);
            button && (button->features & QStyleOptionToolButton::HasMenu) &&
            !(button->features & QStyleOptionToolButton::MenuButtonPopup)) {
            QStyleOptionToolButton mine(*button);
            mine.features &= ~(QStyleOptionToolButton::HasMenu | QStyleOptionToolButton::PopupDelay);
            mine.subControls &= ~SC_ToolButtonMenu;
            QProxyStyle::drawComplexControl(control, &mine, p, w);
            if (w && w->property("menuUnmarked").toBool())
                return;
            bool held = enabled && (o->state & State_Sunken);
            double wide = hover || held ? 14 : 8, high = 2;
            QRectF r(o->rect);
            box(p, QRectF(r.center().x() - wide / 2, r.bottom() - high - 0.5, wide, high),
                !enabled ? c.border : hover || held ? c.accent : c.faint, Qt::transparent, high / 2);
            return;
        }
        break;
    case CC_ScrollBar:
        if (auto* bar = qstyleoption_cast<const QStyleOptionSlider*>(o)) {
            // on the ground of what it scrolls
            const QWidget* box_ = w ? w->parentWidget() : nullptr;
            auto* area = box_ ? qobject_cast<const QAbstractScrollArea*>(box_->parentWidget()) : nullptr;
            p->fillRect(o->rect, area && area->property("onDesk").toBool() ? c.desk
                                 : area && area->viewport() ? area->viewport()->palette().color(area->viewport()->backgroundRole())
                                                          : o->palette.color(QPalette::Window));
            if (bar->maximum <= bar->minimum)
                return;
            QRectF s = proxy()->subControlRect(control, o, SC_ScrollBarSlider, w);
            bool held = (o->activeSubControls & SC_ScrollBarSlider) && (o->state & State_Sunken);
            double edge = hover || held ? 2 : 3;
            s.adjust(edge, edge, -edge, -edge);
            box(p, s, with(c.ink, held ? 0.55 : hover ? 0.4 : 0.22), Qt::transparent, std::min(s.width(), s.height()) / 2);
            return;
        }
        break;
    case CC_ComboBox:
        if (auto* combo = qstyleoption_cast<const QStyleOptionComboBox*>(o)) {
            if (combo->frame || !combo->editable) {
                QColor fill = combo->editable ? o->palette.color(QPalette::Base)
                              : !enabled      ? mixed(c.raised, c.sheet, 0.7)
                              : hover         ? mixed(c.raised, c.fill, 0.6)
                                              : c.raised;
                box(p, o->rect, fill, writes ? c.accent : c.border, radius(6), writes ? 1.5 : 0);
            }
            QRectF arrow = proxy()->subControlRect(control, o, SC_ComboBoxArrow, w);
            chevron(p, arrow.center(), 3.5, 0, enabled ? c.soft : c.border);
            return;
        }
        break;
    case CC_SpinBox:
        if (auto* spin = qstyleoption_cast<const QStyleOptionSpinBox*>(o)) {
            if (spin->frame)
                box(p, o->rect, o->palette.brush(QPalette::Base), writes ? c.accent : c.border, radius(6), writes ? 1.5 : 0);
            if (spin->buttonSymbols != QAbstractSpinBox::NoButtons) {
                bool up = spin->stepEnabled & QAbstractSpinBox::StepUpEnabled, down = spin->stepEnabled & QAbstractSpinBox::StepDownEnabled;
                for (auto [sub, turned, can] : {std::tuple{SC_SpinBoxUp, 2, up}, std::tuple{SC_SpinBoxDown, 0, down}}) {
                    QRectF r = proxy()->subControlRect(control, o, sub, w);
                    if (can && enabled && (o->activeSubControls & sub))
                        box(p, r.adjusted(1, 1, -2, -1), c.fill, Qt::transparent, radius(4));
                    chevron(p, r.center(), 2.8, turned, can && enabled ? c.soft : c.border, 1.3);
                }
            }
            return;
        }
        break;
    case CC_Slider:
        if (auto* s = qstyleoption_cast<const QStyleOptionSlider*>(o)) {
            QRectF handle = proxy()->subControlRect(control, o, SC_SliderHandle, w), r(o->rect);
            bool lying = s->orientation == Qt::Horizontal;
            QPointF at = handle.center();
            QRectF groove = lying ? QRectF(r.left() + 4, at.y() - 1.5, r.width() - 8, 3) : QRectF(at.x() - 1.5, r.top() + 4, 3, r.height() - 8);
            box(p, groove, with(c.ink, 0.18), Qt::transparent, 1.5);
            QRectF done = groove;
            if (lying)
                s->upsideDown ? done.setLeft(at.x()) : done.setRight(at.x());
            else
                s->upsideDown ? done.setTop(at.y()) : done.setBottom(at.y());
            if (enabled)
                box(p, done, c.accent, Qt::transparent, 1.5);
            double size = std::min({handle.width(), handle.height(), 14.0});
            box(p, QRectF(at.x() - size / 2, at.y() - size / 2, size, size), enabled ? c.dark ? c.accent : QColor(Qt::white) : c.border,
                c.dark ? QColor(Qt::transparent) : writes || hover ? c.accent : mixed(c.border, c.ink, 0.3), size / 2, 1);
            return;
        }
        break;
    default: break;
    }
    QProxyStyle::drawComplexControl(control, o, p, w);
}

QRect Look::subControlRect(ComplexControl control, const QStyleOptionComplex* o, SubControl sub, const QWidget* w) const
{
    auto* bar = control == CC_ScrollBar ? qstyleoption_cast<const QStyleOptionSlider*>(o) : nullptr;
    if (!bar)
        return QProxyStyle::subControlRect(control, o, sub, w);
    // no arrows at its ends: all of it is for the slider
    const QRect s = slider(bar, proxy()->pixelMetric(PM_ScrollBarSliderMin, o, w)), all = o->rect;
    const bool lying = bar->orientation == Qt::Horizontal;
    QRect r;
    switch (sub) {
    case SC_ScrollBarSlider: r = s; break;
    case SC_ScrollBarGroove: r = all; break;
    case SC_ScrollBarSubPage:
        r = lying ? QRect(all.left(), all.top(), s.left() - all.left(), all.height())
                  : QRect(all.left(), all.top(), all.width(), s.top() - all.top());
        break;
    case SC_ScrollBarAddPage:
        r = lying ? QRect(QPoint(s.right() + 1, all.top()), all.bottomRight()) : QRect(QPoint(all.left(), s.bottom() + 1), all.bottomRight());
        break;
    default: return {};
    }
    return visualRect(o->direction, all, r);
}

int Look::pixelMetric(PixelMetric metric, const QStyleOption* o, const QWidget* w) const
{
    switch (metric) {
    case PM_ScrollBarExtent: return 12;
    case PM_ScrollBarSliderMin: return 36;
    case PM_ScrollView_ScrollBarSpacing: return 0;
    case PM_TabBarTabShiftHorizontal:
    case PM_TabBarTabShiftVertical:
    case PM_TabBarTabOverlap:
    case PM_ButtonShiftHorizontal:
    case PM_ButtonShiftVertical: return 0;
    case PM_MenuHMargin:
    case PM_MenuVMargin: return 4;
    case PM_IndicatorWidth:
    case PM_IndicatorHeight:
    case PM_ExclusiveIndicatorWidth:
    case PM_ExclusiveIndicatorHeight: return 16;
    default: return QProxyStyle::pixelMetric(metric, o, w);
    }
}

int Look::styleHint(StyleHint hint, const QStyleOption* o, const QWidget* w, QStyleHintReturn* returned) const
{
    switch (hint) {
    case SH_EtchDisabledText:
    case SH_DialogButtonBox_ButtonsHaveIcons: return 0;
#ifdef Q_OS_MACOS
    case SH_UnderlineShortcut: return 0;  // (no Mac program shows them)
#endif
    default: return QProxyStyle::styleHint(hint, o, w, returned);
    }
}

QSize Look::sizeFromContents(ContentsType type, const QStyleOption* o, const QSize& contents, const QWidget* w) const
{
    QSize size = QProxyStyle::sizeFromContents(type, o, contents, w);
    if (type == CT_ItemViewItem && qobject_cast<const QTreeView*>(w))
        size.rheight() += 5;  // (rows with some room)
    if (type == CT_HeaderSection)
        size.rheight() += 4;
    if (type == CT_PushButton || type == CT_ComboBox)
        size.setHeight(std::max(size.height(), 28));
    return size;
}

} // namespace on::gui
