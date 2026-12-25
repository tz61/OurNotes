#pragma once

#include <QImage>
#include <QObject>
#include <QRectF>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>

#include "gui/page_colors.h"
#include "core/util.h"
#include "mobile/packed_image.h"

namespace on::mobile {

// Renders pages, or parts of one, on a thread of its own with its own MuPDF document. The
// queue is replaced as a whole: what has been scrolled past is not rendered.
class PageRenderer : public QObject {
    Q_OBJECT
public:
    struct Request {
        int page = 0;
        double scale = 1;  // pixels per point
        QRectF clip;       // a part of the page (points); null: all of it
        gui::PageLook look;
        std::vector<QRectF> photos = {};  // told with the image: where they are on the page (points)
        PackedImage packed = {};          // and the image put away, where that is worth it

        bool operator==(const Request& o) const
        {
            return page == o.page && scale == o.scale && clip == o.clip && look == o.look;
        }
    };

    // cache: how much of the document's fonts and pictures it keeps to draw faster, bytes
    explicit PageRenderer(const fs::path& path, size_t cache = 128 << 20, QObject* parent = nullptr);
    ~PageRenderer() override;

    void setQueue(std::deque<Request> requests);
    // What the document keeps to draw faster: nothing is to be drawn for a while. all: the app is left
    void releaseMemory(bool all = false);

signals:
    void rendered(const on::mobile::PageRenderer::Request& request, const QImage& image);

private:
    void run();

    fs::path path_;
    const size_t cache_;
    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Request> queue_;
    Request busy_;
    bool rendering_ = false;
    bool stop_ = false, release_ = false, releaseAll_ = false;
    std::thread thread_;
};

} // namespace on::mobile

Q_DECLARE_METATYPE(on::mobile::PageRenderer::Request)
