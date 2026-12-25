#include "gui/reader/render_worker.h"

#include <algorithm>
#include <cmath>
#include <map>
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

namespace {

// (its pixels taken over, not copied: they are tens of megabytes)
QImage toQImage(pdf::Image&& image)
{
    auto* own = new pdf::Image(std::move(image));
    return QImage(own->pixels.data(), own->width, own->height, own->stride, QImage::Format_RGB888,
                  [](void* it) { delete static_cast<pdf::Image*>(it); }, own);
}

// Whether an edge of a photo is in `part` (page points) or not far beside it
bool nearEdge(const Photos& photos, const pdf::Rect& part, float far)
{
    auto meets = [&](float x0, float y0, float x1, float y1) {
        return x0 - far < part.x1 && x1 + far > part.x0 && y0 - far < part.y1 && y1 + far > part.y0;
    };
    return std::any_of(photos.boxes.begin(), photos.boxes.end(), [&](const pdf::Rect& b) {
        return meets(b.x0, b.y0, b.x0, b.y1) || meets(b.x1, b.y0, b.x1, b.y1) || meets(b.x0, b.y0, b.x1, b.y0) || meets(b.x0, b.y1, b.x1, b.y1);
    });
}

// A part of a page as it is shown. Where a photo ends there, what is around it is drawn as well: its
// edges are looked for in that, and are where the next part has them.
QImage renderPart(pdf::Document& doc, const RenderWorker::Request& r, const Photos* photos, QList<QRectF>* kept)
{
    const auto size = doc.pageSize(r.page);
    const QRect page(0, 0, int(std::ceil(size.width * r.scale - 1e-3)), int(std::ceil(size.height * r.scale - 1e-3)));
    QRect box = r.part & page;
    if (photos) {
        constexpr float far = 14;  // points
        const pdf::Rect place{float(box.left() / r.scale), float(box.top() / r.scale), float((box.right() + 1) / r.scale), float((box.bottom() + 1) / r.scale)};
        const int about = nearEdge(*photos, place, far) ? int(std::ceil(far * r.scale)) : photos->cut.empty() ? 0 : int(std::ceil(r.scale));
        box = box.adjusted(-about, -about, about, about) & page;
    }
    QImage image = toQImage(doc.renderPart(r.page, (float)r.scale, box.left(), box.top(), box.right() + 1, box.bottom() + 1, r.look.links,
                                           r.look.changesPage() && r.look.adapt));
    if (photos) {
        const auto pictures = doc.imageRects(r.page);
        const auto edges = showPage(image, r.look, *photos, pictures, r.scale, size, {float(box.left() / r.scale), float(box.top() / r.scale)});
        for (auto& part : keptParts(r.look, edges, pictures, size))
            kept->push_back(part);
    }
    const QRect wanted = r.part & page;
    return box == wanted ? image : image.copy(wanted.translated(-box.topLeft()));
}

} // namespace

void RenderWorker::run()
{
    std::unique_ptr<pdf::Document> doc;
    PagePhotos photos;
    // the photos of the pages drawn last, with their edges as they were found in the largest image of the
    // whole page: parts of it, larger still, have them at the same place
    struct Exact {
        Photos photos;
        double scale = 0;
        bool dark = false;  // (the bands about them are looked for on dark pages only)
    };
    std::map<int, Exact> exact;
    try {
        doc = pdf::Document::open(path_);
    } catch (const std::exception&) {
        return;
    }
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
            if (!req.part.isNull()) {
                const Photos* found = nullptr;
                if (req.look.changesPage()) {
                    auto it = exact.find(req.page);
                    found = it != exact.end() && it->second.dark == req.look.dark ? &it->second.photos : &photos.of(*doc, req.page);
                }
                QList<QRectF> kept;
                const auto image = renderPart(*doc, req, found, &kept);
                emit partRendered(req.page, req.scale, req.part, req.look, image, kept);
                continue;
            }
            QImage image = toQImage(doc->render(req.page, (float)req.scale, req.look.links, req.look.changesPage() && req.look.adapt));
            const auto pictures = doc->imageRects(req.page);
            const auto size = doc->pageSize(req.page);
            QList<QRectF> kept;
            auto keep = [&](const std::vector<pdf::Rect>& edges) {
                for (auto& part : keptParts(req.look, edges, pictures, size))
                    kept.push_back(part);
            };
            if (req.look.changesPage()) {
                auto& found = photos.of(*doc, req.page, image, req.scale);
                Photos all;
                const auto edges = showPage(image, req.look, found, pictures, req.scale, size, {}, &all);
                keep(edges);
                if (!req.thumbnail && req.look.adapt && req.scale >= kPhotosScale && !edges.empty()) {
                    if (exact.size() > 8 && !exact.count(req.page))
                        exact.erase(exact.begin());
                    if (auto& it = exact[req.page]; req.scale >= it.scale || req.look.dark != it.dark)
                        it = {std::move(all), req.scale, req.look.dark};
                }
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
