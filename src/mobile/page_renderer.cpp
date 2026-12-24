#include "mobile/page_renderer.h"

#include <algorithm>
#include <utility>

#include "gui/theme.h"
#include "pdf/document.h"

namespace on::mobile {

PageRenderer::PageRenderer(const fs::path& path, QObject* parent) : QObject(parent), path_(path)
{
    qRegisterMetaType<Request>();
    thread_ = std::thread([this] { run(); });
}

PageRenderer::~PageRenderer()
{
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_all();
    thread_.join();
}

void PageRenderer::setQueue(std::deque<Request> requests)
{
    {
        std::lock_guard lock(mutex_);
        if (rendering_)  // (on its way already)
            requests.erase(std::remove(requests.begin(), requests.end(), busy_), requests.end());
        queue_ = std::move(requests);
    }
    wake_.notify_all();
}

void PageRenderer::releaseMemory()
{
    {
        std::lock_guard lock(mutex_);
        release_ = true;
    }
    wake_.notify_all();
}

void PageRenderer::run()
{
    std::unique_ptr<pdf::Document> doc;
    try {
        doc = pdf::Document::open(path_);
    } catch (const std::exception&) {
        return;
    }
    for (;;) {
        Request r;
        {
            std::unique_lock lock(mutex_);
            rendering_ = false;
            wake_.wait(lock, [this] { return stop_ || release_ || !queue_.empty(); });
            if (stop_)
                return;
            if (std::exchange(release_, false)) {
                lock.unlock();
                doc->releaseMemory();
                continue;
            }
            r = queue_.front();
            queue_.pop_front();
            busy_ = r;
            rendering_ = true;
        }
        if (r.page < 0 || r.page >= doc->pageCount())
            continue;
        QImage image;
        try {
            auto size = doc->pageSize(r.page);
            auto img = r.clip.isNull()
                           ? doc->render(r.page, (float)r.scale)
                           : doc->renderClip(r.page, (float)r.scale,
                                             pdf::Rect{(float)r.clip.left(), (float)r.clip.top(), (float)r.clip.right(),
                                                       (float)r.clip.bottom()});
            image = QImage(img.pixels.data(), img.width, img.height, img.stride, QImage::Format_RGB888).copy();
            if (r.dark) {
                auto keep = doc->imageRects(r.page);
                if (!r.clip.isNull())
                    for (auto& k : keep) {
                        // (a scan, most of the page, is recoloured: as with the whole page)
                        if (double(k.width()) * k.height() > 0.75 * double(size.width) * size.height)
                            k = {};
                        k.x0 -= (float)r.clip.left();
                        k.x1 -= (float)r.clip.left();
                        k.y0 -= (float)r.clip.top();
                        k.y1 -= (float)r.clip.top();
                    }
                gui::darkenPage(image, keep, r.scale, size);
            }
            image = std::move(image).convertToFormat(QImage::Format_RGB32);
        } catch (const std::exception&) {  // a damaged page: blank
            image = QImage(1, 1, QImage::Format_RGB32);
            image.fill(r.dark ? gui::darkPageColor() : QColor(Qt::white));
        }
        emit rendered(r, image);
    }
}

} // namespace on::mobile
