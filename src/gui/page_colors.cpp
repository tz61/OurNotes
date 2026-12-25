#include "gui/page_colors.h"

#include <QPainter>

#include <algorithm>
#include <array>
#include <map>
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

int lightOf(const uchar* px) { return (px[0] * 54 + px[1] * 183 + px[2] * 19) >> 8; }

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

    // Photos in rows and columns, with white between them: each by itself. (A photo has no line that is
    // white from side to side, or it is the paper there as well.)
    auto apartFrom = [&](const QRect& whole, int light) {
        std::vector<QRect> todo(1, whole), done;
        while (!todo.empty()) {
            const QRect r = todo.back();
            todo.pop_back();
            auto bare = [&](bool row, int k) {
                const int from = row ? r.left() : r.top(), to = row ? r.right() : r.bottom();
                int other = 0;
                const int most = (to - from + 1) / 100;
                for (int m = from; m <= to; ++m)
                    if (least(row ? page.constScanLine(k) + m * 3 : page.constScanLine(m) + k * 3) < light && ++other > most)
                        return false;
                return true;
            };
            bool split = false;
            for (bool row : {true, false}) {
                std::vector<std::pair<int, int>> parts;
                const int first = row ? r.top() : r.left(), last = row ? r.bottom() : r.right();
                int begin = -1;
                for (int k = first; k <= last + 1; ++k) {
                    const bool is = k <= last && !bare(row, k);
                    if (is && begin < 0)
                        begin = k;
                    if (!is && begin >= 0) {
                        parts.push_back({begin, k - 1});
                        begin = -1;
                    }
                }
                if (parts.size() == 1 && parts[0] == std::pair(first, last))
                    continue;
                for (auto [a, b] : parts)
                    if (b - a > 1)
                        todo.push_back(row ? QRect(QPoint(r.left(), a), QPoint(r.right(), b)) : QRect(QPoint(a, r.top()), QPoint(b, r.bottom())));
                split = true;
                break;
            }
            if (!split)
                done.push_back(r);
        }
        if (done.size() > 1)
            done.erase(std::remove_if(done.begin(), done.end(), [&](const QRect& r) {
                if (std::min(r.width(), r.height()) < 12)
                    return true;
                int white = 0, all = 0;  // (words under a photo, a line)
                for (int y = r.top(); y <= r.bottom(); y += 2)
                    for (int x = r.left(); x <= r.right(); x += 2, ++all)
                        white += least(page.constScanLine(y) + x * 3) >= light;
                return white > (std::min(r.width(), r.height()) < 40 ? 0.4 : 0.7) * all;
            }), done.end());
        return done;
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
            if (auto each = apartFrom(px.adjusted(1, 1, -1, -1), kWhite); each.size() > 1)
                for (auto& one : each)
                    box(one);
            else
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
            int bare = 0;  // corners where there is only the ground
            const int c = std::clamp(std::min(wide, high) / 8, 3, 14);
            for (int corner = 0; corner < 4; ++corner) {
                int n = 0;
                for (int y = 0; y < c; ++y)
                    for (int x = 0; x < c; ++x)
                        n += least(px(corner & 1 ? x1 - x : x0 + x, corner & 2 ? y1 - y : y0 + y)) >= light;
                bare += n > 0.7 * c * c;
            }
            const bool wall = double(wide) * high > 60000 && (ground < 0.15 || (ground < 0.32 && all.size() > 0.5 * wide * high));
            if (bare < 3 && (wall || (ground < 0.07 && straight >= 3) || (all.size() > 0.6 * wide * high && ((straight == 4 && ground < 0.26) || (straight == 3 && ground < 0.12))))) {
                QRect whole(QPoint(l >= 0 ? l : x0, t >= 0 ? t : y0), QPoint(rt >= 0 ? rt : x1, b >= 0 ? b : y1));
                for (auto& one : apartFrom(whole.translated(area.topLeft()), light))
                    box(one);
                photos.push_back(whole.translated(area.topLeft()));
                continue;
            }
            if (part(0.3) < 60 && part(0.9) < 200) {
                double colour = 0;
                for (int p : all) {
                    auto* a = px(p % w, p / w);
                    colour += std::max({a[0], a[1], a[2]}) - least(a);
                }
                if (colour < 14.0 * double(all.size()))
                    continue;  // (black and gray, and dark paper around it: it would not be seen)
            }
            // else what it is cut out of is around it: its own pixels, and those just beside them
            if (found.cut.empty()) {
                found.cell = 1 / scale;
                found.columns = page.width();
                found.cut.assign(size_t(page.width()) * page.height(), 0);
            }
            // what that is: white, or the tint of a panel (then what is white is the photo's)
            std::map<int, int> beside;
            for (int y = std::max(0, y0 - 6); y <= std::min(h - 1, y1 + 6); ++y)
                for (int x = std::max(0, x0 - 6); x <= std::min(w - 1, x1 + 6); ++x)
                    if (auto* a = px(x, y); parts.at(x, y) != 2 && least(a) >= light)
                        ++beside[a[0] << 16 | a[1] << 8 | a[2]];
            std::array<uchar, 3> tint{255, 255, 255};
            if (auto most = std::max_element(beside.begin(), beside.end(), [](auto& a, auto& b) { return a.second < b.second; });
                most != beside.end() && (most->first & 0xf8f8f8) != 0xf8f8f8)
                tint = {uchar(most->first >> 16), uchar(most->first >> 8), uchar(most->first)};
            const bool tinted = tint[0] + tint[1] + tint[2] < 765;
            auto isGround = [&](const uchar* a) { return tinted ? apart(a, tint.data()) <= 4 : least(a) >= light; };
            auto at = std::find(found.grounds.begin(), found.grounds.end(), tint);
            if (at == found.grounds.end() && found.grounds.size() < 250)
                at = found.grounds.insert(at, tint);
            if (at == found.grounds.end())
                continue;
            const uchar mark = uchar(at - found.grounds.begin() + 1);
            // (with what goes on from it without an edge: flat parts of it)
            for (size_t k = 0; k < all.size(); ++k) {
                const int p = all[k], x = p % w, y = p / w;
                auto* a = px(x, y);
                if (isGround(a))
                    continue;
                for (auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                    const int nx = x + dx, ny = y + dy, q = p + dx + dy * w;
                    if (nx < 0 || ny < 0 || nx >= w || ny >= h || parts.v[q] == 2)
                        continue;
                    auto* b = px(nx, ny);
                    if ((tinted ? apart(b, tint.data()) > 6 : least(b) < light - 8) && apart(a, b) < 14 &&
                        (kind.v[q] == None || kind.v[q] == Shade)) {
                        parts.v[q] = 2;
                        all.push_back(q);
                    }
                }
            }
            // and all of the thing it is most of, but for thin lines that lead there
            {
                const int l0 = std::max(0, x0 - wide), t0 = std::max(0, y0 - high);
                const int ww = std::min(w - 1, x1 + wide) - l0 + 1, hh = std::min(h - 1, y1 + high) - t0 + 1;
                Marks thing(ww, hh);
                for (int y = 0; y < hh; ++y)
                    for (int x = 0; x < ww; ++x)
                        if (auto* a = px(l0 + x, t0 + y); !isGround(a))  // (but its shadow, or a pale panel)
                            thing.at(x, y) = parts.at(l0 + x, t0 + y) == 2 || lightOf(a) < 200 || std::max({a[0], a[1], a[2]}) - least(a) > 40;
                const Marks thick = thing.spread(3, false).spread(4, true);
                std::vector<int> more;
                size_t size = 0;
                todo.clear();
                for (int p : all) {
                    const int x = p % w - l0, y = p / w - t0;
                    if (x >= 0 && y >= 0 && x < ww && y < hh && thing.at(x, y) == 1) {
                        thing.at(x, y) = 2;
                        todo.push_back(y * ww + x);
                    }
                }
                while (!todo.empty()) {
                    const int p = todo.back(), x = p % ww, y = p / ww;
                    todo.pop_back();
                    ++size;
                    if (const int q = (t0 + y) * w + l0 + x; parts.v[q] != 2)
                        more.push_back(q);
                    for (auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                        const int nx = x + dx, ny = y + dy;
                        if (nx >= 0 && ny >= 0 && nx < ww && ny < hh && thing.at(nx, ny) == 1 && thick.at(nx, ny)) {
                            thing.at(nx, ny) = 2;
                            todo.push_back(ny * ww + nx);
                        }
                    }
                }
                if (more.size() < 0.6 * all.size())
                    for (int p : more) {
                        parts.v[p] = 2;
                        all.push_back(p);
                    }
            }
            // What its ground is: that which goes on outside; and a large hole of nothing else. What is
            // white in it otherwise is its own: letters on it, lamps, a bright sky.
            {
                int l0 = w, r0 = 0, t0 = h, b0 = 0;
                for (int p : all) {
                    l0 = std::min(l0, p % w);
                    r0 = std::max(r0, p % w);
                    t0 = std::min(t0, p / w);
                    b0 = std::max(b0, p / w);
                }
                constexpr int rim = 5;
                const int ww = r0 - l0 + 1 + 2 * rim, hh = b0 - t0 + 1 + 2 * rim;
                Marks own(ww, hh), white(ww, hh);  // (beyond the picture: ground)
                for (int p : all)
                    own.at(p % w - l0 + rim, p / w - t0 + rim) = 1;
                for (int y = 0; y < hh; ++y)
                    for (int x = 0; x < ww; ++x) {
                        const int fx = x + l0 - rim, fy = y + t0 - rim;
                        white.at(x, y) = fx < 0 || fy < 0 || fx >= w || fy >= h || isGround(px(fx, fy)) || (own.at(x, y) == 0 && (x < rim || y < rim || x >= ww - rim || y >= hh - rim));
                    }
                Marks open = white.spread(1, false);  // (not through a gap of a pixel or two, but for one of nothing else)
                auto bareAt = [&](int p) {
                    const int fx = p % ww + l0 - rim, fy = p / ww + t0 - rim;
                    if (fx < 0 || fy < 0 || fx >= w || fy >= h)
                        return true;
                    auto* a = px(fx, fy);
                    return tinted ? apart(a, tint.data()) <= 3 : least(a) >= 251;
                };
                for (int p = 0; p < ww * hh; ++p)
                    if (!open.v[size_t(p)] && white.v[size_t(p)] && bareAt(p))
                        open.v[size_t(p)] = 1;
                const Marks broad = white.spread(3, false);
                auto flood = [&](int start) {
                    std::vector<int> filled(1, start);
                    open.v[size_t(start)] = 2;
                    for (size_t k = 0; k < filled.size(); ++k) {
                        const int x = filled[k] % ww, y = filled[k] / ww;
                        for (auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                            const int nx = x + dx, ny = y + dy;
                            if (nx >= 0 && ny >= 0 && nx < ww && ny < hh && open.at(nx, ny) == 1) {
                                open.at(nx, ny) = 2;
                                filled.push_back(ny * ww + nx);
                            }
                        }
                    }
                    return filled;
                };
                flood(0);
                for (int p = 0; p < ww * hh; ++p)
                    if (open.v[size_t(p)] == 1) {
                        // (a hole between legs: flat, and wider than the strokes of letters)
                        auto hole = flood(p);
                        size_t flat = 0, core = 0;
                        for (int q : hole) {
                            flat += bareAt(q);
                            core += broad.v[size_t(q)];
                        }
                        if (hole.size() < 900 && (core < 4 || flat < 0.8 * double(hole.size())))
                            for (int q : hole)
                                open.v[size_t(q)] = 3;
                    }
                for (auto& v : open.v)
                    v = v == 2;
                const Marks outside = open.spread(1, true);
                // (and what fades into it, as a light floor in a photo cut out: neither the one nor the other)
                Marks fading = outside;
                {
                    std::vector<int> on;
                    for (int p = 0; p < ww * hh; ++p)
                        if (fading.v[size_t(p)])
                            on.push_back(p);
                    for (size_t k = 0; k < on.size(); ++k) {
                        const int x = on[k] % ww, y = on[k] / ww;
                        for (auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                            const int nx = x + dx, ny = y + dy, fx = nx + l0 - rim, fy = ny + t0 - rim;
                            if (nx < 0 || ny < 0 || nx >= ww || ny >= hh || fx < 0 || fy < 0 || fx >= w || fy >= h || fading.at(nx, ny))
                                continue;
                            if (tinted ? apart(px(fx, fy), tint.data()) <= 7 : least(px(fx, fy)) >= 215) {
                                fading.at(nx, ny) = 1;
                                on.push_back(ny * ww + nx);
                            }
                        }
                    }
                }
                const Marks near = fading.spread(5, true);
                // On a tint: the page's own white, that goes in between
                Marks paper(ww, hh);
                if (tinted) {
                    std::vector<int> on;
                    auto look = [&](int x, int y) {
                        const int fx = x + l0 - rim, fy = y + t0 - rim;
                        if (x < 0 || y < 0 || x >= ww || y >= hh || fx < 0 || fy < 0 || fx >= w || fy >= h || paper.at(x, y) || least(px(fx, fy)) < 250)
                            return;
                        paper.at(x, y) = 1;
                        on.push_back(y * ww + x);
                    };
                    for (int x = 0; x < ww; ++x) {
                        look(x, rim - t0);  // (the picture's edges)
                        look(x, h - 1 - t0 + rim);
                    }
                    for (int y = 0; y < hh; ++y) {
                        look(rim - l0, y);
                        look(w - 1 - l0 + rim, y);
                    }
                    for (size_t k = 0; k < on.size(); ++k) {
                        const int x = on[k] % ww, y = on[k] / ww;
                        look(x + 1, y);
                        look(x - 1, y);
                        look(x, y + 1);
                        look(x, y - 1);
                    }
                    paper = paper.spread(2, true);
                }
                uchar whiteMark = Photos::kWhole;
                if (tinted) {
                    const std::array<uchar, 3> plain{255, 255, 255};
                    auto one = std::find(found.grounds.begin(), found.grounds.end(), plain);
                    if (one == found.grounds.end() && found.grounds.size() < 250)
                        one = found.grounds.insert(one, plain);
                    if (one != found.grounds.end())
                        whiteMark = uchar(one - found.grounds.begin() + 1);
                }
                // the thing itself, what it encloses, and a little around it
                Marks reach(ww, hh);
                std::vector<int> around(1, 0);
                reach.v[0] = 1;
                for (size_t k = 0; k < around.size(); ++k) {
                    const int x = around[k] % ww, y = around[k] / ww;
                    for (auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                        const int nx = x + dx, ny = y + dy;
                        if (nx >= 0 && ny >= 0 && nx < ww && ny < hh && !reach.at(nx, ny) && !own.at(nx, ny)) {
                            reach.at(nx, ny) = 1;
                            around.push_back(ny * ww + nx);
                        }
                    }
                }
                // (what it encloses, if that is no more than letters have between them: else it is a frame)
                size_t enclosed = 0;
                for (size_t k = 0; k < reach.v.size(); ++k)
                    enclosed += !own.v[k] && !reach.v[k] && white.v[k];
                Marks thing(ww, hh);
                for (size_t k = 0; k < thing.v.size(); ++k)
                    thing.v[k] = own.v[k] ? 1 : enclosed * 4 < all.size() && !reach.v[k] && !outside.v[k] ? 3 : 0;
                std::vector<int> piece;
                for (int start = 0; start < ww * hh; ++start) {
                    if (thing.v[size_t(start)] != 3)
                        continue;
                    piece.assign(1, start);
                    thing.v[size_t(start)] = 4;
                    int beside = 0, bare = 0;
                    for (size_t k = 0; k < piece.size(); ++k) {
                        const int x = piece[k] % ww, y = piece[k] / ww;
                        for (auto [dx, dy] : {std::pair(1, 0), std::pair(-1, 0), std::pair(0, 1), std::pair(0, -1)}) {
                            const int nx = x + dx, ny = y + dy;
                            if (nx < 0 || ny < 0 || nx >= ww || ny >= hh)
                                continue;
                            uchar& v = thing.at(nx, ny);
                            beside += v == 1;
                            bare += v == 0;
                            if (v == 3) {
                                v = 4;
                                piece.push_back(ny * ww + nx);
                            }
                        }
                    }
                    if (bare * 3 > beside)  // (words on a panel)
                        for (int p : piece)
                            thing.v[size_t(p)] = 0;
                }
                thing = thing.spread(2, true);
                for (int y = 0; y < hh; ++y)
                    for (int x = 0; x < ww; ++x) {
                        const int fx = x + l0 - rim, fy = y + t0 - rim;
                        if (thing.at(x, y) && fx >= 0 && fy >= 0 && fx < w && fy < h) {
                            found.cut[size_t(area.top() + fy) * page.width() + area.left() + fx] = paper.at(x, y) ? whiteMark : near.at(x, y) ? mark : Photos::kWhole;
                            parts.v[size_t(fy) * w + fx] = 2;
                        }
                    }
            }
        }
    }
    // (one may be found in several of the pictures that lie over each other)
    auto& all = found.boxes;
    for (size_t n = 0; n < all.size(); ++n)
        all.erase(std::remove_if(all.begin() + std::ptrdiff_t(n) + 1, all.end(),
                                 [&, r = all[n]](const pdf::Rect& o) {
                                     return std::abs(o.x0 - r.x0) + std::abs(o.y0 - r.y0) + std::abs(o.x1 - r.x1) + std::abs(o.y1 - r.y1) < 1;
                                 }),
                  all.end());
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
        // (at one size, so that the same is found whatever size the page is shown at first)
        if (!image.isNull() && scale > 1.02 * kPhotosScale && scale < 4 * kPhotosScale) {
            image = image.scaled(int(std::ceil(image.width() * kPhotosScale / scale)), int(std::ceil(image.height() * kPhotosScale / scale)),
                                 Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
            image = std::move(image).convertToFormat(QImage::Format_RGB888);
        } else if (image.isNull() || std::abs(scale / kPhotosScale - 1) > 0.02) {
            auto img = doc.render(page, (float)kPhotosScale);
            image = QImage(img.pixels.data(), img.width, img.height, img.stride, QImage::Format_RGB888).copy();
        }
        scale = kPhotosScale;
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

std::vector<QRectF> keptParts(const PageLook& look, const std::vector<pdf::Rect>& photos, const std::vector<pdf::Rect>& pictures, pdf::Size size)
{
    std::vector<QRectF> parts;
    auto add = [&](const pdf::Rect& r) { parts.emplace_back(QPointF(r.x0, r.y0), QPointF(r.x1, r.y1)); };
    if (!look.adapt) {
        for (auto& r : pictures)
            if (!coversPage(r, size))
                add(r);
    } else if (look.dark || !look.dimPictures) {
        for (auto& r : photos)
            add(r);
    }
    return parts;
}

namespace {

// Where the edges of a photo are in the image of a page at the size it is shown at. `box` was found
// in a smaller one: it is up to a point off, a line of white several pixels wide in a large one. A
// dark frame around the photo is a part of it (it would be a light one); a light one and the
// shadow it throws are not.
QRect edgesOf(const pdf::Rect& box, const QImage& page, double scale, pdf::Point origin)
{
    const QRect all = page.rect();
    const QRectF exact((box.x0 - origin.x) * scale, (box.y0 - origin.y) * scale, box.width() * scale, box.height() * scale);
    const QRect r = exact.toAlignedRect();
    const int out = int(std::ceil(2 * scale)), in = std::min(int(std::ceil(12 * scale)), std::min(r.width(), r.height()) / 5);
    const int corner = std::min(int(std::ceil(3 * scale)), std::min(r.width(), r.height()) / 6);
    const QRect along = (r & all).adjusted(corner, corner, -corner, -corner);
    if (in < 2 || along.width() < 8 || along.height() < 8)
        return r & all;
    // a line along a side: how much of it is not white; its middle shade, and how much of it is about that
    struct Line {
        double full = 0, even = 0;
        int middle = 0;
        std::vector<uchar> lights;
    };
    auto line = [&](bool row, int k) {
        Line l;
        const int from = row ? along.left() : along.top(), to = row ? along.right() : along.bottom();
        const int step = std::max(1, (to - from) / 200);
        std::array<int, 256> seen{};
        for (int m = from; m <= to; m += step) {
            const uchar* px = row ? page.constScanLine(k) + m * 3 : page.constScanLine(m) + k * 3;
            l.full += least(px) < 250;
            l.lights.push_back(uchar(lightOf(px)));
            ++seen[l.lights.back()];
        }
        const int n = int(l.lights.size());
        l.full /= n;
        for (int left = n / 2; left >= seen[size_t(l.middle)] && l.middle < 255; ++l.middle)
            left -= seen[size_t(l.middle)];
        int even = 0;
        for (int v = std::max(0, l.middle - 8); v <= std::min(255, l.middle + 8); ++v)
            even += seen[size_t(v)];
        l.even = double(even) / n;
        return l;
    };
    auto side = [&](bool row, int at, int inwards) {  // the photo's first line there
        const int last = (row ? page.height() : page.width()) - 1;
        const int first = at - inwards * out, deepest = at + inwards * (in + 3);
        if (first < 0 || first > last || deepest < 0 || deepest > last)
            return at;  // (not on the image, or a part of the page ends there)
        // a thin light frame drawn about it, of one shade from end to end, on white: right behind it the
        // photo begins, however plain it is there
        if (Line before = line(row, first); before.full < 0.1) {
            const int thin = int(std::ceil(3 * scale)), mixed = 1 + int(std::ceil(scale / 4));
            int k = 1 - out;
            for (; k <= out + 1 && before.middle > 246; ++k)
                before = line(row, at + inwards * k);
            for (int n = 0; n < mixed; ++n) {  // (its own rim)
                const Line next = line(row, at + inwards * k);
                if (next.even > 0.93 && std::abs(next.middle - before.middle) <= 2)
                    break;
                before = next;
                ++k;
            }
            const int shade = before.middle;
            int wide = 0;
            Line next = before;
            while (wide <= thin && k <= in && (next = line(row, at + inwards * k)).even > 0.93 && std::abs(next.middle - shade) <= 3) {
                ++k;
                ++wide;
            }
            // (what follows it is another shade, or not of one shade: at once, or after a line that is mixed)
            const Line after = line(row, at + inwards * (k + 1));
            auto photo = [&](const Line& l) { return std::abs(l.middle - shade) > 6 || l.even < 0.8; };
            if (shade > 145 && shade < 246 && wide >= 1 && wide <= thin && photo(after))
                return at + inwards * (k + (photo(next) && std::abs(after.middle - next.middle) <= 4 && std::abs(after.even - next.even) < 0.2 ? 0 : 1));
        }
        const double inside = std::max({line(row, deepest).full, line(row, at + inwards * (in / 2)).full, 0.2});
        auto isOutside = [&](const Line& l) { return l.full < 0.5 * inside || (l.even > 0.8 && l.middle > 110); };
        Line here = line(row, at);
        if (!isOutside(here)) {
            for (int n = 1; n <= out; ++n)
                if (isOutside(line(row, at - inwards * n)))
                    return at - inwards * (n - 1);
            return at;
        }
        const int frame = int(std::ceil(6 * scale));  // (a frame is no wider; a shadow may be, but it is not the same all over)
        int lightest = here.middle, darkest = here.middle;
        bool flat = true;
        for (int n = 1; n <= in; ++n) {
            flat = flat && (here.even > 0.95 || n <= 2);  // (its own rim is mixed)
            const Line next = line(row, at + inwards * n);
            if (n > frame && lightest - darkest < 40)
                return at;
            if (!isOutside(next)) {
                // (is it an edge? or the floor in a light photo, that ends there)
                const Line beyond = line(row, at + inwards * (n + 2));
                int other = 0;
                for (uchar v : beyond.lights)
                    other += std::abs(v - here.middle) > 14;
                // (or a thin frame, drawn: of one shade from end to end)
                const bool drawn = flat && n <= int(std::ceil(3 * scale));
                return other > (drawn ? 0.25 : 0.55) * double(beyond.lights.size()) || n <= int(std::ceil(scale)) ? at + inwards * n : at;
            }
            here = next;
            lightest = std::max(lightest, here.middle);
            darkest = std::min(darkest, here.middle);
        }
        return at;
    };
    const int l = side(false, r.left(), 1), t = side(true, r.top(), 1), rt = side(false, r.right(), -1), b = side(true, r.bottom(), -1);
    return QRect(QPoint(l, t), QPoint(rt, b)) & all;
}

// The round corners of a photo: what is beside it goes on there.
// `about`: as told before, or to be told.
void roundCorners(QImage& image, const QImage& original, const QImage& adapted, const QRect& box, double scale, const PhotoPixels& kept,
                  const PageLook& look_, Photos::About& about, bool told)
{
    const QRect all = image.rect();
    std::vector<uchar> is;
    std::vector<int> todo, those;
    for (int corner = 0; corner < 4; ++corner) {
        auto& round = about.corners[size_t(corner)];
        if (told && round.x <= 0)
            continue;
        const int size = told ? int(std::ceil((std::max(round.x, round.y) + 1) * scale)) + 3
                              : std::min(int(40 * scale), std::min(box.width(), box.height()) * 3 / 5);
        if (size < 6)
            continue;
        const QPoint from(corner & 1 ? box.right() : box.left(), corner & 2 ? box.bottom() : box.top());
        const QPoint step(corner & 1 ? -1 : 1, corner & 2 ? -1 : 1);
        auto at = [&](int x, int y) { return QPoint(from.x() + step.x() * x, from.y() + step.y() * y); };
        auto was = [&](QPoint p) { return original.constScanLine(p.y()) + p.x() * 3; };
        is.assign(size_t(size) * size, 0);
        those.clear();
        if (told) {  // (perhaps not all of it is on this part of the page)
            const double rx = round.x * scale, ry = round.y * scale;
            for (int y = 0; y < size; ++y)
                for (int x = 0; x < size; ++x) {
                    const double dx = (rx - x - 0.5) / rx, dy = (ry - y - 0.5) / ry;  // (from the middle of its bend)
                    if (dx <= 0 || dy <= 0 || dx * dx + dy * dy < 0.94 || !all.contains(at(x, y)) || apart(was(at(x, y)), round.ground.data()) > 10)
                        continue;
                    is[size_t(y) * size + x] = 1;
                    those.push_back(y * size + x);
                }
        } else {
            if (!all.contains(at(-4, -4)) || !all.contains(at(size, size)))
                continue;
            const uchar* beside = was(at(-4, -4));
            if (lightOf(beside) < 200 || apart(was(at(-3, -3)), beside) > 8)
                continue;
            round.ground = {beside[0], beside[1], beside[2]};
            todo.clear();
            auto look = [&](int x, int y) {
                if (x < 0 || y < 0 || x >= size || y >= size || is[size_t(y) * size + x] || apart(was(at(x, y)), beside) > 10)
                    return;
                is[size_t(y) * size + x] = 1;
                todo.push_back(y * size + x);
            };
            for (int k = 0; k < 4; ++k)
                look(k, k);
            int far = 0, farX = 0, farY = 0;
            while (!todo.empty() && far < size - 1) {
                const int p = todo.back(), x = p % size, y = p / size;
                todo.pop_back();
                those.push_back(p);
                farX = std::max(farX, x);
                farY = std::max(farY, y);
                far = std::max(farX, farY);
                look(x + 1, y);
                look(x - 1, y);
                look(x, y + 1);
                look(x, y - 1);
            }
            // (hollow, as a round corner is; else it is white in the photo, or a label on it)
            if (those.empty() || far >= size - 1 || double(those.size()) > 0.4 * (farX + 1) * (farY + 1) || farX > 3 * farY + 4 || farY > 3 * farX + 4)
                continue;
            round.x = float((farX + 1) / scale);
            round.y = float((farY + 1) / scale);
        }
        const uchar* ground = round.ground.data();
        const QColor becomes = pageColor(QColor(ground[0], ground[1], ground[2]), look_);
        const uchar paper[3] = {uchar(becomes.red()), uchar(becomes.green()), uchar(becomes.blue())};
        const int light = lightOf(ground);
        for (int p : those) {
            const int x = p % size, y = p / size;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx) {  // and its rim, that is mixed with it
                    const int nx = x + dx, ny = y + dy;
                    if (nx < 0 || ny < 0 || nx >= size || ny >= size || is[size_t(ny) * size + nx])
                        continue;
                    is[size_t(ny) * size + nx] = 2;
                    const QPoint q = at(nx, ny);
                    if (!all.contains(q))
                        continue;
                    const uchar* photo = was(q);
                    for (int fy = -2; fy <= 2; fy += 2)
                        for (int fx = -2; fx <= 2; fx += 2)
                            if (const QPoint o = at(nx + fx, ny + fy); all.contains(o) && lightOf(was(o)) < lightOf(photo))
                                photo = was(o);
                    const int dark = lightOf(photo);
                    if (light - dark < 40)
                        continue;
                    const int share = std::clamp((light - lightOf(was(q))) * 256 / (light - dark), 0, 256);
                    uchar own[3];
                    kept.apply(photo, own);
                    uchar* to = image.scanLine(q.y()) + q.x() * 3;
                    for (int i = 0; i < 3; ++i)
                        to[i] = uchar((own[i] * share + paper[i] * (256 - share)) >> 8);
                }
            const QPoint q = at(x, y);
            const uchar* from_ = adapted.constScanLine(q.y()) + q.x() * 3;
            std::copy(from_, from_ + 3, image.scanLine(q.y()) + q.x() * 3);
        }
    }
}

// The rim of a photo that stands on something light: its outermost pixels are mixed with that, and
// would be a light line about it on dark paper (or, adapted, about a dark one). They are mixed with
// what that has become instead, as much as they were. How much is told where the photo is dark;
// where it is light, it is what it is elsewhere on that side. How far it goes, too: a pixel or two,
// or more where a small picture is shown large and its edges are soft.
// `about`: as told before, or to be told.
void mendRim(QImage& image, const QImage& original, const QRect& box, double scale, const PhotoPixels& kept, Photos::About& about, bool told)
{
    const int deepest = std::min(int(std::ceil(3 * scale)), std::min(box.width(), box.height()) / 4);
    if (deepest < 3)
        return;
    const QRect all = image.rect();
    auto was = [&](QPoint p) { return original.constScanLine(p.y()) + p.x() * 3; };
    auto middleOf = [](std::vector<int>& v) {
        auto middle = v.begin() + std::ptrdiff_t(v.size() / 2);
        std::nth_element(v.begin(), middle, v.end());
        return *middle;
    };
    auto side = [&](QPoint from, QPoint along, int length, QPoint inwards, float& soft) {  // `from`: the edge's first pixel inside
        if (told && soft <= 0)
            return;
        // (at a corner, a little along: beside it is the other side's rim)
        auto under = [&](int n, int k) { return from + along * std::clamp(n, 4, length - 5) + inwards * k; };
        auto lightAt = [&](int k) {  // the middle one of a line along the side
            std::vector<int> v;
            for (int n = 0, step = std::max(1, length / 200); n < length; n += step)
                if (const QPoint p = from + along * n + inwards * k; all.contains(p))
                    v.push_back(lightOf(was(p)));
            return v.empty() ? 255 : middleOf(v);
        };
        int out = 2;
        for (int here = lightAt(-out - 1); out < deepest; ++out) {
            const int next = lightAt(-out - 2);
            if (next <= here + 2)
                break;
            here = next;
        }
        std::vector<int> bare;  // where there is something light beside it, the same a little farther on
        for (int n = 0; n < length; ++n) {
            const QPoint at = from + along * n, outer = at - inwards * (out + 1), farther = outer - inwards;
            if (!all.contains(at) || !all.contains(farther) || !all.contains(under(n, deepest + 3)))
                continue;
            if (lightOf(was(outer)) >= 180 && apart(was(outer), was(farther)) <= 6)
                bare.push_back(n);
        }
        // How far the edge goes in, and how much of each line up to there is the photo (of 256, from -out
        // on): as deep as the lines go on getting darker, where the photo is dark. They do so alike from
        // end to end, or it is no edge but what the photo shows: a wall, the sky, and something before it.
        int in = 0;
        std::vector<int> usual, dark, part;
        const size_t few = std::max<size_t>(1, bare.size() / 400);
        const int nearest_ = told ? std::clamp(int(std::lround(soft * scale)), 2, deepest) : 2;
        for (int d = nearest_; d <= (told ? nearest_ : deepest) && usual.empty(); ++d) {
            dark.clear();
            part.clear();
            for (size_t i = 0; i < bare.size(); i += few) {
                const QPoint at = from + along * bare[i];
                const int light = lightOf(was(at - inwards * (out + 1))), own = lightOf(was(under(bare[i], d)));
                if (light - own > 80) {
                    dark.push_back(bare[i]);
                    part.push_back((own - lightOf(was(under(bare[i], d + 2)))) * 256 / (light - own));
                }
            }
            // (light as far as that; of a few places alone no more is told than a rim of two pixels)
            if (dark.size() < 4 || (!told && d > 2 && dark.size() * few * 10 < bare.size()))
                continue;
            if (!told && middleOf(part) > 16)
                continue;  // (goes on)
            for (int k = -out; k < d; ++k) {
                part.clear();
                for (int n : dark) {
                    const QPoint at = from + along * n;
                    const int light = lightOf(was(at - inwards * (out + 1))), own = lightOf(was(under(n, d)));
                    part.push_back(std::clamp((light - lightOf(was(at + inwards * k))) * 256 / (light - own), 0, 256));
                }
                std::sort(part.begin(), part.end());
                if (!told && part[part.size() * 3 / 4] - part[part.size() / 4] > 80)
                    return;
                usual.push_back(part[part.size() / 2]);
            }
            in = d;
        }
        if (usual.empty())
            return;  // (a light photo: its rim is hardly seen)
        if (!told)
            soft = float(in / scale);
        for (int n : bare) {
            const QPoint at = from + along * n, outer = at - inwards * (out + 1);
            const uchar* inner = was(under(n, in));
            const int darkness = lightOf(inner), light = lightOf(was(outer));
            const uchar* paper = image.constScanLine(outer.y()) + outer.x() * 3;  // (what that has become)
            uchar own[3];
            kept.apply(inner, own);
            // (as light as what is beside it: the photo ends here, or is white; nothing of it is outside)
            for (int k = darkness > light - 12 ? 0 : -out; k < in; ++k) {
                const QPoint p = at + inwards * k;
                int share = usual[size_t(k + out)];
                if (share > 250) {  // (photo and nothing else: also where the edge was told a pixel too far in)
                    if (k < 0)
                        kept.apply(was(p), image.scanLine(p.y()) + p.x() * 3);
                    continue;
                }
                if (light - darkness > 100)  // (told here; but not by what is light in the photo)
                    share = std::max(share - 60, std::clamp((light - lightOf(was(p))) * 256 / (light - darkness), 0, 256));
                uchar* to = image.scanLine(p.y()) + p.x() * 3;
                for (int i = 0; i < 3; ++i)
                    to[i] = uchar((own[i] * share + paper[i] * (256 - share)) >> 8);
            }
        }
    };
    side(box.topLeft(), {1, 0}, box.width(), {0, 1}, about.soft[2]);
    side(box.bottomLeft(), {1, 0}, box.width(), {0, -1}, about.soft[3]);
    side(box.topLeft(), {0, 1}, box.height(), {1, 0}, about.soft[0]);
    side(box.topRight(), {0, 1}, box.height(), {-1, 0}, about.soft[1]);
}

// What a photo throws on white or is framed with there, a soft shadow or a thin light line, would be a
// gray band about it on dark paper: it becomes the paper (and white in `original`, so that the photos'
// edges are seen against that). `boxes`: all photos', in the image. `about`: as told before, or to be told.
void clearRings(QImage& image, QImage& original, const std::vector<QRect>& boxes, double scale, QRgb paper,
                std::vector<Photos::About>& about, bool told)
{
    const QRect all = image.rect();
    const int deep = int(std::ceil(10 * scale)), thin = int(std::ceil(3 * scale));
    auto was = [&](QPoint p) { return original.constScanLine(p.y()) + p.x() * 3; };
    auto white = [&](QPoint p) { return least(was(p)) >= 250; };
    auto taken = [&](QPoint p, const QRect& but) {
        return std::any_of(boxes.begin(), boxes.end(), [&](const QRect& b) { return b != but && b.contains(p); });
    };
    auto clear = [&](QPoint p) {
        uchar* to = image.scanLine(p.y()) + p.x() * 3;
        to[0] = uchar(qRed(paper));
        to[1] = uchar(qGreen(paper));
        to[2] = uchar(qBlue(paper));
        uchar* ground = original.scanLine(p.y()) + p.x() * 3;
        ground[0] = ground[1] = ground[2] = 255;
    };
    auto band = [&](QPoint p) {  // (light, and of no colour)
        const uchar* px = was(p);
        return lightOf(px) >= 100 && std::max({px[0], px[1], px[2]}) - least(px) <= 18;
    };
    for (size_t b = 0; b < boxes.size(); ++b) {
        const QRect& box = boxes[b];
        int width[4] = {0, 0, 0, 0};  // of the band that was cleared: left, right, top, bottom
        if (box.isEmpty())
            continue;
        for (int k = 0; k < 4; ++k) {
            const bool upright = k < 2;
            const QPoint out = k == 0 ? QPoint(-1, 0) : k == 1 ? QPoint(1, 0) : k == 2 ? QPoint(0, -1) : QPoint(0, 1);
            const QPoint from = (k == 1 ? box.topRight() : k == 3 ? box.bottomLeft() : box.topLeft()) + out;
            const QPoint along = upright ? QPoint(0, 1) : QPoint(1, 0);
            const int length = upright ? box.height() : box.width();
            if (told) {
                width[k] = int(std::ceil(about[b].bands[size_t(k)] * scale));
                if (width[k] > 0)
                    for (int n = 0; n < length; ++n)
                        for (int o = 0; o <= width[k]; ++o)
                            if (const QPoint p = from + along * n + out * o; all.contains(p) && !taken(p, box) && band(p))
                                clear(p);
                continue;
            }
            // at each place how far it goes until it is white; -1: something else is there
            std::vector<int> ends(size_t(length), -1);
            int clean = 0, asked = 0;
            std::vector<int> found;
            for (int n = 0; n < length; ++n) {
                int before = -1;
                bool soft = true;  // (lighter and lighter)
                for (int o = 0; o <= deep; ++o) {
                    const QPoint p = from + along * n + out * o;
                    if (!all.contains(p))
                        break;
                    if (white(p) && (!all.contains(p + out) || white(p + out))) {
                        // (one shade: a line; wider, it is a panel the photo is on. A darker one is more
                        // likely a part of the photo, as a gray put over what is masked in it)
                        if (o == 0 || (soft && before > lightOf(was(from + along * n + out * std::min(1, o - 1))) + 8) ||
                            (o <= thin && lightOf(was(from + along * n + out * (o / 2))) > 145))
                            ends[size_t(n)] = o;
                        break;
                    }
                    const uchar* px = was(p);
                    const int light = lightOf(px);
                    if (light < 100 || std::max({px[0], px[1], px[2]}) - least(px) > 18 || taken(p, box))
                        break;
                    soft = soft && (o < 2 || light >= before - 3) && (o != thin + 1 || light > lightOf(was(from + along * n + out)) + 4);
                    before = light;
                }
                const bool there = all.contains(from + along * n);
                asked += there;
                clean += there && ends[size_t(n)] >= 0;
                if (ends[size_t(n)] >= 0)
                    found.push_back(ends[size_t(n)]);
            }
            if (asked < 8 || clean < 0.6 * asked || found.empty())
                continue;
            auto middle = found.begin() + std::ptrdiff_t(found.size() / 2);
            std::nth_element(found.begin(), middle, found.end());
            width[k] = *middle;
            about[b].bands[size_t(k)] = float(width[k] / scale);
            for (int n = 0; n < length; ++n) {
                // (where the photo's own colours run into it: as far as beside there, if it is white then)
                int end = ends[size_t(n)];
                if (const QPoint beyond = from + along * n + out * (width[k] + 1); end < 0 && clean > 0.9 * asked && all.contains(beyond) && white(beyond))
                    end = width[k] + 1;
                for (int o = 0; o < end; ++o)
                    if (const QPoint p = from + along * n + out * o; all.contains(p) && !taken(p, box))
                        clear(p);
            }
        }
        // and where two of them meet
        for (int corner = 0; corner < 4; ++corner) {
            const bool right = corner & 1, low = corner & 2;
            const int w = width[right ? 1 : 0], h = width[low ? 3 : 2], more = std::max(1, int(scale));
            if (w == 0 || h == 0)
                continue;
            for (int y = 1; y <= h + more; ++y)
                for (int x = 1; x <= w + more; ++x) {
                    const QPoint p(right ? box.right() + x : box.left() - x, low ? box.bottom() + y : box.top() - y);
                    if (all.contains(p) && !taken(p, box) && band(p))
                        clear(p);
                }
        }
    }
}

} // namespace

