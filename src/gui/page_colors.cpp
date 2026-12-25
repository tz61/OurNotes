#include "gui/page_colors.h"

#include <QPainter>

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <mutex>

#include "gui/theme.h"

namespace on::gui {

namespace {

// --- colours -------------------------------------------------------------------------------------

struct Rgb {  // linear, 0..1
    double r = 0, g = 0, b = 0;
};

double toLinear(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double fromLinear(double v) { return v <= 0.0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - 0.055; }
double luminance(const Rgb& c) { return 0.2126 * c.r + 0.7152 * c.g + 0.0722 * c.b; }

// OKLab (Björn Ottosson, https://bottosson.github.io/posts/oklab): a hue made lighter in it stays
// that hue; in HSL or CIELAB a blue turns purple.
struct Lab {
    double l = 0, a = 0, b = 0;
};

Lab toLab(const Rgb& c)
{
    double l = std::cbrt(0.4122214708 * c.r + 0.5363325363 * c.g + 0.0514459929 * c.b);
    double m = std::cbrt(0.2119034982 * c.r + 0.6806995451 * c.g + 0.1073969566 * c.b);
    double s = std::cbrt(0.0883024619 * c.r + 0.2817188376 * c.g + 0.6299787005 * c.b);
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
            0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}

Rgb toRgb(const Lab& c)
{
    double l = c.l + 0.3963377774 * c.a + 0.2158037573 * c.b;
    double m = c.l - 0.1055613458 * c.a - 0.0638541728 * c.b;
    double s = c.l - 0.0894841775 * c.a - 1.2914855480 * c.b;
    l = l * l * l;
    m = m * m * m;
    s = s * s * s;
    return {4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s, -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
            -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
}

bool shown(const Rgb& c)  // whether a screen has it
{
    constexpr double e = 1e-4;
    return std::min({c.r, c.g, c.b}) >= -e && std::max({c.r, c.g, c.b}) <= 1 + e;
}

// A colour of this hue and lightness, as strong as `chroma` or as a screen can show
Rgb ofHue(double lightness, double chroma, double cosHue, double sinHue)
{
    auto at = [&](double c) { return toRgb({lightness, c * cosHue, c * sinHue}); };
    Rgb whole = at(chroma);
    if (shown(whole))
        return whole;
    double in = 0, out = chroma;
    for (int i = 0; i < 9; ++i) {
        double mid = (in + out) / 2;
        (shown(at(mid)) ? in : out) = mid;
    }
    return at(in);
}

// --- on a paper ----------------------------------------------------------------------------------

// The ink of dark pages: about as far from the paper as is recommended for reading light text at
// length (a perceived contrast, APCA's, of 80; no more, as white on black glares).
double darkInk(double paperGray)
{
    static constexpr std::array<std::array<int, 2>, 10> t{{{0, 212}, {18, 213}, {30, 215}, {43, 218}, {56, 224}, {68, 230}, {80, 236}, {95, 245}, {108, 255}, {128, 255}}};
    for (size_t i = 1; i < t.size(); ++i)
        if (paperGray <= t[i][0])
            return t[i - 1][1] + (paperGray - t[i - 1][0]) * (t[i][1] - t[i - 1][1]) / double(t[i][0] - t[i - 1][0]);
    return 255;
}

class Mapping {
public:
    explicit Mapping(const PageLook& look) : dark_(look.dark)
    {
        const double gray = pageToneColor(look.dark, look.tone).red();
        paper_ = toLinear(gray / 255);
        ink_ = dark_ ? toLinear(darkInk(gray) / 255) : 0;
        const double most = dark_ ? contrast(ink_, paper_) : contrast(paper_, ink_);
        // How far a colour is from white -> how far from this paper, both as contrasts (1..21). Faint
        // letters a little farther than they were (a contrast is weaker on dark than on white).
        const double words = std::min(4.6, 1 + (most - 1) * 0.72);
        knots_ = {{{0, 0},
                   {std::log(1.25), std::log(std::min(1.3, 1 + (words - 1) * 0.09))},
                   {std::log(2.0), std::log(std::min(2.7, 1 + (words - 1) * 0.47))},
                   {std::log(3.5), std::log(words)},
                   {std::log(21.0), std::log(most)}}};
        // (beyond that a colour would be all but white, or black: it is to be told as one)
        coloured_ = 1 + (most - 1) * 0.55;
        for (int v = 0; v < 256; ++v)
            grays_[v] = bytes(shownAs({toLinear(v / 255.0), toLinear(v / 255.0), toLinear(v / 255.0)}))[0];
        std::array<double, kSteps> steps{};
        for (int i = 0; i < kSteps; ++i)
            steps[i] = toLinear(double(i) / (kSteps - 1));
        table_.resize(size_t(kSteps) * kSteps * kSteps);
        for (int r = 0; r < kSteps; ++r)
            for (int g = 0; g < kSteps; ++g)
                for (int b = 0; b < kSteps; ++b)
                    table_[at(r, g, b)] = bytes(shownAs({steps[r], steps[g], steps[b]}));
    }

    void apply(const uchar* in, uchar* out) const
    {
        if (in[0] == in[1] && in[1] == in[2]) {
            out[0] = out[1] = out[2] = grays_[in[0]];
            return;
        }
        // between the eight colours of the table around it
        int base[3], part[3];
        for (int c = 0; c < 3; ++c) {
            int v = in[c] * (kSteps - 1);
            base[c] = std::min(v / 255, kSteps - 2);
            part[c] = v - base[c] * 255;  // 0..255
        }
        int sum[3] = {0, 0, 0};
        for (int k = 0; k < 8; ++k) {
            int dr = k >> 2, dg = (k >> 1) & 1, db = k & 1;
            int weight = ((dr ? part[0] : 255 - part[0]) * (dg ? part[1] : 255 - part[1]) + 127) / 255 * (db ? part[2] : 255 - part[2]);
            auto& c = table_[at(base[0] + dr, base[1] + dg, base[2] + db)];
            for (int i = 0; i < 3; ++i)
                sum[i] += weight * c[i];
        }
        for (int i = 0; i < 3; ++i)
            out[i] = (uchar)std::clamp((sum[i] + 32512) / 65025, 0, 255);
    }

private:
    static constexpr int kSteps = 17;
    using Bytes = std::array<uchar, 3>;

    static size_t at(int r, int g, int b) { return (size_t(r) * kSteps + g) * kSteps + b; }
    static double contrast(double light, double dark) { return (light + 0.05) / (dark + 0.05); }
    static Bytes bytes(const Rgb& c)
    {
        auto v = [](double x) { return (uchar)std::lround(std::clamp(fromLinear(std::clamp(x, 0.0, 1.0)), 0.0, 1.0) * 255); };
        return {v(c.r), v(c.g), v(c.b)};
    }

    Rgb shownAs(const Rgb& c) const
    {
        double away = std::log(contrast(1, luminance(c)));
        size_t i = 1;
        while (i + 1 < knots_.size() && away > knots_[i][0])
            ++i;
        auto &a = knots_[i - 1], &b = knots_[i];
        double wanted = std::exp(a[1] + (std::min(away, b[0]) - a[0]) * (b[1] - a[1]) / (b[0] - a[0]));
        Lab lab = toLab(c);
        double chroma = std::hypot(lab.a, lab.b);
        if (wanted > coloured_)
            wanted += (coloured_ - wanted) * std::clamp((chroma - 0.03) / 0.12, 0.0, 1.0);
        double y = std::clamp(dark_ ? (paper_ + 0.05) * wanted - 0.05 : (paper_ + 0.05) / wanted - 0.05, 0.0, 1.0);
        if (chroma < 0.004)
            return {y, y, y};
        double cosHue = lab.a / chroma, sinHue = lab.b / chroma;
        if (dark_)
            chroma *= 0.9;  // (a strong colour glows on dark paper)
        double low = 0, high = 1;
        for (int k = 0; k < 11; ++k) {
            double mid = (low + high) / 2;
            (luminance(ofHue(mid, chroma, cosHue, sinHue)) < y ? low : high) = mid;
        }
        return ofHue((low + high) / 2, chroma, cosHue, sinHue);
    }

    bool dark_;
    double paper_ = 1, ink_ = 0;
    std::array<std::array<double, 2>, 5> knots_{};
    double coloured_ = 21;
    std::array<uchar, 256> grays_{};
    std::vector<Bytes> table_;
};

// (the pages in sight are all of one look: the last ones are kept)
std::shared_ptr<const Mapping> mappingFor(const PageLook& look)
{
    static std::mutex mutex;
    static std::vector<std::pair<std::pair<bool, int>, std::shared_ptr<const Mapping>>> kept;
    std::lock_guard lock(mutex);
    const std::pair<bool, int> key{look.dark, look.tone};
    for (auto& [k, m] : kept)
        if (k == key)
            return m;
    if (kept.size() >= 4)
        kept.erase(kept.begin());
    kept.push_back({key, std::make_shared<Mapping>(look)});
    return kept.back().second;
}

void adaptColors(QImage& image, const PageLook& look)
{
    auto mapping = mappingFor(look);
    uchar in[3] = {0, 0, 0}, out[3];
    mapping->apply(in, out);
    for (int y = 0; y < image.height(); ++y) {
        uchar* px = image.scanLine(y);
        for (int x = 0; x < image.width(); ++x, px += 3) {
            if (px[0] != in[0] || px[1] != in[1] || px[2] != in[2]) {  // (mostly the same as the one before)
                std::copy(px, px + 3, in);
                mapping->apply(in, out);
            }
            std::copy(out, out + 3, px);
        }
    }
}

} // namespace

// --- photos and drawings ---------------------------------------------------------------------------

namespace {

constexpr int kWhite = 240;  // from here on it is the ground of a picture (or lighter than its own, see below)

int least(const uchar* px) { return std::min({px[0], px[1], px[2]}); }

bool coversPage(const pdf::Rect& r, pdf::Size size) { return double(r.width()) * r.height() > 0.75 * double(size.width) * size.height; }

QRect pixelsOf(const pdf::Rect& r, double scale, pdf::Point origin, const QImage& image)
{
    return QRectF((r.x0 - origin.x) * scale, (r.y0 - origin.y) * scale, r.width() * scale, r.height() * scale).toAlignedRect() &
           image.rect();
}

} // namespace

namespace {

// A part of a page as marks, one a pixel.
struct Marks {
    int w = 0, h = 0;
    std::vector<uchar> v;
    Marks(int width, int height) : w(width), h(height), v(size_t(width) * height, 0) {}
    uchar& at(int x, int y) { return v[size_t(y) * w + x]; }
    uchar at(int x, int y) const { return v[size_t(y) * w + x]; }

    // Marked where any (or, all) within r pixels are: a square's, one direction after the other
    Marks spread(int r, bool any) const
    {
        Marks across(w, h), out(w, h);
        auto pass = [&](const Marks& from, Marks& to, bool rows) {
            const int lines = rows ? h : w, n = rows ? w : h;
            for (int l = 0; l < lines; ++l) {
                auto value = [&](int k) { return (rows ? from.at(k, l) : from.at(l, k)) != 0; };
                int count = 0;
                for (int k = 0; k < std::min(r, n); ++k)
                    count += value(k);
                for (int k = 0; k < n; ++k) {
                    if (k + r < n)
                        count += value(k + r);
                    if (k - r - 1 >= 0)
                        count -= value(k - r - 1);
                    const int all = std::min(k + r, n - 1) - std::max(k - r, 0) + 1;
                    (rows ? to.at(k, l) : to.at(l, k)) = any ? count > 0 : count == all;
                }
            }
        };
        pass(*this, across, true);
        pass(across, out, false);
        return out;
    }
};

// Marked where at least `part` of the pixels within r are `what`
Marks dense(const Marks& from, uchar what, int r, double part)
{
    std::vector<int> sums(size_t(from.w + 1) * (from.h + 1), 0);
    auto sum = [&](int x, int y) -> int& { return sums[size_t(y) * (from.w + 1) + x]; };
    for (int y = 0; y < from.h; ++y)
        for (int x = 0; x < from.w; ++x)
            sum(x + 1, y + 1) = sum(x, y + 1) + sum(x + 1, y) - sum(x, y) + (from.at(x, y) == what);
    Marks out(from.w, from.h);
    for (int y = 0; y < from.h; ++y)
        for (int x = 0; x < from.w; ++x) {
            const int x0 = std::max(0, x - r), x1 = std::min(from.w, x + r + 1), y0 = std::max(0, y - r), y1 = std::min(from.h, y + r + 1);
            out.at(x, y) = sum(x1, y1) - sum(x0, y1) - sum(x1, y0) + sum(x0, y0) >= part * (x1 - x0) * (y1 - y0);
        }
    return out;
}

int apart(const uchar* a, const uchar* b) { return std::max({std::abs(a[0] - b[0]), std::abs(a[1] - b[1]), std::abs(a[2] - b[2])}); }

} // namespace

Photos findPhotos(const QImage& page, double scale, const std::vector<pdf::Rect>& pictures, pdf::Size size)
{
    Photos found;
    if (page.format() != QImage::Format_RGB888)
        return found;
    auto box = [&](const QRect& px) {
        found.boxes.push_back({float(px.left() / scale), float(px.top() / scale), float((px.left() + px.width()) / scale),
                               float((px.top() + px.height()) / scale)});
    };
    // Its ground: white, or a light gray that much of it has
    struct Ground {
        int light = kWhite;     // from here on a pixel is the ground
        double share = 0;       // of it
        double edge = 0;        // of its edge
        double shades = 0;      // the part of the rest that passes gently from one shade into another
        double flat = 0;        // the part of all of it that is of one light colour, the same everywhere
    };
    auto groundOf = [&](const QRect& area) {
        Ground g;
        std::array<int, 256> grays{};
        int seen = 0;
        for (int y = area.top(); y <= area.bottom(); y += 2)
            for (int x = area.left(); x <= area.right(); x += 2) {
                auto* px = page.constScanLine(y) + x * 3;
                int low = least(px);
                ++seen;
                if (std::max({px[0], px[1], px[2]}) - low < 8)
                    ++grays[low];
            }
        // (a gray all around it, that is; else it may be the floor in a photo)
        const int most = int(std::max_element(grays.begin() + 205, grays.end()) - grays.begin());
        if (most < kWhite + 4 && (grays[most - 1] + grays[most] + grays[most + 1]) * 100 > seen * 25) {
            int rim = 0, same = 0;
            auto look = [&](int x, int y) {
                ++rim;
                same += least(page.constScanLine(y) + x * 3) >= most - 4;
            };
            for (int x = area.left() + 2; x < area.right() - 1; x += 2) {
                look(x, area.top() + 2);
                look(x, area.bottom() - 2);
            }
            for (int y = area.top() + 2; y < area.bottom() - 1; y += 2) {
                look(area.left() + 2, y);
                look(area.right() - 2, y);
            }
            if (same * 100 > rim * 82 || area.width() * area.height() < 40000)  // (a formula: its own gray)
                g.light = most - 4;
        }
        int white = 0, all = 0, edgeWhite = 0, edge = 0, soft = 0, rest = 0;
        std::array<int, 258> flat{};
        for (int y = area.top(); y <= area.bottom(); y += 2)
            for (int x = area.left(); x <= area.right(); x += 2) {
                auto* px = page.constScanLine(y) + x * 3;
                bool is = least(px) >= g.light;
                bool atEdge = x < area.left() + 3 || x > area.right() - 3 || y < area.top() + 3 || y > area.bottom() - 3;
                ++all;
                white += is;
                edge += atEdge;
                edgeWhite += atEdge && is;
                if (!is && x + 8 <= area.right()) {
                    ++rest;
                    soft += apart(px, px + 3) < 24 && apart(px, px + 24) >= 4;
                    if (apart(px, px + 3) <= 2 && apart(px, px + 24) <= 3)
                        ++flat[size_t(px[0] * 54 + px[1] * 183 + px[2] * 19) >> 8];
                }
            }
        g.share = double(white) / std::max(all, 1);
        g.edge = double(edgeWhite) / std::max(edge, 1);
        g.shades = double(soft) / std::max(rest, 1);
        for (int v = 150; v < 256; ++v)
            g.flat = std::max(g.flat, double(flat[v - 1] + flat[v] + flat[v + 1]) / std::max(all, 1));
        return g;
    };

    std::vector<QRect> areas, photos;
    for (auto& r : pictures) {
        QRect px = coversPage(r, size) ? QRect() : pixelsOf(r, scale, {}, page);
        if (px.width() < 3 || px.height() < 3)
            continue;
        // a picture that is a photo from edge to edge (or a drawing on black, that suits dark paper)
        auto g = groundOf(px);
        if ((g.share < 0.08 || (g.share < 0.3 && g.edge < 0.35)) && (g.shades > 0.35 || g.share + g.edge < 0.1) && g.flat < 0.3 &&
            px.width() > 16 && px.height() > 16) {
            photos.push_back(px);
            found.boxes.push_back(r);  // (its own edges, not those of the pixels it touches)
        } else {
            areas.push_back(px);
        }
    }
    for (bool joined = true; joined;) {  // the others that touch: together
        joined = false;
        for (size_t a = 0; a < areas.size(); ++a)
            for (size_t b = areas.size(); b-- > a + 1;)
                if (areas[a].adjusted(-1, -1, 1, 1).intersects(areas[b])) {
                    areas[a] |= areas[b];
                    areas.erase(areas.begin() + (std::ptrdiff_t)b);
                    joined = true;
                }
    }
    for (auto& area : areas) {
        const int w = area.width(), h = area.height(), light = groundOf(area).light;
        if (w < 24 || h < 24)
            continue;  // (a formula)
        auto px = [&](int x, int y) { return page.constScanLine(area.top() + y) + (area.left() + x) * 3; };
        // What is neither the ground nor of one flat colour; of that, what passes gently from one shade
        // into another, as photos, renderings and heat maps do (letters, lines and bars do not).
        enum : uchar { None = 0, Other = 1, Shade = 2, Hard = 3 };
        Marks kind(w, h);
        constexpr int far = 8;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                auto* a = px(x, y);
                const bool white = least(a) >= light;
                int near = std::max(apart(a, px(std::min(x + 1, w - 1), y)), apart(a, px(x, std::min(y + 1, h - 1))));
                int wide = std::max(apart(a, px(x + far < w ? x + far : x - std::min(far, x), y)),
                                    apart(a, px(x, y + far < h ? y + far : y - std::min(far, y))));
                if (white ? near < 3 || near > 14 || wide < 4 || wide > 40 : near <= 2 && wide <= 3)
                    continue;  // flat (what is all but white, and not, is a photo's too, a pale one's)
                kind.at(x, y) = near > 48 ? Hard : near <= 24 && wide >= 4 ? Shade : Other;
            }
        // where there is much of that (among letters there is not), its small gaps closed
        Marks parts = dense(kind, Shade, 6, 0.42).spread(7, true).spread(7, false).spread(3, false).spread(3, true);
        std::vector<int> todo, all;
        for (int start = 0; start < w * h; ++start) {
            if (parts.v[start] != 1)
                continue;
            todo.assign(1, start);
            parts.v[start] = 2;
            all.clear();
            int x0 = w, x1 = 0, y0 = h, y1 = 0;
            while (!todo.empty()) {
                const int p = todo.back(), x = p % w, y = p / w;
                todo.pop_back();
                all.push_back(p);
                x0 = std::min(x0, x);
                x1 = std::max(x1, x);
                y0 = std::min(y0, y);
                y1 = std::max(y1, y);
                auto next = [&](int q) {
                    if (parts.v[q] == 1) {
                        parts.v[q] = 2;
                        todo.push_back(q);
                    }
                };
                if (x > 0)
                    next(p - 1);
                if (x + 1 < w)
                    next(p + 1);
                if (y > 0)
                    next(p - w);
                if (y + 1 < h)
                    next(p + w);
            }
            const int wide = x1 - x0 + 1, high = y1 - y0 + 1;
            if (wide < 18 || high < 18 || all.size() < 500)
                continue;
            std::array<int, 256> lights{};
            int shade = 0, hard = 0, ink = 0;
            for (int p : all) {
                auto* a = px(p % w, p / w);
                if (least(a) >= light && kind.v[p] == None)
                    continue;
                ++ink;
                shade += kind.v[p] == Shade;
                hard += kind.v[p] == Hard;
                ++lights[(a[0] * 54 + a[1] * 183 + a[2] * 19) >> 8];
            }
            auto part = [&](double share) {
                int left = int(share * ink), v = 0;
                while (v < 255 && (left -= lights[v]) > 0)
                    ++v;
                return v;
            };
            // (tints, however they are laid over each other, are for the paper: dark tints on it)
            if (ink < 400 || shade < 0.5 * ink || hard > 0.25 * ink || part(0.9) - part(0.1) < 28 || part(0.1) > 145 || (part(0.1) > 110 && part(0.3) > 185))
                continue;
            // a box? its sides are straight, and full
            QRect r(x0, y0, wide, high);
            auto filled = [&](bool row, int k) {
                int from = row ? x0 : y0, to = row ? x1 : y1, n = 0, full = 0;
                for (int m = from + 2; m <= to - 2; ++m, ++n)
                    full += least(row ? px(m, k) : px(k, m)) < light;
                return n > 0 ? double(full) / n : 0;
            };
            // the last full line outwards from a side, or the first one inwards
            auto side = [&](bool row, int at, int step, int last) {
                int k = at, i = 0;
                while (i < 14 && k >= 0 && k <= last && filled(row, k) <= 0.62)
                    ++i, k += step;
                if (i == 14 || k < 0 || k > last)
                    return -1;
                while (k - step >= 0 && k - step <= last && filled(row, k - step) > 0.62)
                    k -= step;
                return k;
            };
            const int t = side(true, y0, 1, h - 1), b = side(true, y1, -1, h - 1), l = side(false, x0, 1, w - 1), rt = side(false, x1, -1, w - 1);
            const int straight = (t >= 0) + (b >= 0) + (l >= 0) + (rt >= 0);
            int whites = 0;
            for (int y = y0; y <= y1; y += 2)
                for (int x = x0; x <= x1; x += 2)
                    whites += least(px(x, y)) >= light;
            const double ground = whites * 4.0 / (double(wide) * high);
            if (std::min(wide, high) < 56 && ground > 0.28)
                continue;  // (large letters)
            // (many photos next to each other, as a wall of them, are one; and what has no white in it
            // is a photo to its edges, whatever is flat in it: a dark one turned around is the worst)
            const bool wall = double(wide) * high > 60000 && (ground < 0.15 || (ground < 0.32 && all.size() > 0.5 * wide * high));
            if (wall || (ground < 0.07 && straight >= 3) || (all.size() > 0.6 * wide * high && ((straight == 4 && ground < 0.26) || (straight == 3 && ground < 0.12)))) {
                QRect whole(QPoint(l >= 0 ? l : x0, t >= 0 ? t : y0), QPoint(rt >= 0 ? rt : x1, b >= 0 ? b : y1));
                box(whole.translated(area.topLeft()));
                photos.push_back(whole.translated(area.topLeft()));
                continue;
            }
            if (part(0.3) < 60 && part(0.9) < 200)
                continue;  // (dark, and dark paper around it: it would not be seen)
            // else what it is cut out of is around it: its own pixels, and those just beside them
            if (found.cut.empty()) {
                found.cell = 1 / scale;
                found.columns = page.width();
                found.cut.assign(size_t(page.width()) * page.height(), false);
            }
            // (with what goes on from it without an edge: flat parts of it)
            for (size_t k = 0; k < all.size(); ++k) {
                const int p = all[k], x = p % w, y = p / w;
                auto* a = px(x, y);
                if (least(a) >= light)
                    continue;
                for (auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                    const int nx = x + dx, ny = y + dy, q = p + dx + dy * w;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h || parts.v[q] == 2)
                        continue;
                    auto* b = px(nx, ny);
                    if (least(b) < light - 8 && apart(a, b) < 14 && (kind.v[q] == None || kind.v[q] == Shade)) {
                        parts.v[q] = 2;
                        all.push_back(q);
                    }
                }
            }
            // and what it has around it on all sides: letters on it
            {
                int l0 = w, r0 = 0, t0 = h, b0 = 0;
                for (int p : all) {
                    l0 = std::min(l0, p % w);
                    r0 = std::max(r0, p % w);
                    t0 = std::min(t0, p / w);
                    b0 = std::max(b0, p / w);
                }
                Marks own(r0 - l0 + 3, b0 - t0 + 3);  // (with a rim, that is outside)
                for (int p : all)
                    own.at(p % w - l0 + 1, p / w - t0 + 1) = 1;
                todo.assign(1, 0);
                own.v[0] = 2;
                while (!todo.empty()) {
                    const int p = todo.back(), x = p % own.w, y = p / own.w;
                    todo.pop_back();
                    for (auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                        const int nx = x + dx, ny = y + dy;
                        if (nx >= 0 && ny >= 0 && nx < own.w && ny < own.h && own.at(nx, ny) == 0) {
                            own.at(nx, ny) = 2;
                            todo.push_back(ny * own.w + nx);
                        }
                    }
                }
                // (its white too, if it is no more than letters have between them)
                std::vector<int> inside;
                int white = 0;
                for (int y = 1; y + 1 < own.h; ++y)
                    for (int x = 1; x + 1 < own.w; ++x)
                        if (own.at(x, y) == 0) {
                            inside.push_back((y - 1 + t0) * w + x - 1 + l0);
                            white += least(px(x - 1 + l0, y - 1 + t0)) >= light;
                        }
                if (white * 4 < (int)all.size())
                    for (int p : inside) {
                        parts.v[p] = 2;
                        all.push_back(p);
                    }
            }
            for (int p : all)
                for (int dy : {-2, 0, 2})
                    for (int dx : {-2, 0, 2}) {
                        int x = p % w + dx, y = p / w + dy;
                        if (x >= 0 && y >= 0 && x < w && y < h)
                            found.cut[size_t(area.top() + y) * page.width() + area.left() + x] = true;
                    }
        }
    }
    return found;
}

namespace {

// A photo's pixels as they are shown: on dark paper what glares in them is softened, the lighter
// the more (white to a light gray); on gray paper they may be darkened with it.
class PhotoPixels {
public:
    PhotoPixels(const PageLook& look)
    {
        constexpr int from = 150, white = 214;
        const int gray = look.dimPictures && !look.dark ? pageToneColor(false, look.tone).red() : 255;
        for (int v = 0; v < 256; ++v)
            part_[v] = !look.dark ? gray * 256 / 255 : v <= from ? 256 : (from + (v - from) * (white - from) / (255 - from)) * 256 / v;
    }
    void apply(const uchar* in, uchar* out) const
    {
        const int part = part_[size_t(in[0] * 54 + in[1] * 183 + in[2] * 19) >> 8];
        for (int i = 0; i < 3; ++i)
            out[i] = uchar(in[i] * part >> 8);
    }

private:
    std::array<int, 256> part_{};
};

} // namespace

QColor pageColor(QColor color, const PageLook& look)
{
    QImage one(1, 1, QImage::Format_RGB888);
    one.setPixelColor(0, 0, color);
    showPage(one, look, {}, {}, 1, {1, 1});
    return one.pixelColor(0, 0);
}

const Photos& PagePhotos::of(pdf::Document& doc, int page, const QImage& whole, double scale)
{
    if (auto it = found_.find(page); it != found_.end())
        return it->second;
    Photos photos;
    if (auto pictures = doc.imageRects(page); !pictures.empty()) {
        QImage image = whole;
        if (image.isNull() || scale < 0.75 * kPhotosScale || scale > 1.6 * kPhotosScale) {
            auto img = doc.render(page, (float)(scale = kPhotosScale));
            image = QImage(img.pixels.data(), img.width, img.height, img.stride, QImage::Format_RGB888).copy();
        }
        photos = findPhotos(image, scale, pictures, doc.pageSize(page));
    }
    return found_[page] = std::move(photos);
}

QColor toneVeil(bool dark, int from, int to)
{
    const int was = pageToneColor(dark, from).red(), is = pageToneColor(dark, to).red();
    QColor veil(is > was ? Qt::white : Qt::black);
    veil.setAlphaF(is > was ? float(is - was) / float(255 - was) : was > is ? 1 - float(is) / float(was) : 0.f);
    return veil;
}

std::vector<QRectF> keptParts(const PageLook& look, const Photos& photos, const std::vector<pdf::Rect>& pictures, pdf::Size size)
{
    std::vector<QRectF> parts;
    auto add = [&](const pdf::Rect& r) { parts.emplace_back(QPointF(r.x0, r.y0), QPointF(r.x1, r.y1)); };
    if (!look.adapt) {
        for (auto& r : pictures)
            if (!coversPage(r, size))
                add(r);
    } else if (look.dark || !look.dimPictures) {
        for (auto& r : photos.boxes)
            add(r);
    }
    return parts;
}

namespace {

// The rim of a photo that stands on white: its outermost pixels are mixed with the white around it,
// and would be a light line about it on dark paper (or, adapted, about a dark one). They are mixed
// with the paper instead, as much as they were with the white. How much is told where the photo is
// dark; where it is light, it is what it is elsewhere on that side.
void mendRim(QImage& image, const QImage& original, const QRect& box, const QColor& paper, const PhotoPixels& kept)
{
    constexpr int out = 2, in = 1, beside = 3;  // pixels: to both sides of the edge; where it is surely photo, surely white
    if (box.width() < 8 || box.height() < 8)
        return;
    const QRect all = image.rect();
    const int ground[3] = {paper.red(), paper.green(), paper.blue()};
    auto light = [](const uchar* px) { return (px[0] * 54 + px[1] * 183 + px[2] * 19) >> 8; };
    auto was = [&](QPoint p) { return original.constScanLine(p.y()) + p.x() * 3; };
    auto side = [&](QPoint from, QPoint along, int length, QPoint inwards) {  // `from`: the edge's first pixel inside
        std::array<std::vector<int>, out + in + 1> shares;
        // the photo there; at a corner, a little along: beside it is the other side's rim
        auto photoAt = [&](int n) { return from + along * std::clamp(n, beside, length - 1 - beside) + inwards * beside; };
        auto shareOf = [&](QPoint p, int dark) { return std::clamp((255 - light(was(p))) * 256 / (255 - dark), 0, 256); };
        std::vector<int> white;  // where there is white beside it
        for (int n = 0; n < length; ++n) {
            const QPoint at = from + along * n, inner = photoAt(n), outer = at - inwards * beside;
            if (!all.contains(at) || !all.contains(inner) || !all.contains(outer) || least(was(outer)) < 250)
                continue;
            white.push_back(n);
            if (const int dark = light(was(inner)); dark < 150)
                for (int k = -out; k <= in; ++k)
                    shares[k + out].push_back(shareOf(at + inwards * k, dark));
        }
        if (shares[0].size() < 4)
            return;  // (a light photo: its rim is hardly seen)
        std::array<int, out + in + 1> usual;
        for (size_t k = 0; k < shares.size(); ++k) {
            auto middle = shares[k].begin() + shares[k].size() / 2;
            std::nth_element(shares[k].begin(), middle, shares[k].end());
            usual[k] = *middle;
        }
        for (int n : white) {
            const QPoint at = from + along * n;
            const uchar* photo = was(photoAt(n));
            const int dark = light(photo);
            uchar own[3];
            kept.apply(photo, own);
            for (int k = -out; k <= in; ++k) {
                const QPoint p = at + inwards * k;
                const int share = dark < 150 ? shareOf(p, dark) : usual[k + out];
                uchar* to = image.scanLine(p.y()) + p.x() * 3;
                if (share > 235) {
                    kept.apply(was(p), to);
                    continue;
                }
                for (int i = 0; i < 3; ++i)
                    to[i] = uchar((own[i] * share + ground[i] * (256 - share)) >> 8);
            }
        }
    };
    side(box.topLeft(), {1, 0}, box.width(), {0, 1});
    side(box.bottomLeft(), {1, 0}, box.width(), {0, -1});
    side(box.topLeft(), {0, 1}, box.height(), {1, 0});
    side(box.topRight(), {0, 1}, box.height(), {-1, 0});
}

} // namespace

void showPage(QImage& image, const PageLook& look, const Photos& photos, const std::vector<pdf::Rect>& pictures, double scale,
              pdf::Size size, pdf::Point origin)
{
    if (!look.changesPage())
        return;
    if (image.format() != QImage::Format_RGB888)
        image = image.convertToFormat(QImage::Format_RGB888);
    const QImage original = image;  // (its pixels are shared until they are written)
    if (!look.adapt) {
        if (look.dark)
            darkenPage(image);
        QPainter p(&image);  // paper towards gray, not the text on it (no lighter, or darker, than the gray)
        p.setCompositionMode(look.dark ? QPainter::CompositionMode_Lighten : QPainter::CompositionMode_Darken);
        p.fillRect(image.rect(), pageToneColor(look.dark, look.tone));
        p.setCompositionMode(QPainter::CompositionMode_Source);
        for (auto& r : pictures)
            if (QRect px = coversPage(r, size) ? QRect() : pixelsOf(r, scale, origin, image); !px.isEmpty())
                p.drawImage(px.topLeft(), original, px);
        return;
    }
    adaptColors(image, look);
    const PhotoPixels kept(look);
    for (auto& r : photos.boxes) {
        QRect px = pixelsOf(r, scale, origin, image);
        for (int y = px.top(); y <= px.bottom(); ++y) {
            auto* from = original.constScanLine(y) + px.left() * 3;
            auto* to = image.scanLine(y) + px.left() * 3;
            for (int i = 0; i < px.width() * 3; i += 3)
                kept.apply(from + i, to + i);
        }
        mendRim(image, original, px, pageToneColor(look.dark, look.tone), kept);
    }
    if (photos.cut.empty())
        return;
    // cut out of its ground: what is white is the paper, its edges between the two
    for (int y = 0; y < image.height(); ++y) {
        const double py = origin.y + (y + 0.5) / scale;
        const size_t row = size_t(py / photos.cell) * photos.columns;
        if (row >= photos.cut.size())
            break;
        auto* from = original.constScanLine(y);
        uchar* to = nullptr;
        for (int x = 0; x < image.width(); ++x) {
            const int column = int((origin.x + (x + 0.5) / scale) / photos.cell);
            if (column >= photos.columns || !photos.cut[row + column])
                continue;
            if (!to)
                to = image.scanLine(y);
            const int ground = std::clamp((least(from + x * 3) - 215) * 255 / (kWhite - 215), 0, 255);
            uchar own[3];
            kept.apply(from + x * 3, own);
            for (int i = 0; i < 3; ++i)
                to[x * 3 + i] = uchar((to[x * 3 + i] * ground + own[i] * (255 - ground)) / 255);
        }
    }
}

} // namespace on::gui
