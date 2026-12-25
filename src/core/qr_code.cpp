#include "core/qr_code.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <numeric>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

#include "core/util.h"

namespace on::qr {

namespace {

constexpr int kMostVersion = 20;
// Of level M, by version: check bytes of each block, and how many blocks
constexpr std::array<int, kMostVersion + 1> kCheckBytes = {0,  10, 16, 26, 18, 24, 16, 18, 22, 22, 26,
                                                           30, 22, 22, 24, 24, 28, 28, 26, 26, 26};
constexpr std::array<int, kMostVersion + 1> kBlocks = {0, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5, 5, 8, 9, 9, 10, 10, 11, 13, 14, 16};

int sizeOf(int version) { return 17 + 4 * version; }

// The bits for data and check bytes: all but the patterns
int dataModules(int version)
{
    int n = (16 * version + 128) * version + 64;
    if (version >= 2) {
        const int a = version / 7 + 2;
        n -= (25 * a - 10) * a - 55;
        if (version >= 7)
            n -= 36;
    }
    return n;
}

int dataBytes(int version)
{
    const auto v = (size_t)version;
    return dataModules(version) / 8 - kCheckBytes[v] * kBlocks[v];
}

std::vector<int> alignments(int version)  // the middles of these patterns, in both directions
{
    if (version == 1)
        return {};
    const int n = version / 7 + 2, step = (version * 8 + n * 3 + 5) / (n * 4 - 4) * 2;
    std::vector<int> at((size_t)n);
    at[0] = 6;
    for (int i = n - 1, p = sizeOf(version) - 7; i >= 1; --i, p -= step)
        at[(size_t)i] = p;
    return at;
}

int formatBits(int mask)  // level M (its two bits are 0)
{
    int rem = mask;
    for (int i = 0; i < 10; ++i)
        rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    return ((mask << 10) | rem) ^ 0x5412;
}

bool masked(int mask, int x, int y)
{
    switch (mask) {
    case 0: return (x + y) % 2 == 0;
    case 1: return y % 2 == 0;
    case 2: return x % 3 == 0;
    case 3: return (x + y) % 3 == 0;
    case 4: return (x / 3 + y / 2) % 2 == 0;
    case 5: return x * y % 2 + x * y % 3 == 0;
    case 6: return (x * y % 2 + x * y % 3) % 2 == 0;
    default: return ((x + y) % 2 + x * y % 3) % 2 == 0;
    }
}

// --- arithmetic of the check bytes: GF(256) with 0x11d --------------------------------------

struct Field {
    std::array<uint8_t, 512> exp{};
    std::array<int, 256> log{};
    Field()
    {
        int x = 1;
        for (int i = 0; i < 255; ++i) {
            exp[(size_t)i] = exp[(size_t)i + 255] = (uint8_t)x;
            log[(size_t)x] = i;
            x <<= 1;
            if (x & 0x100)
                x ^= 0x11d;
        }
    }
    uint8_t mul(int a, int b) const { return a && b ? exp[(size_t)(log[(size_t)a] + log[(size_t)b])] : (uint8_t)0; }
    uint8_t div(int a, int b) const { return a ? exp[(size_t)(log[(size_t)a] + 255 - log[(size_t)b])] : (uint8_t)0; }
    uint8_t power(int n) const { return exp[(size_t)(((n % 255) + 255) % 255)]; }
};
const Field& field()
{
    static const Field f;
    return f;
}

std::vector<uint8_t> checkBytes(const std::vector<uint8_t>& data, int n)
{
    const auto& f = field();
    std::vector<uint8_t> divisor((size_t)n, 0);
    divisor.back() = 1;
    int root = 1;
    for (int i = 0; i < n; ++i) {
        for (size_t j = 0; j < divisor.size(); ++j) {
            divisor[j] = f.mul(divisor[j], root);
            if (j + 1 < divisor.size())
                divisor[j] ^= divisor[j + 1];
        }
        root = f.mul(root, 2);
    }
    std::vector<uint8_t> rem((size_t)n, 0);
    for (auto b : data) {
        const uint8_t lead = b ^ rem.front();
        rem.erase(rem.begin());
        rem.push_back(0);
        for (size_t j = 0; j < rem.size(); ++j)
            rem[j] ^= f.mul(divisor[j], lead);
    }
    return rem;
}

// Puts a block right (`check` of its bytes are check bytes); false: too much of it is wrong
bool correct(std::vector<uint8_t>& block, int check)
{
    const auto& f = field();
    const int n = (int)block.size();
    std::vector<uint8_t> syndromes((size_t)check, 0);
    bool right = true;
    for (int i = 0; i < check; ++i) {
        uint8_t s = 0;
        for (auto b : block)
            s = (uint8_t)(f.mul(s, f.power(i)) ^ b);
        syndromes[(size_t)i] = s;
        right = right && s == 0;
    }
    if (right)
        return true;
    // Berlekamp and Massey: the polynomial whose roots tell the places
    std::vector<uint8_t> sigma{1}, before{1};
    int length = 0, gap = 1;
    uint8_t last = 1;
    for (int i = 0; i < check; ++i) {
        uint8_t d = syndromes[(size_t)i];
        for (int j = 1; j <= length && j < (int)sigma.size(); ++j)
            d ^= f.mul(sigma[(size_t)j], syndromes[(size_t)(i - j)]);
        if (d == 0) {
            ++gap;
            continue;
        }
        auto old = sigma;
        const uint8_t by = f.div(d, last);
        if (sigma.size() < before.size() + (size_t)gap)
            sigma.resize(before.size() + (size_t)gap, 0);
        for (size_t j = 0; j < before.size(); ++j)
            sigma[j + (size_t)gap] ^= f.mul(by, before[j]);
        if (2 * length <= i) {
            length = i + 1 - length;
            before = std::move(old);
            last = d;
            gap = 1;
        } else {
            ++gap;
        }
    }
    while (!sigma.empty() && sigma.back() == 0)
        sigma.pop_back();
    if ((int)sigma.size() - 1 != length || 2 * length > check)
        return false;
    // Forney: how much each is off by
    std::vector<uint8_t> omega((size_t)check, 0);
    for (int i = 0; i < check; ++i)
        for (int j = 0; j <= i && j < (int)sigma.size(); ++j)
            omega[(size_t)i] ^= f.mul(sigma[(size_t)j], syndromes[(size_t)(i - j)]);
    int found = 0;
    for (int at = 0; at < n; ++at) {  // at: from the block's end
        const int inverse = 255 - at;
        uint8_t value = 0, slope = 0, over = 0;
        for (size_t j = 0; j < sigma.size(); ++j) {
            const uint8_t term = f.mul(sigma[j], f.power((int)j * inverse));
            value ^= term;
            if (j % 2 == 1)
                slope ^= f.mul(sigma[j], f.power((int)(j - 1) * inverse));
        }
        if (value != 0)
            continue;
        if (slope == 0)
            return false;
        for (size_t j = 0; j < omega.size(); ++j)
            over ^= f.mul(omega[j], f.power((int)j * inverse));
        block[(size_t)(n - 1 - at)] ^= f.mul(f.power(at), f.div(over, slope));
        ++found;
    }
    if (found != length)
        return false;
    for (int i = 0; i < check; ++i) {
        uint8_t s = 0;
        for (auto b : block)
            s = (uint8_t)(f.mul(s, f.power(i)) ^ b);
        if (s != 0)
            return false;
    }
    return true;
}

// --- where what goes -------------------------------------------------------------------------

struct Grid {
    int version, size;
    std::vector<bool> dark, pattern;  // pattern: not of the data
    explicit Grid(int v) : version(v), size(sizeOf(v)), dark((size_t)(size * size)), pattern((size_t)(size * size)) {}
    size_t at(int x, int y) const { return (size_t)(y * size + x); }
    void set(int x, int y, bool on)
    {
        dark[at(x, y)] = on;
        pattern[at(x, y)] = true;
    }
};

void putFormat(Grid& g, int bits)
{
    auto bit = [&](int i) { return (bits >> i & 1) != 0; };
    for (int i = 0; i <= 5; ++i)
        g.set(8, i, bit(i));
    g.set(8, 7, bit(6));
    g.set(8, 8, bit(7));
    g.set(7, 8, bit(8));
    for (int i = 9; i < 15; ++i)
        g.set(14 - i, 8, bit(i));
    for (int i = 0; i < 8; ++i)
        g.set(g.size - 1 - i, 8, bit(i));
    for (int i = 8; i < 15; ++i)
        g.set(8, g.size - 15 + i, bit(i));
    g.set(8, g.size - 8, true);
}

Grid patterns(int version)
{
    Grid g(version);
    const int size = g.size;
    for (int i = 0; i < size; ++i) {
        g.set(6, i, i % 2 == 0);
        g.set(i, 6, i % 2 == 0);
    }
    for (auto [cx, cy] : {std::pair{3, 3}, {size - 4, 3}, {3, size - 4}})
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx) {
                const int ring = std::max(std::abs(dx), std::abs(dy)), x = cx + dx, y = cy + dy;
                if (x >= 0 && x < size && y >= 0 && y < size)
                    g.set(x, y, ring != 2 && ring != 4);
            }
    const auto middles = alignments(version);
    const auto n = middles.size();
    for (size_t i = 0; i < n; ++i)
        for (size_t j = 0; j < n; ++j) {
            if ((i == 0 && j == 0) || (i == 0 && j == n - 1) || (i == n - 1 && j == 0))
                continue;
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    g.set(middles[i] + dx, middles[j] + dy, std::max(std::abs(dx), std::abs(dy)) != 1);
        }
    putFormat(g, 0);
    if (version >= 7) {
        int rem = version;
        for (int i = 0; i < 12; ++i)
            rem = (rem << 1) ^ ((rem >> 11) * 0x1f25);
        const int bits = version << 12 | rem;
        for (int i = 0; i < 18; ++i) {
            const int a = size - 11 + i % 3, b = i / 3;
            g.set(a, b, (bits >> i & 1) != 0);
            g.set(b, a, (bits >> i & 1) != 0);
        }
    }
    return g;
}

// The data's modules, in the order of their bits
template <typename F>
void eachDataModule(const Grid& g, F&& visit)
{
    for (int right = g.size - 1; right >= 1; right -= 2) {
        if (right == 6)
            right = 5;
        for (int v = 0; v < g.size; ++v)
            for (int j = 0; j < 2; ++j) {
                const int x = right - j;
                const bool up = ((right + 1) & 2) == 0;
                const int y = up ? g.size - 1 - v : v;
                if (!g.pattern[g.at(x, y)])
                    visit(x, y);
            }
    }
}

int penalty(const Grid& g)  // how hard it is to read, as the standard counts it
{
    const int size = g.size;
    int out = 0, dark = 0;
    for (int way = 0; way < 2; ++way) {
        auto at = [&](int a, int b) { return way ? g.dark[g.at(a, b)] : g.dark[g.at(b, a)]; };
        for (int a = 0; a < size; ++a) {
            int run = 1;
            for (int b = 1; b <= size; ++b) {
                if (b < size && at(a, b) == at(a, b - 1)) {
                    ++run;
                    continue;
                }
                if (run >= 5)
                    out += run - 2;
                run = 1;
            }
            for (int b = 0; b + 7 <= size; ++b) {  // like a corner's pattern
                if (!(at(a, b) && !at(a, b + 1) && at(a, b + 2) && at(a, b + 3) && at(a, b + 4) && !at(a, b + 5) && at(a, b + 6)))
                    continue;
                auto light = [&](int from, int to) {
                    for (int c = from; c < to; ++c)
                        if (c >= 0 && c < size && at(a, c))
                            return false;
                    return true;
                };
                if (light(b - 4, b) || light(b + 7, b + 11))
                    out += 40;
            }
        }
    }
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) {
            const bool d = g.dark[g.at(x, y)];
            dark += d;
            if (x + 1 < size && y + 1 < size && d == g.dark[g.at(x + 1, y)] && d == g.dark[g.at(x, y + 1)] && d == g.dark[g.at(x + 1, y + 1)])
                out += 3;
        }
    const int total = size * size;
    return out + (std::abs(dark * 20 - total * 10) + total - 1) / total * 10;
}

} // namespace

