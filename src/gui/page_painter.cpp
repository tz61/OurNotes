#include "gui/page_painter.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <thread>
#include <utility>

namespace on::gui {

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

// How many threads draw a part: what is seen of a page zoomed in far is millions of pixels, and is to
// be there before the eye misses it. (Not all: the interface and other programs have theirs.)
int drawers()
{
    static const int n = std::clamp(int(std::thread::hardware_concurrency()) / 3, 2, 6);
    return n;
}

} // namespace

const std::vector<pdf::Rect>& PagePainter::pictures(int page)
{
    auto it = pictures_.find(page);
    if (it == pictures_.end())
        it = pictures_.emplace(page, doc_.imageRects(page)).first;
    return it->second;
}

void PagePainter::forget()
{
    photos_ = {};
    exact_.clear();
    pictures_.clear();
}

QImage PagePainter::whole(int page, double scale, const PageLook& look, QList<QRectF>* kept, bool passing)
{
    QImage image = toQImage(doc_.render(page, (float)scale, look.links, look.changesPage() && look.adapt));
    if (!look.changesPage())
        return std::move(image).convertToFormat(format_);
    const auto size = doc_.pageSize(page);
    auto& found = photos_.of(doc_, page, image, scale);
    Photos all;
    const auto edges = showPage(image, look, found, pictures(page), scale, size, {}, &all);
    if (kept)
        for (auto& rect : keptParts(look, edges, pictures(page), size))
            kept->push_back(rect);
    if (!passing && look.adapt && scale >= kPhotosScale && !edges.empty()) {
        if (exact_.size() > 8 && !exact_.count(page))
            exact_.erase(exact_.begin());
        if (auto& it = exact_[page]; scale >= it.scale || look.dark != it.dark)
            it = {std::move(all), scale, look.dark};
    }
    return std::move(image).convertToFormat(format_);
}

QImage PagePainter::part(int page, double scale, const QRect& box, const PageLook& look, QList<QRectF>* kept)
{
    if (!look.changesPage())
        return draw(page, scale, box, look, nullptr, kept);
    auto it = exact_.find(page);
    return draw(page, scale, box, look, it != exact_.end() && it->second.dark == look.dark ? &it->second.photos : &photos_.of(doc_, page), kept);
}

QList<QRectF> PagePainter::photosOn(int page, double scale, const PageLook& look, const QImage& image)
{
    QList<QRectF> kept;
    if (!pictures(page).empty())
        for (auto& rect : keptParts(look, photoEdges(image, photos_.of(doc_, page, image, scale), scale), pictures(page), doc_.pageSize(page)))
            kept.push_back(rect);
    return kept;
}

// A part of a page as it is shown. Where a photo ends there, what is around it is drawn as well: its
// edges are looked for in that, and are where the next part has them. `pictures`: imageRects().
QImage PagePainter::draw(int n, double scale, const QRect& box_, const PageLook& look, const Photos* photos, QList<QRectF>* kept)
{
    const auto& pictures = this->pictures(n);
    const auto size = doc_.pageSize(n);
    const QRect page(0, 0, int(std::ceil(size.width * scale - 1e-3)), int(std::ceil(size.height * scale - 1e-3)));
    const QRect wanted = box_ & page;
    const bool darken = look.changesPage() && look.adapt;
    // (told all about them, a part needs only what is right beside their edges)
    const bool told = photos && (photos->boxes.empty() || !photos->about.empty());
    float far = 14;  // points
    if (told) {
        far = 4;
        for (auto& a : photos->about)
            for (int k = 0; k < 4; ++k)
                far = std::max({far, a.bands[size_t(k)] + 2, a.soft[size_t(k)] + 4});
    }
    auto one = [&](const QRect& part, bool prepared, QList<QRectF>* keeps) {
        QRect box = part;
        if (photos) {
            const pdf::Rect place{float(box.left() / scale), float(box.top() / scale), float((box.right() + 1) / scale), float((box.bottom() + 1) / scale)};
            const int about = nearEdge(*photos, place, far) ? int(std::ceil(far * scale)) : photos->cut.empty() ? 0 : int(std::ceil(scale));
            box = box.adjusted(-about, -about, about, about) & page;
        }
        auto draw = [&](auto& from, auto how) {
            return toQImage((from.*how)(n, (float)scale, box.left(), box.top(), box.right() + 1, box.bottom() + 1, look.links, darken));
        };
        QImage image = prepared ? draw(std::as_const(doc_), &pdf::Document::renderPrepared) : draw(doc_, &pdf::Document::renderPart);
        if (photos) {
            const auto edges = showPage(image, look, *photos, pictures, scale, size, {float(box.left() / scale), float(box.top() / scale)});
            if (keeps)
                for (auto& rect : keptParts(look, edges, pictures, size))
                    keeps->push_back(rect);
        }
        return std::pair(image, part.topLeft() - box.topLeft());
    };
    // In stripes, each let go as soon as it is in its place: what an image takes on its way is several
    // times what it takes in the end.
    constexpr double kStripe = 6e5;  // pixels
    const int stripes = std::min(wanted.height() / 64 + 1, int(std::ceil(double(wanted.width()) * wanted.height() / kStripe)));
    if (stripes < 2 || (photos && !told) || !doc_.prepareParts(n, look.links)) {
        auto [image, at] = one(wanted, false, kept);
        return (image.size() == wanted.size() ? image : image.copy(QRect(at, wanted.size()))).convertToFormat(format_);
    }
    QImage all(wanted.size(), format_);
    if (all.isNull())
        throw Error("no memory for a page");
    uchar* bits = all.bits();
    const qsizetype line = all.bytesPerLine();
    std::atomic<int> next{0};
    std::atomic<bool> failed{false};
    auto draws = [&] {
        for (int k = next++; k < stripes && !failed; k = next++)
            try {
                const int from = int(qint64(wanted.height()) * k / stripes), to = int(qint64(wanted.height()) * (k + 1) / stripes);
                const auto [image, at] = one({wanted.left(), wanted.top() + from, wanted.width(), to - from}, true, k == 0 ? kept : nullptr);
                for (int y = from; y < to; ++y) {
                    const uchar* px = image.constScanLine(at.y() + y - from) + at.x() * 3;
                    if (format_ == QImage::Format_RGB888) {
                        std::memcpy(bits + y * line, px, size_t(wanted.width()) * 3);
                    } else {
                        auto* out = reinterpret_cast<QRgb*>(bits + y * line);
                        for (int x = 0; x < wanted.width(); ++x, px += 3)
                            out[x] = qRgb(px[0], px[1], px[2]);
                    }
                }
            } catch (const std::exception&) {
                failed = true;
            }
    };
    std::vector<std::thread> threads;
    for (int k = 1; k < std::min(drawers(), stripes); ++k)
        threads.emplace_back(draws);
    draws();
    for (auto& t : threads)
        t.join();
    if (failed)
        throw Error("cannot render page");
    return all;
}

} // namespace on::gui
