#include "mobile/page_items.h"

#include <QQuickWindow>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGSimpleRectNode>
#include <QSGSimpleTextureNode>

#include <cmath>

#include "gui/app_context.h"
#include "gui/theme.h"

namespace on::mobile {

namespace {

struct PageNode : QSGNode {
    QSGSimpleRectNode paper;
    QSGSimpleTextureNode* image = nullptr;
    QSGSimpleTextureNode* detail = nullptr;
    QRectF detailPlace;
    QSGSimpleRectNode tone;  // over it all: light paper darker, dark paper lighter

    PageNode()
    {
        paper.setFlag(OwnedByParent, false);
        appendChildNode(&paper);
        tone.setFlag(OwnedByParent, false);
        appendChildNode(&tone);
    }
    ~PageNode() override { removeAllChildNodes(); delete image; delete detail; }

    void set(QSGSimpleTextureNode*& node, QQuickWindow* window, const QImage& from)
    {
        if (from.isNull()) {
            if (node) {
                removeChildNode(node);
                delete node;
                node = nullptr;
            }
            return;
        }
        auto* texture = window->createTextureFromImage(from, QQuickWindow::TextureIsOpaque);
        if (!node) {
            node = new QSGSimpleTextureNode;
            node->setFlag(OwnedByParent, false);
            node->setOwnsTexture(true);
            node->setFiltering(QSGTexture::Linear);
            node->setTexture(texture);
            node->setRect(0, 0, 1, 1);
            if (node == image)
                insertChildNodeAfter(node, &paper);
            else
                insertChildNodeBefore(node, &tone);
        } else {
            node->setTexture(texture);
        }
    }
};

} // namespace

PageItem::PageItem(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    if (auto* ctx = gui::AppContext::tryGet())
        connect(ctx, &gui::AppContext::pageToneChanged, this, &QQuickItem::update);
}

void PageItem::setReader(Reader* reader)
{
    if (reader == reader_)
        return;
    if (reader_)
        reader_->disconnect(this);
    reader_ = reader;
    if (reader_) {
        auto redraw = [this](bool small, int page) {
            if (small == small_ && (page < 0 || page == page_)) {
                changed_ = true;
                update();
            }
        };
        connect(reader_, &Reader::pageChanged, this, [redraw](int page) { redraw(false, page); });
        connect(reader_, &Reader::smallChanged, this, [redraw](int page) { redraw(true, page); });
    }
    changed_ = true;
    update();
    emit readerChanged();
}

void PageItem::setPage(int page)
{
    if (page == page_)
        return;
    page_ = page;
    changed_ = true;
    update();
    emit pageChanged();
}

void PageItem::geometryChange(const QRectF& now, const QRectF& before)
{
    QQuickItem::geometryChange(now, before);
    if (now.size() != before.size())
        update();
}

QSGNode* PageItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    auto* node = static_cast<PageNode*>(old);
    if (!node) {
        node = new PageNode;
        changed_ = true;
    }
    node->paper.setRect(boundingRect());
    node->paper.setColor(reader_ && reader_->dark() ? gui::darkPageColor() : QColor(Qt::white));
    if (changed_ && reader_ && page_ >= 0 && page_ < reader_->pageCount()) {
        node->set(node->image, window(), small_ ? reader_->smallImage(page_) : reader_->pageImage(page_));
        if (!small_)
            node->set(node->detail, window(), reader_->detailImage(page_, &node->detailPlace));
        changed_ = false;
    }
    if (node->image)
        node->image->setRect(boundingRect());
    if (node->detail && reader_ && page_ >= 0 && page_ < reader_->pageCount()) {
        qreal s = width() / reader_->places()[page_].width();
        node->detail->setRect(QRectF(node->detailPlace.topLeft() * s, node->detailPlace.size() * s));
    }
    // What the desktop does by multiplying light pages with a gray, and by screening dark ones
    // with it: black, or white, over them as thick as that
    const bool dark = reader_ && reader_->dark();
    const double gray = gui::pageToneColor(dark, gui::pageTone(dark)).redF();
    QColor over(dark ? Qt::white : Qt::black);
    over.setAlphaF(float(dark ? gray : 1 - gray));
    node->tone.setRect(over.alpha() > 0 ? boundingRect() : QRectF());
    node->tone.setColor(over);
    return node;
}

StrokeItem::StrokeItem(QQuickItem* parent) : QQuickItem(parent)
{
    setFlag(ItemHasContents);
    connect(this, &StrokeItem::changed, this, &QQuickItem::update);
}

void StrokeItem::setReader(Reader* reader)
{
    if (reader == reader_)
        return;
    if (reader_)
        reader_->disconnect(this);
    reader_ = reader;
    if (reader_)
        connect(reader_, &Reader::strokeChanged, this, &QQuickItem::update);
    emit changed();
}

// Each piece a quad, each point a disc (round ends and joints).
QSGNode* StrokeItem::updatePaintNode(QSGNode* old, UpdatePaintNodeData*)
{
    if (!reader_ || reader_->stroke().isEmpty()) {
        delete old;
        return nullptr;
    }
    constexpr int kSides = 8;
    auto& line = reader_->stroke();
    int vertices = int((line.size() - 1) * 6 + line.size() * kSides * 3);
    auto* node = static_cast<QSGGeometryNode*>(old);
    if (!node) {
        node = new QSGGeometryNode;
        auto* geometry = new QSGGeometry(QSGGeometry::defaultAttributes_Point2D(), vertices);
        geometry->setDrawingMode(QSGGeometry::DrawTriangles);
        node->setGeometry(geometry);
        node->setFlag(QSGNode::OwnsGeometry);
        node->setMaterial(new QSGFlatColorMaterial);
        node->setFlag(QSGNode::OwnsMaterial);
    } else {
        node->geometry()->allocate(vertices);
    }
    static_cast<QSGFlatColorMaterial*>(node->material())->setColor(QColor(reader_->color()));
    auto* v = node->geometry()->vertexDataAsPoint2D();
    auto put = [&](QPointF p) { (v++)->set((float)p.x(), (float)p.y()); };
    qreal half = std::max(0.5, reader_->strokeWidth() * zoom_ / 2);
    auto at = [&](qsizetype i) { return origin_ + line[i] * zoom_; };
    for (qsizetype i = 0; i < line.size(); ++i) {
        QPointF p = at(i);
        for (int k = 0; k < kSides; ++k) {
            qreal a = 2 * M_PI * k / kSides, b = 2 * M_PI * (k + 1) / kSides;
            put(p);
            put(p + half * QPointF(std::cos(a), std::sin(a)));
            put(p + half * QPointF(std::cos(b), std::sin(b)));
        }
        if (i == 0)
            continue;
        QPointF q = at(i - 1), d = p - q;
        qreal l = std::hypot(d.x(), d.y());
        QPointF n = l > 0 ? QPointF(-d.y(), d.x()) / l * half : QPointF();
        put(q + n), put(q - n), put(p + n);
        put(p + n), put(q - n), put(p - n);
    }
    node->markDirty(QSGNode::DirtyGeometry | QSGNode::DirtyMaterial);
    return node;
}

} // namespace on::mobile