std::vector<pdf::Rect> photoEdges(const QImage& page, const Photos& photos, double scale, pdf::Point origin)
{
    std::vector<pdf::Rect> boxes;
    if (page.format() == QImage::Format_RGB888)
        for (auto& r : photos.boxes)
            if (const QRect px = edgesOf(r, page, scale, origin); !px.isEmpty())
                boxes.push_back({float(origin.x + px.left() / scale), float(origin.y + px.top() / scale),
                                 float(origin.x + (px.right() + 1) / scale), float(origin.y + (px.bottom() + 1) / scale)});
    return boxes;
}

std::vector<pdf::Rect> showPage(QImage& image, const PageLook& look, const Photos& photos, const std::vector<pdf::Rect>& pictures,
                                double scale, pdf::Size size, pdf::Point origin, Photos* exact)
{
    std::vector<pdf::Rect> boxes;
    if (!look.changesPage())
        return boxes;
    if (image.format() != QImage::Format_RGB888)
        image = image.convertToFormat(QImage::Format_RGB888);
    QImage original = image;  // (its pixels are shared until they are written)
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
        return boxes;
    }
    adaptColors(image, look);
    const QImage adapted = image;  // (the bands that go below are the paper beside them in it, too)
    const PhotoPixels kept(look);
    const bool told = !photos.about.empty();
    boxes = told ? photos.boxes : photoEdges(original, photos, scale, origin);
    auto about = told ? photos.about : std::vector<Photos::About>(boxes.size());
    std::vector<QRect> places;
    for (auto& r : boxes)
        places.push_back(QRectF((r.x0 - origin.x) * scale, (r.y0 - origin.y) * scale, r.width() * scale, r.height() * scale).toRect() & image.rect());
    if (look.dark)
        clearRings(image, original, places, scale, pageToneColor(true, look.tone).rgb(), about, told);
    for (size_t n = 0; n < places.size(); ++n) {
        const QRect& px = places[n];
        if (px.isEmpty())
            continue;
        for (int y = px.top(); y <= px.bottom(); ++y) {
            auto* from = original.constScanLine(y) + px.left() * 3;
            auto* to = image.scanLine(y) + px.left() * 3;
            for (int i = 0; i < px.width() * 3; i += 3)
                kept.apply(from + i, to + i);
        }
        mendRim(image, original, px, scale, kept, about[n], told);
        roundCorners(image, original, adapted, px, scale, kept, look, about[n], told);
    }
    if (exact && !told) {
        *exact = photos;
        exact->boxes = boxes;
        exact->about = about;
    }
    if (photos.cut.empty())
        return boxes;
    // cut out of its ground: what is white is the paper, its edges between the two
    const int rim = std::max(2, int(std::lround(scale * 0.4)));
    for (int y = 0; y < image.height(); ++y) {
        const double py = origin.y + (y + 0.5) / scale;
        const size_t row = size_t(py / photos.cell) * photos.columns;
        if (row >= photos.cut.size())
            break;
        auto* from = original.constScanLine(y);
        uchar* to = nullptr;
        for (int x = 0; x < image.width(); ++x) {
            const int column = int((origin.x + (x + 0.5) / scale) / photos.cell);
            const uchar mark = column < photos.columns ? photos.cut[row + column] : 0;
            if (!mark)
                continue;
            if (mark == Photos::kWhole) {
                kept.apply(from + x * 3, (to ? to : to = image.scanLine(y)) + x * 3);
                continue;
            }
            const auto& tint = photos.grounds[mark - 1];
            const bool tinted = tint[0] + tint[1] + tint[2] < 765;
            if (!to)
                to = image.scanLine(y);
            uchar own[3];
            // mixed with the ground: with what that has become, as much as it was
            const uchar *beside = nullptr, *photo = nullptr;
            const int here = lightOf(from + x * 3);
            if (here > 60 && x >= rim && x + rim < image.width() && y >= rim && y + rim < image.height()) {
                for (int dy = -rim; dy <= rim; dy += rim)
                    for (int dx = -rim; dx <= rim; dx += rim) {
                        const uchar* px = original.constScanLine(y + dy) + (x + dx) * 3;
                        if ((tinted ? apart(px, tint.data()) <= 4 : least(px) >= kWhite) && (!beside || lightOf(px) > lightOf(beside)))
                            beside = px;
                        if (!photo || lightOf(px) < lightOf(photo))
                            photo = px;
                    }
                if (beside && here > lightOf(photo) + 12 && lightOf(beside) - lightOf(photo) > 60) {
                    const int share = std::clamp((lightOf(beside) - here) * 256 / (lightOf(beside) - lightOf(photo)), 0, 256);
                    kept.apply(photo, own);
                    const uchar* paper = adapted.constScanLine(int((beside - original.constBits()) / original.bytesPerLine())) +
                                         (beside - original.constBits()) % original.bytesPerLine();
                    for (int i = 0; i < 3; ++i)
                        to[x * 3 + i] = uchar((own[i] * share + paper[i] * (256 - share)) >> 8);
                    continue;
                }
            }
            const int ground = tinted ? std::clamp((7 - apart(from + x * 3, tint.data())) * 255 / 3, 0, 255)
                                      : std::clamp((least(from + x * 3) - 215) * 255 / (kWhite - 215), 0, 255);
            kept.apply(from + x * 3, own);
            for (int i = 0; i < 3; ++i)
                to[x * 3 + i] = uchar((to[x * 3 + i] * ground + own[i] * (255 - ground)) / 255);
        }
    }
    return boxes;
}

} // namespace on::gui