Code encode(const std::string& text)
{
    int version = 1;
    auto bitsFor = [&](int v) { return 4 + (v < 10 ? 8 : 16) + 8 * text.size(); };
    while (version <= kMostVersion && bitsFor(version) > 8 * (size_t)dataBytes(version))
        ++version;
    if (version > kMostVersion)
        throw Error("too long for a QR code");
    const auto v = (size_t)version;

    std::vector<uint8_t> data;
    size_t used = 0;
    auto put = [&](unsigned value, int bits) {
        for (int i = bits - 1; i >= 0; --i, ++used) {
            if (used % 8 == 0)
                data.push_back(0);
            data.back() |= (uint8_t)((value >> i & 1) << (7 - used % 8));
        }
    };
    put(4, 4);
    put((unsigned)text.size(), version < 10 ? 8 : 16);
    for (char c : text)
        put((unsigned char)c, 8);
    const auto room = (size_t)dataBytes(version);
    put(0, (int)std::min<size_t>(4, 8 * room - used));
    for (uint8_t fill = 0xec; data.size() < room; fill ^= 0xec ^ 0x11)
        data.push_back(fill);

    // in blocks, their bytes in turn
    const int blocks = kBlocks[v], check = kCheckBytes[v], all = dataModules(version) / 8;
    const int shorter = blocks - all % blocks, shortData = all / blocks - check;
    std::vector<std::vector<uint8_t>> parts, checks;
    for (int i = 0, k = 0; i < blocks; ++i) {
        const int n = shortData + (i < shorter ? 0 : 1);
        parts.emplace_back(data.begin() + k, data.begin() + k + n);
        checks.push_back(checkBytes(parts.back(), check));
        k += n;
    }
    std::vector<uint8_t> bytes;
    for (int i = 0; i <= shortData; ++i)
        for (auto& p : parts)
            if (i < (int)p.size())
                bytes.push_back(p[(size_t)i]);
    for (int i = 0; i < check; ++i)
        for (auto& c : checks)
            bytes.push_back(c[(size_t)i]);

    Grid plain = patterns(version);
    size_t i = 0;
    eachDataModule(plain, [&](int x, int y) {
        if (i < bytes.size() * 8)
            plain.dark[plain.at(x, y)] = (bytes[i / 8] >> (7 - i % 8) & 1) != 0;
        ++i;
    });
    int least = -1;
    Code out;
    out.size = plain.size;
    for (int mask = 0; mask < 8; ++mask) {
        Grid g = plain;
        eachDataModule(g, [&](int x, int y) {
            if (masked(mask, x, y))
                g.dark[g.at(x, y)] = !g.dark[g.at(x, y)];
        });
        putFormat(g, formatBits(mask));
        const int bad = penalty(g);
        if (least < 0 || bad < least) {
            least = bad;
            out.modules = g.dark;
        }
    }
    return out;
}

