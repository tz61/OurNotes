#include "mobile/page_items.h"

#include <QQuickWindow>
#include <QRegion>
#include <QSGFlatColorMaterial>
#include <QSGGeometryNode>
#include <QSGSimpleRectNode>
#include <QSGSimpleTextureNode>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <vector>

#include "gui/app_context.h"
#include "gui/page_colors.h"
#include "gui/theme.h"

namespace on::mobile {

namespace {

std::atomic<qint64> g_textureBytes{0};

// (Nodes whose children come and go are transform nodes: Qt's software renderer, of the tests,
// would place a child added to a plain one as if the page were at the window's corner.)

// A colour over a part of the page, but for the photos on it
struct VeilNode : QSGTransformNode {
    void set(const QRectF& over, const QColor& color, const std::vector<QRectF>& photos)
    {
        if (over == over_ && color == color_ && photos == photos_)
            return;
        over_ = over;
        color_ = color;
        photos_ = photos;
        while (auto* child = firstChild()) {
            removeChildNode(child);
            delete child;
        }
        if (over.isEmpty() || color.alpha() == 0)
            return;
        if (photos.empty()) {
            appendChildNode(new QSGSimpleRectNode(over, color));
            return;
        }
        constexpr int finer = 4;  // (parts of a pixel)
        auto whole = [](const QRectF& r) { return QRectF(r.topLeft() * finer, r.size() * finer).toRect(); };
        QRegion rest(whole(over));
        for (auto& photo : photos)
            rest -= whole(photo);
        for (const QRect& r : rest)
            appendChildNode(new QSGSimpleRectNode(QRectF(QPointF(r.topLeft()) / finer, QSizeF(r.size()) / finer), color));
    }

private:
    QRectF over_;
    QColor color_;
    std::vector<QRectF> photos_;
};

struct PageNode : QSGTransformNode {
    QSGSimpleRectNode paper;
    QSGSimpleTextureNode* image = nullptr;
    QSGSimpleTextureNode* detail = nullptr;
    QRectF detailPlace;
    qint64 imageBytes = 0, detailBytes = 0;  // of the two textures
    // over each: until it is there in the brightness chosen since (gui::toneVeil)
    VeilNode veil, detailVeil;

    PageNode()
    {
        paper.setFlag(OwnedByParent, false);
        appendChildNode(&paper);
        veil.setFlag(OwnedByParent, false);
        appendChildNode(&veil);
        detailVeil.setFlag(OwnedByParent, false);
        appendChildNode(&detailVeil);
    }
    ~PageNode() override
    {
        removeAllChildNodes();
        drop(image);
        drop(detail);
    }
    void drop(QSGSimpleTextureNode*& node)
    {
        count(node, 0);
        delete node;
        node = nullptr;
    }
    void count(QSGSimpleTextureNode*& node, qint64 bytes)
    {
        auto& had = &node == &image ? imageBytes : detailBytes;
        g_textureBytes += bytes - had;
        had = bytes;
    }

    void set(QSGSimpleTextureNode*& node, QQuickWindow* window, const QImage& from)
    {
        if (from.isNull()) {
            if (node) {
                removeChildNode(node);
                drop(node);
            }
            return;
        }
        auto* texture = window->createTextureFromImage(from, QQuickWindow::TextureIsOpaque);
        count(node, qint64(from.width()) * from.height() * 4);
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
                insertChildNodeBefore(node, &detailVeil);
        } else {
            node->setTexture(texture);
        }
    }
};

} // namespace

qint64 PageItem::textureBytes() { return g_textureBytes; }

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
        auto redraw = [this](bool mine, int page) {
            if (mine && (page < 0 || page == page_)) {
                changed_ = true;
                update();
            }
        };
        connect(reader_, &Reader::pageChanged, this, [this, redraw](int page) { redraw(!small_ && !glance_, page); });
        connect(reader_, &Reader::smallChanged, this, [this, redraw](int page) { redraw(small_, page); });
        connect(reader_, &Reader::glanceChanged, this, [this, redraw](int page) { redraw(glance_, page); });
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
    const bool dark = reader_ && reader_->dark();
    const int tone = gui::pageTone(dark);
    node->paper.setColor(gui::pageToneColor(dark, tone));
    if (changed_ && reader_ && page_ >= 0 && page_ < reader_->pageCount()) {
        const bool away = !small_ && !glance_ && reader_->away();
        node->set(node->image, window(),
                  away ? QImage() : glance_ ? reader_->glanceImage(page_) : small_ ? reader_->smallImage(page_) : reader_->pageImage(page_));
        if (!small_)
            node->set(node->detail, window(), away ? QImage() : reader_->detailImage(page_, &node->detailPlace, glance_));
        changed_ = false;
    }
    if (node->image)
        node->image->setRect(boundingRect());
    if (node->detail && reader_ && page_ >= 0 && page_ < reader_->pageCount()) {
        qreal s = width() / reader_->places()[page_].width();
        node->detail->setRect(QRectF(node->detailPlace.topLeft() * s, node->detailPlace.size() * s));
    }
    std::vector<QRectF> photos;
    if (reader_ && !small_ && !glance_ && page_ >= 0 && page_ < reader_->pageCount()) {
        const qreal s = width() / reader_->places()[page_].width();
        for (auto& r : reader_->photosOf(page_))
            photos.emplace_back(r.topLeft() * s, r.size() * s);
    }
    auto cover = [&](VeilNode& veil, QSGSimpleTextureNode* over, bool detail) {
        const auto color = over && reader_ && !glance_ ? gui::toneVeil(dark, reader_->toneOf(page_, small_, detail), tone) : QColor(0, 0, 0, 0);
        veil.set(over ? over->rect() : QRectF(), color, photos);
    };
    cover(node->veil, node->image, false);
    cover(node->detailVeil, node->detail, true);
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
    auto strokes = reader_ ? reader_->previewStrokes() : std::vector<QPolygonF>{};
    if (strokes.empty()) {
        delete old;
        return nullptr;
    }
    constexpr int kSides = 8;
    int vertices = 0;
    for (auto& line : strokes)
        vertices += int((std::max(qsizetype(1), line.size()) - 1) * 6 + line.size() * kSides * 3);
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
    for (auto& line : strokes) {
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
    }
    node->markDirty(QSGNode::DirtyGeometry | QSGNode::DirtyMaterial);
    return node;
}

} // namespace on::mobile
