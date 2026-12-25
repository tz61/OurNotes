#include "mobile/page_images.h"

#include <algorithm>
#include <cmath>

#include "gui/memory.h"
#include "gui/theme.h"

namespace on::mobile {

namespace {

constexpr qreal kMaxSide = 4096;     // of an image (a texture's size)
constexpr qreal kMaxPixels = 8e6;    // of a whole page's, on any screen
constexpr qreal kAhead = 0.3;        // seconds: a part is asked for so long before it is needed
constexpr int kRestAfter = 4000;     // ms: then what the renderer keeps is let go

} // namespace

PageImages::PageImages(size_t cache, QObject* parent) : QObject(parent), cache_(cache)
{
    clock_.start();
    rest_.setSingleShot(true);
    rest_.setInterval(kRestAfter);
    connect(&rest_, &QTimer::timeout, this, [this] {
        if (renderer_)
            renderer_->releaseMemory();
        gui::releaseFreedMemory();
        tidy_.start();
    });
    tidy_.setInterval(60);  // (one at a time: a finger may come down)
    connect(&tidy_, &QTimer::timeout, this, &PageImages::tidy);
}

// Photos are not put away as they are (PackedImage). Nothing moves: those that are not seen are, as
// nearly the same; they are asked for again when they come into sight.
void PageImages::tidy()
{
    for (auto& [n, page] : pages_) {
        const bool hidden = scale_ > page.whole.scale * 1.02 || seenOf(n, view_).isEmpty();
        if (hidden && page.whole.image.isPlain()) {
            page.whole.image.putAway();
            if (!page.whole.image.isPlain())
                return;
        }
    }
    tidy_.stop();
}

PageImages::~PageImages() = default;

void PageImages::open(const fs::path& path, const std::vector<QRectF>* places)
{
    close();
    path_ = path;
    places_ = places;
}

void PageImages::close()
{
    rest_.stop();
    tidy_.stop();
    renderer_.reset();
    pages_.clear();
    places_ = nullptr;
    first_ = 0;
    last_ = -1;
    view_ = {};
    motion_ = {};
    asleep_ = false;
}

void PageImages::setLook(const gui::PageLook& look)
{
    if (look == look_)
        return;
    look_ = look;
    if (!asleep_)
        request();
}

void PageImages::forget()
{
    pages_.clear();
    if (!asleep_)
        request();
}

void PageImages::hide()
{
    pages_.clear();
    first_ = 0;
    last_ = -1;
    view_ = {};
    rest_.stop();
    tidy_.stop();
    if (renderer_)
        renderer_->setQueue({});
}

void PageImages::received(const PageRenderer::Request& r, const QImage& image)
{
    auto it = pages_.find(r.page);
    if (asleep_ || it == pages_.end() || r.look.dark != look_.dark)
        return;  // scrolled past meanwhile
    auto& page = it->second;
    // (a part is rendered from a pixel on, and has whole ones: it is shown just there, not stretched)
    const QPointF from(std::floor(r.clip.left() * r.scale + 0.001) / r.scale, std::floor(r.clip.top() * r.scale + 0.001) / r.scale);
    Raster raster{HeldImage(image, r.packed), r.scale, r.look, r.clip.isNull() ? QRectF() : QRectF(from, QSizeF(image.size()) / r.scale)};
    if (r.clip.isNull()) {
        page.whole = std::move(raster);
        page.photos = r.photos;
        // (zoomed out: the part was kept until the page is as sharp)
        if (!page.part.isNull() && scale_ <= page.whole.scale * 1.02)
            page.part = {};
    } else {
        page.part = std::move(raster);
        page.asked = {};
    }
    emit changed(r.page);
}

QRectF PageImages::seenOf(int page, const QRectF& view) const
{
    const auto& place = (*places_)[size_t(page)];
    return view.intersected(place).translated(-place.topLeft());
}

void PageImages::show(const QRectF& view, qreal scale, bool settled)
{
    if (!places_ || places_->empty() || view.isEmpty() || scale <= 0)
        return;
    const qreal passed = qreal(clock_.restart()) / 1000;
    steady_ = std::abs(scale - scale_) < 1e-4 * scale;
    if (settled || !steady_ || view_.isEmpty() || passed > 0.3)
        motion_ = {};
    else if (passed > 0)
        motion_ = motion_ * 0.6 + (view.topLeft() - view_.topLeft()) / std::max(passed, 0.004) * 0.4;
    view_ = view;
    scale_ = scale;
    settled_ = settled;
    tidy_.stop();
    auto pageAt = [&](qreal y) {
        auto it = std::upper_bound(places_->begin(), places_->end(), y, [](qreal v, const QRectF& r) { return v < r.top(); });
        return std::max(0, int(it - places_->begin()) - 1);
    };
    first_ = std::max(0, pageAt(view.top()) - 1);
    last_ = std::min(int(places_->size()) - 1, pageAt(view.bottom()) + 1);
    for (auto it = pages_.begin(); it != pages_.end();)
        it = it->first < first_ || it->first > last_ ? pages_.erase(it) : std::next(it);
    asleep_ = false;
    request();
}

void PageImages::request()
{
    if (!places_ || last_ < first_ || view_.isEmpty())
        return;
    if (!renderer_) {
        renderer_ = std::make_unique<PageRenderer>(path_, cache_);
        connect(renderer_.get(), &PageRenderer::rendered, this, &PageImages::received);
    }
    const qreal screen = view_.width() * scale_ * view_.height() * scale_;  // pixels
    const qreal mostPixels = std::clamp<qreal>(1.2 * screen, 2e6, kMaxPixels);
    // How far the view will have come; so fast that nothing is read: no parts
    const QPointF ahead(motion_.x() * kAhead, motion_.y() * kAhead);
    const bool flung = std::abs(ahead.y()) > view_.height() || std::abs(ahead.x()) > view_.width();
    std::deque<PageRenderer::Request> missing, parts, sharper, near;
    for (int i = first_; i <= last_; ++i) {
        const QSizeF size = (*places_)[size_t(i)].size();
        const qreal area = size.width() * size.height();
        const qreal most = std::min(kMaxSide / std::max(size.width(), size.height()), std::sqrt(mostPixels / area));
        const bool partly = scale_ > most * 1.02;
        // (whole beside a part: as a page as wide as the screen is, about)
        const qreal scale = partly ? std::min(most, std::sqrt(std::max<qreal>(1e6, 0.6 * screen) / area)) : scale_;
        auto& page = pages_[i];
        const QRectF seen = seenOf(i, view_);
        const auto& whole = page.whole;
        const bool near_ = seen.isEmpty();
        const bool sharp = partly ? whole.scale > scale * 0.98 && whole.scale < most * 1.05 : std::abs(whole.scale - scale) <= 0.01 * scale;
        if (whole.isNull())
            (near_ ? near : missing).push_back({i, scale, {}, look_});
        else if ((settled_ && (!sharp || (whole.image.isRough() && !partly && !near_))) || whole.look != look_)
            (near_ ? near : sharper).push_back({i, scale, {}, look_});
        if (!partly) {
            if (!page.part.isNull() && scale_ <= whole.scale * 1.02) {
                page.part = {};
                emit changed(i);
            }
            page.asked = {};
            continue;
        }
        if (near_ && seenOf(i, view_.adjusted(-view_.width(), -view_.height(), view_.width(), view_.height())).isEmpty() && !page.part.isNull()) {
            page.part = {};
            emit changed(i);
        }
        if (!(settled_ || steady_) || (flung && !settled_))
            continue;
        // What is to be sharp: the view, on the way it goes, and when it rests a little about it
        const qreal w = view_.width(), h = view_.height();
        QRectF need = view_.united(view_.translated(ahead));
        if (settled_)
            need = view_.adjusted(-0.02 * w, -0.08 * h, 0.02 * w, 0.08 * h);
        const QRectF wanted = seenOf(i, need);
        if (wanted.isEmpty())
            continue;
        const auto& part = page.part;
        const qreal sharpest = std::min(scale_, kMaxSide / std::max(w, h));
        auto has = [&](const QRectF& place, qreal at, const gui::PageLook& look) {
            return look == look_ && std::abs(at - sharpest) <= 0.01 * sharpest && place.adjusted(-0.5, -0.5, 0.5, 0.5).contains(wanted);
        };
        if (!part.isNull() && !part.image.isRough() && has(part.place, part.scale, part.look)) {
            page.asked = {};
            continue;
        }
        if (page.asked.clip.isNull() || !has(page.asked.clip, page.asked.scale, page.asked.look)) {
            // farther on that way, and some room on each side, as far as one texture goes
            const qreal longest = kMaxSide / sharpest - 2;
            const qreal onX = std::clamp(ahead.x(), -std::min(0.4 * w, std::max(0.0, longest - w)), std::min(0.4 * w, std::max(0.0, longest - w)));
            const qreal onY = std::clamp(ahead.y(), -std::min(0.4 * h, std::max(0.0, longest - h)), std::min(0.4 * h, std::max(0.0, longest - h)));
            const QRectF way = view_.united(view_.translated(onX, onY));
            const qreal besideX = std::clamp((longest - way.width()) / 2, 0.0, 0.08 * w), besideY = std::clamp((longest - way.height()) / 2, 0.0, 0.2 * h);
            QRectF clip = seenOf(i, way.adjusted(-besideX, -besideY, besideX, besideY));
            clip = QRectF(QPointF(std::floor(clip.left()), std::floor(clip.top())), QPointF(std::ceil(clip.right()), std::ceil(clip.bottom())))
                       .intersected(QRectF(QPointF(), size));
            page.asked = {i, sharpest, clip, look_};
        }
        parts.push_back(page.asked);
    }
    for (auto* more : {&parts, &sharper, &near})
        missing.insert(missing.end(), more->begin(), more->end());
    if (!missing.empty() || !settled_)
        rest_.stop();
    renderer_->setQueue(std::move(missing));
    if (settled_)
        rest_.start();
}

void PageImages::sleep()
{
    if (asleep_)
        return;
    asleep_ = true;
    for (auto it = pages_.begin(); it != pages_.end();) {
        auto& page = it->second;
        const QRectF seen = view_.isEmpty() ? QRectF() : seenOf(it->first, view_);
        if (seen.isEmpty()) {
            it = pages_.erase(it);
            continue;
        }
        if (!page.part.isNull() && page.part.place.adjusted(-0.5, -0.5, 0.5, 0.5).contains(seen))
            page.whole = {};
        else
            page.part = {};
        page.asked = {};
        page.whole.image.putAway();
        page.part.image.putAway();
        ++it;
    }
    rest_.stop();
    tidy_.stop();
    renderer_.reset();  // (and the document it has: opened again with the first page that is asked for)
    gui::releaseFreedMemory();
}

void PageImages::wake()
{
    if (!asleep_)
        return;
    asleep_ = false;
    motion_ = {};
    settled_ = true;
    request();
}

bool PageImages::has(int page) const
{
    auto it = pages_.find(page);
    return it != pages_.end() && !it->second.whole.isNull();
}

QImage PageImages::whole(int page)
{
    auto it = pages_.find(page);
    return it == pages_.end() ? QImage() : it->second.whole.image.take();
}

QImage PageImages::part(int page, QRectF* place)
{
    auto it = pages_.find(page);
    if (it == pages_.end() || it->second.part.isNull())
        return {};
    *place = it->second.part.place;
    return it->second.part.image.take();
}

std::vector<QRectF> PageImages::photos(int page) const
{
    auto it = pages_.find(page);
    return it == pages_.end() ? std::vector<QRectF>() : it->second.photos;
}

int PageImages::tone(int page, bool part) const
{
    auto it = pages_.find(page);
    if (it == pages_.end())
        return gui::pageTone(look_.dark);
    const auto& raster = part ? it->second.part : it->second.whole;
    return raster.isNull() ? gui::pageTone(look_.dark) : raster.look.tone;
}

qint64 PageImages::bytes() const
{
    qint64 sum = 0;
    for (auto& [n, page] : pages_)
        sum += page.whole.image.bytes() + page.part.image.bytes();
    return sum;
}

} // namespace on::mobile
