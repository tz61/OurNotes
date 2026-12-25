#include "gui/reader/render_worker.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <set>
#include <utility>

#include "gui/theme.h"
#include "pdf/document.h"

namespace on::gui {

RenderWorker::RenderWorker(const fs::path& path, QObject* parent) : QObject(parent), path_(path)
{
    thread_ = std::thread([this] { run(); });
}

RenderWorker::~RenderWorker()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
    }
    cv_.notify_all();
    if (thread_.joinable())
        thread_.join();
}

void RenderWorker::setQueue(std::deque<Request> requests)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // The page being rendered is not asked for again: its image is on its way. (The
        // view asks for every page it has no image of on each scroll step; the page in
        // hand was rendered twice.)
        if (rendering_)
            requests.erase(std::remove_if(requests.begin(), requests.end(),
                                          [this](const Request& r) {
                                              return r.page == busy_.page && r.thumbnail == busy_.thumbnail &&
                                                     r.look == busy_.look && std::abs(r.scale - busy_.scale) < 1e-9;
                                          }),
                           requests.end());
        queue_ = std::move(requests);
    }
    cv_.notify_all();
}

void RenderWorker::addRequests(const std::deque<Request>& requests)
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        // thumbnails asked for again (e.g. in dark colours) replace the ones still waiting,
        // which would only be rendered to be thrown away
        std::set<std::pair<int, bool>> again;
        for (auto& r : requests)
            again.insert({r.page, r.thumbnail});
        background_.erase(std::remove_if(background_.begin(), background_.end(),
                                         [&again](const Request& r) { return again.count({r.page, r.thumbnail}) > 0; }),
                          background_.end());
        background_.insert(background_.end(), requests.begin(), requests.end());
    }
    cv_.notify_all();
}

void RenderWorker::run()
{
    std::unique_ptr<pdf::Document> doc;
    PagePhotos photos;
    try {
        doc = pdf::Document::open(path_);
    } catch (const std::exception&) {
        return;
    }
    for (;;) {
        Request req;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            rendering_ = false;  // the last one's image is sent
            cv_.wait(lock, [this] { return stop_ || !queue_.empty() || !background_.empty(); });
            if (stop_)
                return;
            if (!queue_.empty()) {
                req = queue_.front();
                queue_.pop_front();
            } else {
                req = background_.front();
                background_.pop_front();
            }
            busy_ = req;
            rendering_ = true;
        }
        if (req.page < 0 || req.page >= doc->pageCount())
            continue;
        bool shown = false;
        try {
            auto img = doc->render(req.page, (float)req.scale, req.look.links, req.look.changesPage() && req.look.adapt);
            QImage image = QImage(img.pixels.data(), img.width, img.height, img.stride, QImage::Format_RGB888).copy();
            const auto pictures = doc->imageRects(req.page);
            const auto size = doc->pageSize(req.page);
            QList<QRectF> kept;
            auto keep = [&](const std::vector<pdf::Rect>& edges) {
                for (auto& part : keptParts(req.look, edges, pictures, size))
                    kept.push_back(part);
            };
            if (req.look.changesPage()) {
                auto& found = photos.of(*doc, req.page, image, req.scale);
                keep(showPage(image, req.look, found, pictures, req.scale, size));
            }
            emit rendered(req.page, req.scale, req.generation, req.thumbnail, req.look, image, kept);
            shown = true;
            if (!req.look.changesPage() && !req.thumbnail && !pictures.empty()) {
                // (the page is not kept waiting for it)
                keep(photoEdges(image, photos.of(*doc, req.page, image, req.scale), req.scale));
                emit photosFound(req.page, kept);
            }
        } catch (const std::exception&) {
            if (shown)
                continue;
            QImage blank(1, 1, QImage::Format_RGB888);
            blank.fill(pageToneColor(req.look.dark, req.look.tone));
            emit rendered(req.page, req.scale, req.generation, req.thumbnail, req.look, blank, {});
        }
    }
}

} // namespace on::gui
