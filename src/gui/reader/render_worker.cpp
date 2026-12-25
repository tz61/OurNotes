#include "gui/reader/render_worker.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>
#include <set>
#include <thread>
#include <utility>

#include "gui/page_painter.h"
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
        requests.erase(std::remove_if(requests.begin(), requests.end(),
                                      [this](const Request& r) {
                                          return std::any_of(away_.begin(), away_.end(), [&](const Request& a) {
                                              return r.page == a.page && r.thumbnail == a.thumbnail && r.look == a.look &&
                                                     r.part == a.part && std::abs(r.scale - a.scale) < 1e-9;
                                          });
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

std::vector<RenderWorker::Request> RenderWorker::onTheWay() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return {away_.begin(), away_.end()};
}

void RenderWorker::arrived()
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (!away_.empty())
        away_.pop_front();
}

void RenderWorker::run()
{
    std::unique_ptr<pdf::Document> doc;
    try {
        doc = pdf::Document::open(path_);
    } catch (const std::exception&) {
        return;
    }
    PagePainter painter(*doc);
    for (;;) {
        Request req;
        {
            std::unique_lock<std::mutex> lock(mutex_);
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
            if (req.page < 0 || req.page >= doc->pageCount())
                continue;
            away_.push_back(req);
        }
        bool shown = false;
        try {
            QList<QRectF> kept;
            if (!req.part.isNull()) {
                const auto image = painter.part(req.page, req.scale, req.part, req.look, &kept);
                emit partRendered(req.page, req.scale, req.part, req.look, image, kept);
                continue;
            }
            const auto image = painter.whole(req.page, req.scale, req.look, &kept, req.thumbnail);
            emit rendered(req.page, req.scale, req.generation, req.thumbnail, req.look, image, kept);
            shown = true;
            if (!req.look.changesPage() && !req.thumbnail)  // (the page is not kept waiting for it)
                if (const auto photos = painter.photosOn(req.page, req.scale, req.look, image); !photos.isEmpty())
                    emit photosFound(req.page, photos);
        } catch (const std::exception&) {
            if (shown)
                continue;
            if (!req.part.isNull()) {  // (what is under it stays)
                emit partRendered(req.page, req.scale, req.part, req.look, {}, {});
                continue;
            }
            QImage blank(1, 1, QImage::Format_RGB888);
            blank.fill(pageToneColor(req.look.dark, req.look.tone));
            emit rendered(req.page, req.scale, req.generation, req.thumbnail, req.look, blank, {});
        }
    }
}

} // namespace on::gui
