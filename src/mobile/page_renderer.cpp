#include "mobile/page_renderer.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <utility>

#include "gui/page_painter.h"
#include "gui/theme.h"
#include "pdf/document.h"

namespace on::mobile {

namespace {

constexpr size_t kPhotosKept = 12;  // of so many pages it is remembered where the photos are

} // namespace

PageRenderer::PageRenderer(const fs::path& path, size_t cache, QObject* parent) : QObject(parent), path_(path), cache_(cache)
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

void PageRenderer::releaseMemory(bool all)
{
    {
        std::lock_guard lock(mutex_);
        release_ = true;
        releaseAll_ = releaseAll_ || all;
    }
    wake_.notify_all();
}

void PageRenderer::run()
{
    std::unique_ptr<pdf::Document> doc;
    std::set<int> looked;  // for photos
    try {
        doc = pdf::Document::open(path_, cache_);
    } catch (const std::exception&) {
        return;
    }
    gui::PagePainter painter(*doc);
    for (;;) {
        Request r;
        {
            std::unique_lock lock(mutex_);
            rendering_ = false;
            wake_.wait(lock, [this] { return stop_ || release_ || !queue_.empty(); });
            if (stop_)
                return;
            if (std::exchange(release_, false)) {
                const bool all = std::exchange(releaseAll_, false);
                lock.unlock();
                doc->releaseMemory();
                if (all) {
                    painter.forget();
                    looked.clear();
                }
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
            if (looked.insert(r.page).second && looked.size() > kPhotosKept) {
                painter.forget();
                looked = {r.page};
            }
            QList<QRectF> kept;
            if (r.clip.isNull()) {
                image = painter.whole(r.page, r.scale, r.look, &kept);
            } else {  // (whole pixels)
                auto from = [&](double v) { return int(std::floor(v * r.scale + 0.001)); };
                auto to = [&](double v) { return int(std::ceil(v * r.scale - 0.001)); };
                image = painter.part(r.page, r.scale, QRect(QPoint(from(r.clip.left()), from(r.clip.top())), QPoint(to(r.clip.right()) - 1, to(r.clip.bottom()) - 1)),
                                     r.look, &kept);
            }
            r.photos.assign(kept.begin(), kept.end());
            image = std::move(image).convertToFormat(QImage::Format_RGB32);
            r.packed = PackedImage(image);
        } catch (const std::exception&) {  // a damaged page: blank
            image = QImage(1, 1, QImage::Format_RGB32);
            image.fill(gui::pageToneColor(r.look.dark, r.look.tone));
        }
        emit rendered(r, image);
    }
}

} // namespace on::mobile
