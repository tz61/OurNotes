#include "gui/note_outline.h"

#include <QAbstractTextDocumentLayout>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextEdit>

#include <algorithm>

#include "gui/common.h"
#include "gui/math_text.h"
#include "gui/theme.h"

namespace on::gui {

namespace {

constexpr int kLevel = Qt::UserRole + 1, kDrawn = Qt::UserRole + 2;

class HeadingRow : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override { return {10, option.fontMetrics.height() + 9}; }
    void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto& c = colors();
        const bool here = option.state & QStyle::State_Selected, over = option.state & QStyle::State_MouseOver;
        const int in = 12 + 14 * (index.data(kLevel).toInt() - 1);
        p->save();
        p->setRenderHint(QPainter::Antialiasing);
        if (over || here) {
            p->setPen(Qt::NoPen);
            p->setBrush(here ? c.tint : c.fill);
            p->drawRoundedRect(QRectF(option.rect).adjusted(4, 1, -4, -1), 6, 6);
        }
        p->setPen(here ? c.accent : over ? c.ink : c.soft);
        const auto r = option.rect.adjusted(in, 0, -10, 0);
        if (const auto drawn = index.data(kDrawn).toString(); !drawn.isEmpty())
            drawMathLine(p, r, drawn, option.font, p->pen().color(), option.widget ? option.widget->devicePixelRatioF() : 1);
        else
            p->drawText(r, Qt::AlignLeft | Qt::AlignVCenter, option.fontMetrics.elidedText(index.data().toString(), Qt::ElideRight, r.width()));
        p->restore();
    }
};

} // namespace

void showHeadings(QListWidget* list, const std::vector<NoteHeading>& headings)
{
    if (!dynamic_cast<HeadingRow*>(list->itemDelegate())) {
        list->setItemDelegate(new HeadingRow(list));
        list->setFrameShape(QFrame::NoFrame);
        list->setMouseTracking(true);
        list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        list->setCursor(Qt::PointingHandCursor);
    }
    int least = 6;
    for (auto& h : headings)
        least = std::min(least, h.level);
    list->clear();
    for (auto& h : headings) {
        auto* item = new QListWidgetItem(h.text, list);
        item->setData(kLevel, std::min(4, h.level - least + 1));
        item->setData(kDrawn, h.drawn);
        item->setToolTip(asPlainText(h.text));
    }
}

NoteOutline::NoteOutline(QTextEdit* edit, QWidget* parent) : QListWidget(parent), edit_(edit)
{
    setObjectName("noteOutline");
    setAccessibleName(tr("Contents"));
    showHeadings(this, {});
    setFocusPolicy(Qt::NoFocus);  // (the text cursor stays in the note)
    later_.setSingleShot(true);
    later_.setInterval(250);
    connect(&later_, &QTimer::timeout, this, &NoteOutline::look);
    connect(edit_->document(), &QTextDocument::contentsChanged, &later_, qOverload<>(&QTimer::start));
    connect(edit_->verticalScrollBar(), &QScrollBar::valueChanged, this, &NoteOutline::follow);
    connect(this, &QListWidget::itemClicked, this, [this](QListWidgetItem* i) { go(row(i)); });
}

QSize NoteOutline::sizeHint() const { return {fontMetrics().averageCharWidth() * 32, 200}; }

void NoteOutline::look()
{
    later_.stop();
    auto now = noteHeadings(edit_->document());
    const bool same = now.size() == headings_.size() &&
                      std::equal(now.begin(), now.end(), headings_.begin(), [](auto& a, auto& b) { return a.level == b.level && a.text == b.text && a.drawn == b.drawn; });
    headings_ = std::move(now);
    if (!same) {
        showHeadings(this, headings_);
        emit headingsChanged();
    }
    follow();
}

void NoteOutline::follow()
{
    if (headings_.empty())
        return;
    // (as they are now: a line typed above has moved them)
    const int top = edit_->verticalScrollBar()->value() + 40;
    auto* layout = edit_->document()->documentLayout();
    int here = 0;
    for (int i = 0; i < (int)headings_.size(); ++i) {
        const auto block = edit_->document()->findBlock(headings_[i].position);
        if (!block.isValid() || layout->blockBoundingRect(block).top() > top)
            break;
        here = i;
    }
    if (edit_->verticalScrollBar()->maximum() > 0 && edit_->verticalScrollBar()->value() >= edit_->verticalScrollBar()->maximum())
        here = std::max(here, currentRow());  // (at the end: the one that was gone to, though it cannot be at the top)
    if (here != currentRow())
        setCurrentRow(here);
}

void NoteOutline::go(int index)
{
    if (index < 0 || index >= (int)headings_.size())
        return;
    look();
    if (index >= (int)headings_.size())
        return;
    QTextCursor c(edit_->document());
    c.setPosition(headings_[index].position);
    edit_->setTextCursor(c);
    edit_->verticalScrollBar()->setValue(int(headings_[index].y) - (index ? 2 : 1000));
    setCurrentRow(index);
    edit_->setFocus();
}

} // namespace on::gui
