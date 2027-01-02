#include "gui/even_lines.h"

#include <QByteArray>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QGuiApplication>
#include <QHash>
#include <QTextLayout>

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace on::gui {

namespace {

constexpr int kEm = 2048;  // units

// What a line takes, and where its lines under and through the words go: in units
struct Measures {
    int ascent = 0, descent = 0, leading = 0;
    int xHeight = 0, capHeight = 0, averageWidth = 0;
    int underline = 0, thickness = 0, strikeOut = 0;
};

class Table {
public:
    Table& u16(int v)
    {
        bytes_.append(char(v >> 8 & 0xff)).append(char(v & 0xff));
        return *this;
    }
    Table& u32(quint32 v) { return u16(int(v >> 16)).u16(int(v & 0xffff)); }
    Table& raw(const QByteArray& b)
    {
        bytes_.append(b);
        return *this;
    }
    Table& zeros(int n)
    {
        bytes_.append(n, '\0');
        return *this;
    }
    const QByteArray& bytes() const { return bytes_; }

private:
    QByteArray bytes_;
};

quint32 checksum(const QByteArray& b)
{
    quint32 sum = 0;
    for (qsizetype i = 0; i < b.size(); ++i)
        sum += quint32(uchar(b[i])) << (24 - 8 * (i % 4));
    return sum;
}

// A TrueType font with these measures and no letters: whatever is written in it is drawn in
// the next font of the list. (One sign, empty, at a place no text uses: some systems take no
// font without any.)
QByteArray emptyFont(const QString& family, const Measures& m)
{
    constexpr int kSign = 0xf5a3;  // (private use)
    std::vector<std::pair<QByteArray, QByteArray>> tables;  // by name, as they have to stand

    tables.emplace_back("OS/2", Table()
                                    .u16(4)
                                    .u16(m.averageWidth)
                                    .u16(400).u16(5).u16(0)  // regular, not condensed, free to embed
                                    .zeros(16)  // (raised and lowered letters)
                                    .u16(m.thickness).u16(m.strikeOut)
                                    .u16(0).zeros(10)  // class, look
                                    .u32(0).u32(1u << 28).u32(0).u32(0)  // letters it has: private use
                                    .raw("OURN")
                                    .u16(0x40)  // regular
                                    .u16(kSign).u16(kSign)
                                    .u16(m.ascent).u16(-m.descent).u16(m.leading)
                                    .u16(m.ascent).u16(m.descent)
                                    .u32(1).u32(0)  // (code pages: Latin 1, or Windows takes it for a set of symbols)
                                    .u16(m.xHeight).u16(m.capHeight)
                                    .u16(0).u16(0).u16(0)
                                    .bytes());
    tables.emplace_back("cmap", Table()
                                    .u16(0).u16(1)
                                    .u16(3).u16(1).u32(12)
                                    .u16(4).u16(32).u16(0)
                                    .u16(4).u16(4).u16(1).u16(0)
                                    .u16(kSign).u16(0xffff).u16(0)
                                    .u16(kSign).u16(0xffff)
                                    .u16(1 - kSign).u16(1)
                                    .u16(0).u16(0)
                                    .bytes());
    tables.emplace_back("glyf", Table().zeros(4).bytes());  // (none has an outline)
    const int widest = std::max(m.averageWidth, 1);
    tables.emplace_back("head", Table()
                                    .u32(0x00010000).u32(0x00010000).u32(0).u32(0x5f0f3cf5)
                                    .u16(3).u16(kEm)
                                    .zeros(16)  // (when it was made)
                                    .zeros(8)
                                    .u16(0).u16(8).u16(2).u16(0).u16(0)
                                    .bytes());
    tables.emplace_back("hhea", Table()
                                    .u32(0x00010000)
                                    .u16(m.ascent).u16(-m.descent).u16(m.leading)
                                    .u16(widest).u16(0).u16(0).u16(0)
                                    .u16(1).u16(0).u16(0)
                                    .zeros(8)
                                    .u16(0).u16(2)
                                    .bytes());
    tables.emplace_back("hmtx", Table().u16(widest).u16(0).u16(widest).u16(0).bytes());
    tables.emplace_back("loca", Table().u16(0).u16(0).u16(0).bytes());
    tables.emplace_back("maxp", Table().u32(0x00010000).u16(2).zeros(8).u16(2).zeros(16).bytes());
    {
        const QString postscript = QString(family).remove(' ') + "-Regular";
        const std::pair<int, QString> names[] = {{1, family}, {2, "Regular"}, {3, postscript}, {4, family}, {5, "Version 1.0"}, {6, postscript}};
        Table t, words;
        t.u16(0).u16(int(std::size(names))).u16(6 + 12 * int(std::size(names)));
        for (auto& [id, name] : names) {
            const int at = int(words.bytes().size());
            for (auto c : name)
                words.u16(c.unicode());
            t.u16(3).u16(1).u16(0x409).u16(id).u16(int(name.size()) * 2).u16(at);
        }
        tables.emplace_back("name", t.raw(words.bytes()).bytes());
    }
    tables.emplace_back("post", Table().u32(0x00030000).u32(0).u16(m.underline).u16(m.thickness).zeros(20).bytes());

    const int count = int(tables.size());
    int power = 1, log = 0;
    while (power * 2 <= count)
        power *= 2, ++log;
    Table directory, body;
    directory.u32(0x00010000).u16(count).u16(power * 16).u16(log).u16((count - power) * 16);
    const int start = 12 + 16 * count;
    qsizetype head = 0;
    for (auto& [name, data] : tables) {
        const auto at = start + body.bytes().size();
        if (name == "head")
            head = at;
        directory.raw(name).u32(checksum(data)).u32(quint32(at)).u32(quint32(data.size()));
        body.raw(data).zeros(int(-data.size() & 3));
    }
    auto file = directory.bytes() + body.bytes();
    const auto all = 0xb1b0afbau - checksum(file);
    for (int i = 0; i < 4; ++i)
        file[head + 8 + i] = char(all >> (24 - 8 * i) & 0xff);
    return file;
}

constexpr int kPixels = 1000;  // measured at this size

// (ascent, descent, leading) of a line with this text
std::array<qreal, 3> lineOf(const QFont& font, const QString& text)
{
    QTextLayout layout(text, font);
    layout.beginLayout();
    auto line = layout.createLine();
    line.setLeadingIncluded(true);
    line.setLineWidth(kPixels * 10);
    layout.endLayout();
    return {line.ascent(), line.descent(), std::max<qreal>(line.leading(), 0)};
}

// Nothing where a line with Chinese in it, or of Chinese alone, is as high as one without (Apple's own
// font). Chinese alone: where a font is not there, Qt takes another for it than for letters
std::optional<Measures> measuresOf(QFont font)
{
    font.setPixelSize(kPixels);
    font.setWeight(QFont::Normal);
    font.setItalic(false);
    font.setHintingPreference(QFont::PreferNoHinting);
    const auto letters = lineOf(font, QStringLiteral("Ag")), both = lineOf(font, QStringLiteral("Ag\u4e2d")), alone = lineOf(font, QStringLiteral("\u4e2d"));
    const auto alike = [&](auto& line) { return std::equal(letters.begin(), letters.end(), line.begin(), [](qreal a, qreal b) { return std::abs(a - b) < 1; }); };
    if (alike(both) && alike(alone))
        return std::nullopt;
    const qreal ascent = std::max(both[0], alone[0]), descent = std::max(both[1], alone[1]), leading = std::max(both[2], alone[2]);
    const QFontMetricsF own(font);
    auto units = [](qreal pixels) { return int(std::lround(pixels * kEm / kPixels)); };
    // (a little more than it: rounded to pixels, a line in it is never lower than a Chinese one)
    constexpr int kMore = 6;
    return Measures{units(ascent) + kMore, units(descent) + kMore, units(leading),
                    units(own.xHeight()), units(own.capHeight()), units(own.averageCharWidth()),
                    -units(own.underlinePos()), std::max(units(own.lineWidth()), 1), units(own.strikeOutPos())};
}

qreal widthOf(QFont font)
{
    font.setPixelSize(kPixels);
    font.setHintingPreference(QFont::PreferNoHinting);
    return QFontMetricsF(font).horizontalAdvance(QStringLiteral("Ag\u4e2d"));
}

QStringList withFamily(const QString& family, const QFont& font) { return QStringList{family} + font.families(); }

// The empty font for text in these fonts; none where it is not needed, or the system takes none
QString familyFor(const QFont& font)
{
    static QHash<QString, QString> made;
    const auto fonts = font.families().join('\n');
    if (auto it = made.constFind(fonts); it != made.constEnd())
        return *it;
    const auto family = QStringLiteral("OurNotes Lines %1").arg(made.size() + 1);
    auto& known = made[fonts];
    const auto measures = measuresOf(font);
    const int id = measures ? QFontDatabase::addApplicationFontFromData(emptyFont(family, *measures)) : -1;
    if (id < 0)
        return known;
    // only where the letters are still those of the font itself
    auto even = font;
    even.setFamilies(withFamily(QFontDatabase::applicationFontFamilies(id).value(0), font));
    if (std::abs(widthOf(even) - widthOf(font)) < 1)
        known = even.families().value(0);
    else
        QFontDatabase::removeApplicationFont(id);
    return known;
}

} // namespace

QFont evenLines(const QFont& font)
{
    if (font.families().value(0).startsWith("OurNotes Lines"))
        return font;
    const auto family = familyFor(font);
    if (family.isEmpty())
        return font;
    auto even = font;
    even.setFamilies(withFamily(family, font));
    return even;
}

} // namespace on::gui