std::string terminalText(const Code& code, bool colored)
{
    std::string out;
    for (int y = -kBorder; y < code.size + kBorder; y += 2) {
        if (colored)
            out += "\x1b[38;5;16;48;5;231m";  // black on white, whatever the terminal's own are
        for (int x = -kBorder; x < code.size + kBorder; ++x) {
            const bool upper = code.dark(x, y), lower = code.dark(x, y + 1);
            out += upper && lower ? "\xe2\x96\x88" : upper ? "\xe2\x96\x80" : lower ? "\xe2\x96\x84" : " ";
        }
        out += colored ? "\x1b[0m\n" : "\n";
    }
    return out;
}

bool terminalTakesColors()
{
#ifdef _WIN32
    HANDLE h = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (h == INVALID_HANDLE_VALUE || !GetConsoleMode(h, &mode))
        return false;
    SetConsoleOutputCP(CP_UTF8);
    return SetConsoleMode(h, mode | 0x0004 /* ENABLE_VIRTUAL_TERMINAL_PROCESSING */) != 0;
#else
    const char* term = std::getenv("TERM");
    return isatty(STDOUT_FILENO) && term && std::string(term) != "dumb";
#endif
}

// --- reading one -----------------------------------------------------------------------------

namespace {

struct Point {
    double x = 0, y = 0;
};
double distance(Point a, Point b) { return std::hypot(a.x - b.x, a.y - b.y); }

struct Bits {  // the picture in black and white
    int w = 0, h = 0;
    std::vector<uint8_t> dark;
    bool at(int x, int y) const { return x >= 0 && y >= 0 && x < w && y < h && dark[(size_t)y * (size_t)w + (size_t)x]; }
};

// Dark: darker than what is around it (`part` of the picture's shorter side; 0: than one threshold
// for all of it)
Bits blackAndWhite(const uint8_t* gray, int w, int h, int stride, double part)
{
    Bits out{w, h, std::vector<uint8_t>((size_t)w * (size_t)h)};
    if (part <= 0) {
        std::array<int64_t, 256> count{};
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                ++count[gray[(ptrdiff_t)y * stride + x]];
        // (Otsu's: the two sides are as unlike as can be)
        double sum = 0, below = 0, n = 0, best = -1;
        const double all = (double)w * h;
        for (size_t i = 0; i < 256; ++i)
            sum += (double)i * (double)count[i];
        int threshold = 128;
        for (size_t i = 0; i < 256; ++i) {
            n += (double)count[i];
            below += (double)i * (double)count[i];
            if (n == 0 || n == all)
                continue;
            const double d = below / n - (sum - below) / (all - n), between = n * (all - n) * d * d;
            if (between > best) {
                best = between;
                threshold = (int)i;
            }
        }
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                out.dark[(size_t)y * (size_t)w + (size_t)x] = gray[(ptrdiff_t)y * stride + x] <= threshold;
        return out;
    }
    std::vector<uint32_t> sums((size_t)(w + 1) * (size_t)(h + 1), 0);
    const auto line = (size_t)w + 1;
    for (int y = 0; y < h; ++y) {
        uint32_t row = 0;
        for (int x = 0; x < w; ++x) {
            row += gray[(ptrdiff_t)y * stride + x];
            sums[(size_t)(y + 1) * line + (size_t)x + 1] = sums[(size_t)y * line + (size_t)x + 1] + row;
        }
    }
    const int r = std::max(4, (int)(std::min(w, h) * part / 2));
    for (int y = 0; y < h; ++y) {
        const auto y0 = (size_t)std::max(0, y - r), y1 = (size_t)std::min(h, y + r + 1);
        for (int x = 0; x < w; ++x) {
            const auto x0 = (size_t)std::max(0, x - r), x1 = (size_t)std::min(w, x + r + 1);
            const uint32_t sum = sums[y1 * line + x1] - sums[y0 * line + x1] - sums[y1 * line + x0] + sums[y0 * line + x0];
            const auto n = (uint32_t)((y1 - y0) * (x1 - x0));
            out.dark[(size_t)y * (size_t)w + (size_t)x] = (uint32_t)gray[(ptrdiff_t)y * stride + x] * n * 100 < sum * 92;
        }
    }
    return out;
}

struct Corner {
    Point at;
    double module = 0;
    int seen = 1;
};

bool likeCorner(const std::array<int, 5>& runs, double* module)  // 1 : 1 : 3 : 1 : 1
{
    const int sum = std::accumulate(runs.begin(), runs.end(), 0);
    if (sum < 7)
        return false;
    const double m = sum / 7.0, off = m * 0.6;
    *module = m;
    return std::abs(runs[0] - m) < off && std::abs(runs[1] - m) < off && std::abs(runs[2] - 3 * m) < 3 * off &&
           std::abs(runs[3] - m) < off && std::abs(runs[4] - m) < off;
}

// Through (x, y), down (or across): the middle of the pattern there
std::optional<double> crossing(const Bits& b, int x, int y, bool down, double* module)
{
    auto at = [&](int i) { return down ? b.at(x, i) : b.at(i, y); };
    const int from = down ? y : x, end = down ? b.h : b.w;
    if (!at(from))
        return std::nullopt;
    std::array<int, 5> runs{};
    int lo = from, hi = from;
    while (lo >= 0 && at(lo))
        --lo;
    while (hi < end && at(hi))
        ++hi;
    runs[2] = hi - lo - 1;
    const int first = lo, last = hi;
    while (lo >= 0 && !at(lo))
        --lo;
    runs[1] = first - lo;
    int i = lo;
    while (i >= 0 && at(i))
        --i;
    runs[0] = lo - i;
    while (hi < end && !at(hi))
        ++hi;
    runs[3] = hi - last;
    i = hi;
    while (i < end && at(i))
        ++i;
    runs[4] = i - hi;
    if (!likeCorner(runs, module))
        return std::nullopt;
    return (first + 1 + last) / 2.0;
}

std::vector<Corner> corners(const Bits& b)
{
    std::vector<Corner> out;
    const int step = std::max(1, b.h / 500);
    for (int y = 0; y < b.h; y += step) {
        std::array<int, 5> runs{};
        int run = 0, n = 0;
        bool dark = false;
        for (int x = 0; x <= b.w; ++x) {
            const bool now = x < b.w && b.at(x, y);
            if (x < b.w && now == dark) {
                ++run;
                continue;
            }
            // a run has ended; the five last, if this one was dark
            std::rotate(runs.begin(), runs.begin() + 1, runs.end());
            runs[4] = run;
            ++n;
            double m = 0;
            if (dark && n >= 5 && likeCorner(runs, &m)) {
                const int cx = x - runs[4] - runs[3] - runs[2] / 2 - 1;
                double mv = 0, mh = 0;
                if (auto cy = crossing(b, cx, y, true, &mv)) {
                    if (auto across = crossing(b, cx, (int)*cy, false, &mh); across && mv < 2 * mh && mh < 2 * mv) {
                        const Corner c{{*across, *cy}, (mv + mh) / 2, 1};
                        auto it = std::find_if(out.begin(), out.end(), [&](const Corner& o) {
                            return distance(o.at, c.at) < 2 * o.module && c.module < 1.6 * o.module && o.module < 1.6 * c.module;
                        });
                        if (it == out.end()) {
                            out.push_back(c);
                        } else {
                            const double k = 1.0 / ++it->seen;
                            it->at.x += (c.at.x - it->at.x) * k;
                            it->at.y += (c.at.y - it->at.y) * k;
                            it->module += (c.module - it->module) * k;
                        }
                    }
                }
            }
            dark = now;
            run = 1;
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Corner& p, const Corner& q) { return p.seen > q.seen; });
    if (out.size() > 9)
        out.resize(9);
    return out;
}

// From modules to the picture: a square seen askew (projective)
struct Mapping {
    std::array<double, 9> m{};
    Point operator()(double x, double y) const
    {
        const double k = m[6] * x + m[7] * y + m[8];
        return {(m[0] * x + m[1] * y + m[2]) / k, (m[3] * x + m[4] * y + m[5]) / k};
    }
};

std::optional<Mapping> mapping(const std::array<Point, 4>& from, const std::array<Point, 4>& to)
{
    std::array<std::array<double, 9>, 8> a{};
    for (size_t i = 0; i < 4; ++i) {
        const auto [x, y] = from[i];
        const auto [u, v] = to[i];
        a[2 * i] = {x, y, 1, 0, 0, 0, -u * x, -u * y, u};
        a[2 * i + 1] = {0, 0, 0, x, y, 1, -v * x, -v * y, v};
    }
    for (size_t c = 0; c < 8; ++c) {
        size_t p = c;
        for (size_t r = c + 1; r < 8; ++r)
            if (std::abs(a[r][c]) > std::abs(a[p][c]))
                p = r;
        if (std::abs(a[p][c]) < 1e-9)
            return std::nullopt;
        std::swap(a[c], a[p]);
        for (size_t r = 0; r < 8; ++r) {
            if (r == c)
                continue;
            const double k = a[r][c] / a[c][c];
            for (size_t j = c; j < 9; ++j)
                a[r][j] -= k * a[c][j];
        }
    }
    Mapping out;
    for (size_t i = 0; i < 8; ++i)
        out.m[i] = a[i][8] / a[i][i];
    out.m[8] = 1;
    return out;
}

double darkness(const Bits& b, const Mapping& to, double x, double y)  // of the module there, 0 to 1
{
    int n = 0;
    for (auto [dx, dy] : {std::pair{0.0, 0.0}, {-0.22, 0.0}, {0.22, 0.0}, {0.0, -0.22}, {0.0, 0.22}}) {
        const auto p = to(x + dx, y + dy);
        n += b.at((int)std::floor(p.x), (int)std::floor(p.y));
    }
    return n / 5.0;
}

std::optional<std::string> textOf(const Grid& g, const std::vector<bool>& dark)
{
    // the mask, by the nearer of the two places it is written
    int mask = -1, nearest = 4;
    for (int candidate = 0; candidate < 8; ++candidate) {
        Grid f(g.version);
        putFormat(f, formatBits(candidate));
        int off1 = 0, off2 = 0;
        for (int y = 0; y < g.size; ++y)
            for (int x = 0; x < g.size; ++x)
                if (f.pattern[f.at(x, y)] && !(x == 8 && y == g.size - 8))
                    (x <= 8 && y <= 8 ? off1 : off2) += f.dark[f.at(x, y)] != dark[f.at(x, y)];
        if (const int off = std::min(off1, off2); off < nearest) {
            nearest = off;
            mask = candidate;
        }
    }
    if (mask < 0)
        return std::nullopt;
    const auto v = (size_t)g.version;
    const int all = dataModules(g.version) / 8, blocks = kBlocks[v], check = kCheckBytes[v];
    std::vector<uint8_t> bytes((size_t)all, 0);
    size_t i = 0;
    eachDataModule(g, [&](int x, int y) {
        if (i < bytes.size() * 8 && dark[g.at(x, y)] != masked(mask, x, y))
            bytes[i / 8] |= (uint8_t)(1 << (7 - i % 8));
        ++i;
    });
    const int shorter = blocks - all % blocks, shortData = all / blocks - check;
    std::vector<std::vector<uint8_t>> parts((size_t)blocks);
    size_t k = 0;
    for (int n = 0; n <= shortData; ++n)
        for (int b = 0; b < blocks; ++b)
            if (n < shortData || b >= shorter)
                parts[(size_t)b].push_back(bytes[k++]);
    for (int n = 0; n < check; ++n)
        for (auto& p : parts)
            p.push_back(bytes[k++]);
    std::vector<uint8_t> data;
    for (auto& p : parts) {
        if (!correct(p, check))
            return std::nullopt;
        data.insert(data.end(), p.begin(), p.end() - check);
    }
    size_t at = 0;
    auto take = [&](int bits) {
        unsigned value = 0;
        for (int b = 0; b < bits; ++b, ++at)
            value = value << 1 | (at < data.size() * 8 ? data[at / 8] >> (7 - at % 8) & 1u : 0u);
        return value;
    };
    if (take(4) != 4)
        return std::nullopt;  // (numbers, letters, another's: none of ours)
    const size_t n = take(g.version < 10 ? 8 : 16);
    if (at + 8 * n > data.size() * 8)
        return std::nullopt;
    std::string out;
    for (size_t c = 0; c < n; ++c)
        out.push_back((char)take(8));
    return out;
}

std::optional<std::string> readAt(const Bits& b, const Corner& tl, const Corner& tr, const Corner& bl, int version)
{
    const Grid g = patterns(version);
    const double end = g.size - 3.5;
    Point fourth{tr.at.x + bl.at.x - tl.at.x, tr.at.y + bl.at.y - tl.at.y};
    double fourthAt = end;
    auto map = [&] {
        const std::array<Point, 4> modules = {{{3.5, 3.5}, {end, 3.5}, {3.5, end}, {fourthAt, fourthAt}}}, pixels = {{tl.at, tr.at, bl.at, fourth}};
        return mapping(modules, pixels);
    };
    auto to = map();
    if (!to)
        return std::nullopt;
    if (version >= 2) {  // the fourth point: the small pattern near that corner, looked for about there
        const double at = g.size - 6.5;
        double best = -1;
        Point where;
        const double reach = 3 + g.size / 12.0;
        for (double dy = -reach; dy <= reach; dy += 0.5)
            for (double dx = -reach; dx <= reach; dx += 0.5) {
                double score = 0;
                for (int j = -2; j <= 2; ++j)
                    for (int i = -2; i <= 2; ++i) {
                        const auto p = (*to)(at + dx + i, at + dy + j);
                        score += b.at((int)std::floor(p.x), (int)std::floor(p.y)) == (std::max(std::abs(i), std::abs(j)) != 1);
                    }
                score -= 0.02 * std::hypot(dx, dy);
                if (score > best) {
                    best = score;
                    where = (*to)(at + dx, at + dy);
                }
            }
        if (best >= 21) {
            // its middle more exactly: that of the dark module there
            const int x0 = (int)std::floor(where.x), y0 = (int)std::floor(where.y), most = (int)(3 * tl.module + 3);
            auto middle = [&](bool down) {
                int lo = 0, hi = 0;
                while (lo > -most && (down ? b.at(x0, y0 + lo) : b.at(x0 + lo, y0)))
                    --lo;
                while (hi < most && (down ? b.at(x0, y0 + hi) : b.at(x0 + hi, y0)))
                    ++hi;
                return (lo + hi) / 2.0;
            };
            if (b.at(x0, y0)) {
                where.x = x0 + middle(false) + 0.5;
                where.y = y0 + middle(true) + 0.5;
            }
            fourth = where;
            fourthAt = at;
            if (auto finer = map())
                to = finer;
        }
    }
    std::vector<bool> dark((size_t)(g.size * g.size));
    for (int y = 0; y < g.size; ++y)
        for (int x = 0; x < g.size; ++x)
            dark[g.at(x, y)] = darkness(b, *to, x + 0.5, y + 0.5) > 0.5;
    return textOf(g, dark);
}

std::optional<std::string> readFrom(const Bits& b)
{
    const auto found = corners(b);
    struct Three {
        size_t tl, tr, bl;
        double off;
    };
    std::vector<Three> threes;
    for (size_t i = 0; i < found.size(); ++i)
        for (size_t j = 0; j < found.size(); ++j)
            for (size_t k = j + 1; k < found.size(); ++k) {
                if (i == j || i == k)
                    continue;
                const auto &c = found[i], &p = found[j], &q = found[k];
                const double a = distance(c.at, p.at), d = distance(c.at, q.at);
                const double m = std::max({c.module, p.module, q.module}) / std::min({c.module, p.module, q.module});
                if (a < 10 * c.module || d < 10 * c.module || m > 1.9 || a > 2 * d || d > 2 * a)
                    continue;
                const double ux = p.at.x - c.at.x, uy = p.at.y - c.at.y, vx = q.at.x - c.at.x, vy = q.at.y - c.at.y;
                const double cosine = std::abs((ux * vx + uy * vy) / (a * d));
                if (cosine > 0.5)
                    continue;
                const bool turned = ux * vy - uy * vx < 0;
                threes.push_back({i, turned ? k : j, turned ? j : k, cosine + std::abs(std::log(a / d)) + (m - 1)});
            }
    std::stable_sort(threes.begin(), threes.end(), [](const Three& p, const Three& q) { return p.off < q.off; });
    if (threes.size() > 6)
        threes.resize(6);
    for (auto& t : threes) {
        const auto &tl = found[t.tl], &tr = found[t.tr], &bl = found[t.bl];
        // (a turned code's modules are measured across it: longer, by the turn)
        const double angle = std::atan2(tr.at.y - tl.at.y, tr.at.x - tl.at.x), turn = std::max(std::abs(std::cos(angle)), std::abs(std::sin(angle)));
        const double module = (tl.module + tr.module + bl.module) / 3 * turn;
        const double wide = (distance(tl.at, tr.at) + distance(tl.at, bl.at)) / 2 / module + 7;
        const int guess = (int)std::lround((wide - 17) / 4);
        for (int off : {0, 1, -1, 2, -2})
            if (const int version = guess + off; version >= 1 && version <= kMostVersion)
                if (auto text = readAt(b, tl, tr, bl, version))
                    return text;
    }
    return std::nullopt;
}

} // namespace

std::optional<std::string> decode(const uint8_t* gray, int width, int height, int stride)
{
    if (!gray || width < 21 || height < 21 || stride < width || width > 20000 || height > 20000)
        return std::nullopt;
    for (double part : {0.2, 0.0, 0.5})
        if (auto text = readFrom(blackAndWhite(gray, width, height, stride, part)))
            return text;
    return std::nullopt;
}

} // namespace on::qr
