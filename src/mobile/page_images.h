#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QTimer>

#include <map>
#include <memory>
#include <vector>

#include "core/util.h"
#include "gui/page_colors.h"
#include "mobile/packed_image.h"
#include "mobile/page_renderer.h"

namespace on::mobile {

// The images of the pages in one view of a document, and next to it. A page is rendered whole as long
// as that is not much more than the screen has; zoomed in farther, whole at a screen's sharpness, and
// over that the part that is seen, sharp, with some room about it: as the view moves the next part is
// on its way before it is needed. So it takes about as much at any zoom. An image is put away once its
// texture is made; without a view (sleep) only what was seen is kept, small.
class PageImages : public QObject {
    Q_OBJECT
public:
    explicit PageImages(size_t cache, QObject* parent = nullptr);  // cache: the renderer's, bytes
    ~PageImages() override;

    void open(const fs::path& path, const std::vector<QRectF>* places);  // (the document's; they outlive this)
    void close();
    bool isOpen() const { return places_ != nullptr; }
    void setLook(const gui::PageLook& look);  // and those in sight are asked for in it
    void forget();                            // all images, as they would be wrong: they are asked for anew
    void hide();                              // nothing is seen, until it is shown again

    // What is seen now (the document's points), at `scale` device pixels per point. settled: not moving.
    void show(const QRectF& view, qreal scale, bool settled);
    const QRectF& view() const { return view_; }
    int first() const { return first_; }
    int last() const { return last_; }
    void sleep();
    void wake();
    bool asleep() const { return asleep_; }

    bool has(int page) const;               // whole
    QImage whole(int page);                 // null: not rendered yet
    QImage part(int page, QRectF* place);   // sharper; place in page points
    std::vector<QRectF> photos(int page) const;
    int tone(int page, bool part) const;    // the page colour it was rendered for
    qint64 bytes() const;

signals:
    void changed(int page);

private:
    struct Raster {
        HeldImage image;
        qreal scale = 0;
        gui::PageLook look;
        QRectF place;  // of a part
        bool isNull() const { return image.isNull(); }
    };
    struct Page {
        Raster whole, part;
        PageRenderer::Request asked;  // the part on its way (scale 0: none)
        std::vector<QRectF> photos;
    };

    void received(const PageRenderer::Request& r, const QImage& image);
    void request();
    void tidy();
    QRectF seenOf(int page, const QRectF& view) const;  // in the page's points

    const size_t cache_;
    fs::path path_;
    const std::vector<QRectF>* places_ = nullptr;
    std::unique_ptr<PageRenderer> renderer_;
    std::map<int, Page> pages_;
    int first_ = 0, last_ = -1;
    gui::PageLook look_;
    QRectF view_;
    qreal scale_ = 1;
    bool settled_ = false, steady_ = false, asleep_ = false;  // steady: moving, but not zooming
    QElapsedTimer clock_;
    QPointF motion_;  // points a second
    QTimer rest_, tidy_;
};

} // namespace on::mobile
