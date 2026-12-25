#include "mobile/page_renderer.h"

#include <algorithm>
#include <set>
#include <utility>

#include "gui/theme.h"
#include "pdf/document.h"

namespace on::mobile {

namespace {

// (its pixels are taken over, not copied)
QImage toImage(pdf::Image&& rendered)
{
    if (rendered.width < 1 || rendered.height < 1)
        return {};
    auto* held = new pdf::Image(std::move(rendered));
    return QImage(held->pixels.data(), held->width, held->height, held->stride, QImage::Format_RGB888,
                  [](void* p) { delete static_cast<pdf::Image*>(p); }, held);
}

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
    gui::PagePhotos photos;
    std::set<int> looked;  // for photos
    try {
        doc = pdf::Document::open(path_, cache_);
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
                const bool all = std::exchange(releaseAll_, false);
                lock.unlock();
                doc->releaseMemory();
                if (all) {
                    photos = {};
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
            auto size = doc->pageSize(r.page);
            const bool readable = r.look.changesPage() && r.look.adapt;
            image = toImage(r.clip.isNull()
                                ? doc->render(r.page, (float)r.scale, r.look.links, readable)
                                : doc->renderClip(r.page, (float)r.scale,
                                                  pdf::Rect{(float)r.clip.left(), (float)r.clip.top(), (float)r.clip.right(),
                                                            (float)r.clip.bottom()},
                                                  r.look.links, readable));
            if (r.look.changesPage()) {
                if (looked.insert(r.page).second && looked.size() > kPhotosKept) {
                    photos = {};
                    looked = {r.page};
                }
                // (the photos on it are found from all of the page: this image, if it is that)
                auto& found = r.clip.isNull() ? photos.of(*doc, r.page, image, r.scale) : photos.of(*doc, r.page);
                const auto pictures = doc->imageRects(r.page);
                const auto edges = gui::showPage(image, r.look, found, pictures, r.scale, size, {(float)r.clip.left(), (float)r.clip.top()});
                r.photos = gui::keptParts(r.look, edges, pictures, size);
            }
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
