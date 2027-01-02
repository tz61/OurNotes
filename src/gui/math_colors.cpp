#include "gui/math_colors.h"

#include <QHash>
#include <QRegularExpression>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/schema.h"

namespace on::gui {

namespace {

// xcolor's own names, then those of dvips, which begin with a capital (Red is not red)
const QHash<QString, QRgb>& names()
{
    static const QHash<QString, QRgb> all{
        {"black", 0x000000}, {"blue", 0x0000ff}, {"brown", 0xbf8040}, {"cyan", 0x00ffff}, {"darkgray", 0x404040}, {"gray", 0x808080},
        {"green", 0x00ff00}, {"lightgray", 0xbfbfbf}, {"lime", 0xbfff00}, {"magenta", 0xff00ff}, {"olive", 0x808000}, {"orange", 0xff8000},
        {"pink", 0xffbfbf}, {"purple", 0xbf0040}, {"red", 0xff0000}, {"teal", 0x008080}, {"violet", 0x800080}, {"white", 0xffffff},
        {"yellow", 0xffff00},
        {"Apricot", 0xfbb982}, {"Aquamarine", 0x00b5be}, {"Bittersweet", 0xc04f17}, {"Black", 0x221e1f}, {"Blue", 0x2d2f92},
        {"BlueGreen", 0x00b3b8}, {"BlueViolet", 0x473992}, {"BrickRed", 0xb6321c}, {"Brown", 0x792500}, {"BurntOrange", 0xf7921d},
        {"CadetBlue", 0x74729a}, {"CarnationPink", 0xf282b4}, {"Cerulean", 0x00a2e3}, {"CornflowerBlue", 0x41b0e4}, {"Cyan", 0x00aeef},
        {"Dandelion", 0xfdbc42}, {"DarkOrchid", 0xa4538a}, {"Emerald", 0x00a99d}, {"ForestGreen", 0x009b55}, {"Fuchsia", 0x8c368c},
        {"Goldenrod", 0xffdf42}, {"Gray", 0x949698}, {"Green", 0x00a64f}, {"GreenYellow", 0xdfe674}, {"JungleGreen", 0x00a99a},
        {"Lavender", 0xf49ec4}, {"LimeGreen", 0x8dc73e}, {"Magenta", 0xec008c}, {"Mahogany", 0xa9341f}, {"Maroon", 0xaf3235},
        {"Melon", 0xf89e7b}, {"MidnightBlue", 0x006795}, {"Mulberry", 0xa93c93}, {"NavyBlue", 0x006eb8}, {"OliveGreen", 0x3c8031},
        {"Orange", 0xf58137}, {"OrangeRed", 0xed135a}, {"Orchid", 0xaf72b0}, {"Peach", 0xf7965a}, {"Periwinkle", 0x7977b8},
        {"PineGreen", 0x008b72}, {"Plum", 0x92268f}, {"ProcessBlue", 0x00b0f0}, {"Purple", 0x99479b}, {"RawSienna", 0x974006},
        {"Red", 0xed1b23}, {"RedOrange", 0xf26035}, {"RedViolet", 0xa1246b}, {"Rhodamine", 0xef559f}, {"RoyalBlue", 0x0071bc},
        {"RoyalPurple", 0x613f99}, {"RubineRed", 0xed017d}, {"Salmon", 0xf69289}, {"SeaGreen", 0x3fbc9d}, {"Sepia", 0x671800},
        {"SkyBlue", 0x46c5dd}, {"SpringGreen", 0xc6dc67}, {"Tan", 0xda9d76}, {"TealBlue", 0x00aeb3}, {"Thistle", 0xd883b7},
        {"Turquoise", 0x00b4ce}, {"Violet", 0x58429b}, {"VioletRed", 0xef58a0}, {"White", 0xffffff}, {"WildStrawberry", 0xee2967},
        {"Yellow", 0xfff200}, {"YellowGreen", 0x98cc70}, {"YellowOrange", 0xfaa21a}};
    return all;
}

std::optional<QColor> named(const QString& name)
{
    if (auto it = names().constFind(name); it != names().constEnd())
        return QColor(QRgb(0xff000000 | *it));
    static const QRegularExpression word("^[A-Za-z]+[0-9]?$");
    if (!word.match(name).hasMatch() || name.compare("transparent", Qt::CaseInsensitive) == 0)
        return std::nullopt;
    if (const QColor c(name.toLower()); c.isValid())  // (those of the web, svgnames)
        return c;
    for (auto it = names().constBegin(); it != names().constEnd(); ++it)
        if (it.key().compare(name, Qt::CaseInsensitive) == 0)
            return QColor(QRgb(0xff000000 | it.value()));
    return std::nullopt;
}

QColor ofParts(qreal r, qreal g, qreal b)
{
    auto in = [](qreal v) { return float(std::clamp<qreal>(v, 0, 1)); };
    return QColor::fromRgbF(in(r), in(g), in(b));
}

qreal light(const QColor& c)
{
    auto part = [](qreal v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    return 0.2126 * part(c.redF()) + 0.7152 * part(c.greenF()) + 0.0722 * part(c.blueF());
}

qreal contrast(const QColor& a, const QColor& b)
{
    const qreal x = light(a) + 0.05, y = light(b) + 0.05;
    return std::max(x, y) / std::min(x, y);
}

constexpr qreal kReadable = 3;

QColor mixed(const QColor& a, const QColor& b, qreal of)
{
    return ofParts(a.redF() + (b.redF() - a.redF()) * of, a.greenF() + (b.greenF() - a.greenF()) * of, a.blueF() + (b.blueF() - a.blueF()) * of);
}

QColor readable(const QColor& c, const QColor& ground, const QColor& text)
{
    if (contrast(c, ground) >= kReadable)
        return c;
    if (c.hsvSaturation() < 16)  // (black, white, a grey: of no colour to keep)
        return text;
    const QColor away = light(ground) < 0.18 ? Qt::white : Qt::black;
    QColor shown = c;
    for (qreal of = 0.05; of < 1 && contrast(shown, ground) < kReadable; of += 0.05)
        shown = mixed(c, away, of);
    return shown;
}

// --- reading LaTeX ---------------------------------------------------------------------------

qsizetype skipSpace(const QString& s, qsizetype i)
{
    while (i < s.size() && s[i].isSpace())
        ++i;
    return i;
}

// The end of the command that begins at i (its \)
qsizetype commandEnd(const QString& s, qsizetype i)
{
    qsizetype j = i + 1;
    if (j >= s.size() || !s[j].isLetter())
        return std::min(j + 1, s.size());
    while (j < s.size() && s[j].isLetter())
        ++j;
    return j;
}

// What is between an `open` at i and its `close`; i after it. None: i as it was.
std::optional<QString> between(const QString& s, qsizetype& i, QChar open, QChar close)
{
    if (i >= s.size() || s[i] != open)
        return std::nullopt;
    int depth = 0;
    for (qsizetype j = i; j < s.size(); ++j) {
        if (s[j] == '\\') {
            ++j;
        } else if (s[j] == '{' || s[j] == open) {
            ++depth;
        } else if ((s[j] == '}' || s[j] == close) && --depth == 0) {
            auto out = s.mid(i + 1, j - i - 1);
            i = j + 1;
            return out;
        }
    }
    return std::nullopt;
}

// An argument: a group, a sign, or a command with the groups right after it
std::optional<QString> argument(const QString& s, qsizetype& i)
{
    qsizetype j = skipSpace(s, i);
    if (j >= s.size() || s[j] == '}' || s[j] == '&')
        return std::nullopt;
    if (s[j] == '{') {
        auto out = between(s, j, '{', '}');
        if (out)
            i = j;
        return out;
    }
    qsizetype end = s[j] == '\\' ? commandEnd(s, j) : j + (s[j].isHighSurrogate() ? 2 : 1);
    if (s[j] == '\\')
        while (between(s, end, '{', '}')) {}
    end = std::min(end, s.size());
    auto out = s.mid(j, end - j);
    i = end;
    return out;
}

// Where what begins at i ends: with its group, its cell or its row; at the \right of its \left
qsizetype groupEnd(const QString& s, qsizetype i)
{
    int groups = 0, environments = 0, fences = 0;
    for (; i < s.size(); ++i) {
        const auto rest = QStringView(s).mid(i);
        const bool top = groups == 0 && environments == 0 && fences == 0;
        if (s[i] == '{') {
            ++groups;
        } else if (s[i] == '}') {
            if (groups-- == 0)
                return i;
        } else if (s[i] == '&' && top) {
            return i;
        } else if (s[i] == '\\') {
            const auto end = commandEnd(s, i);
            const auto name = rest.mid(1, end - i - 1);
            if (name == u"begin") {
                ++environments;
            } else if (name == u"end") {
                if (environments-- == 0)
                    return i;
            } else if (name == u"left") {
                ++fences;
            } else if (name == u"right") {
                if (fences-- == 0)
                    return i;
            } else if (top && (name == u"\\" || name == u"cr" || name == u"middle" || name == u"newline")) {
                return i;
            }
            i = end - 1;
        }
    }
    return s.size();
}

struct Drawing {
    QHash<QString, QColor> own;  // (those of \definecolor)

    std::optional<QColor> color(const QString& written, const QString& model) const
    {
        if (model.isEmpty()) {
            if (auto it = own.constFind(written.trimmed()); it != own.constEnd())
                return *it;
            if (auto c = ownColorNamed(written.trimmed()))
                return c;
        }
        return latexColor(written, model);
    }
    // A colour of signs, as it can be read; ours, as in words: as they are
    QColor shown(const std::optional<QColor>& c, const QString& written, const QString& model, const QColor& ground, const QColor& text) const
    {
        if (c && ground == page && model.isEmpty() && !own.contains(written.trimmed()) && ownColorNamed(written.trimmed()))
            return *c;
        return readable(c.value_or(text), ground, text);
    }
    QColor page;  // (what the formula is on)

    // The words of a colour: where they have cells and rows, those of each
    QString inColor(const QString& words, const QColor& c, const QColor& ground, const QColor& text) const
    {
        QString out;
        for (qsizetype i = 0; i < words.size();) {
            qsizetype end = groupEnd(words, i);
            if (end < words.size() && words[end] == '}')  // (one too many: as it is)
                end = words.size();
            const auto part = words.mid(i, end - i);
            if (part.trimmed().isEmpty())
                out += part;
            else
                out += "\\textcolor{" + c.name() + "}{" + draw(part, ground, text) + "}";
            i = end;
            if (i < words.size()) {  // an &, or \\ and its [length]
                qsizetype next = words[i] == '\\' ? commandEnd(words, i) : i + 1;
                if (QStringView(words).mid(i, next - i) == u"\\\\") {
                    qsizetype length = skipSpace(words, next);
                    if (between(words, length, '[', ']'))
                        next = length;
                }
                out += words.mid(i, next - i);
                i = next;
            }
        }
        return out.isEmpty() ? QString("{}") : out;
    }

    QString draw(const QString& s, const QColor& ground, const QColor& text) const
    {
        QString out;
        for (qsizetype i = 0; i < s.size();) {
            if (s[i] != '\\') {
                out += s[i++];
                continue;
            }
            const auto end = commandEnd(s, i);
            const auto name = s.mid(i + 1, end - i - 1);
            const bool words = name == "textcolor" || name == "fgcolor", from = name == "color";
            const bool box = name == "colorbox" || name == "bgcolor", framed = name == "fcolorbox";
            const bool cells = name == "rowcolor" || name == "cellcolor" || name == "columncolor" || name == "arrayrulecolor";
            qsizetype j = skipSpace(s, end);
            const auto model = words || from || box || framed || cells ? between(s, j, '[', ']').value_or(QString()) : QString();
            const auto written = words || from || box || framed || cells ? argument(s, j) : std::nullopt;
            if (!written) {
                out += s.mid(i, end - i);
                i = end;
                continue;
            }
            const auto c = color(*written, model);
            if (from) {
                const auto to = groupEnd(s, j);
                const auto rest = s.mid(j, to - j);
                if (rest.trimmed().isEmpty()) {  // (of a column, in what an array begins with)
                    out += "\\color{" + shown(c, *written, model, ground, text).name() + "}" + rest;
                } else {
                    out += c ? "\\textcolor{" + shown(c, *written, model, ground, text).name() + "}{" + draw(rest, ground, text) + "}"
                             : draw(rest, ground, text);
                }
                j = to;
            } else if (words) {
                const auto of = argument(s, j);
                out += inColor(of.value_or(QString()), shown(c, *written, model, ground, text), ground, text);
            } else if (cells) {
                out += "\\" + name + "{" + c.value_or(ground).name() + "}";
            } else {
                auto behind = framed ? argument(s, j) : written;
                const auto fill = framed ? color(behind.value_or(QString()), model).value_or(ground) : c.value_or(ground);
                const auto of = argument(s, j).value_or(QString());
                static const QColor dark("#15171c"), pale("#ffffff");
                const QColor on = contrast(text, fill) >= kReadable ? text : contrast(dark, fill) > contrast(pale, fill) ? dark : pale;
                out += (framed ? "\\fcolorbox{" + c.value_or(text).name() + "}{" : "\\colorbox{") + fill.name() + "}{" +
                       (on == text ? draw(of, fill, on) : inColor(of, on, fill, on)) + "}";
            }
            i = j;
        }
        return out;
    }
};

} // namespace

QString latexNameOf(const QColor& color)
{
    for (auto& known : schema::kAnnotationColors)
        if (QColor(QString(known.hex)).rgb() == color.rgb()) {
            const auto name = QString(known.name).toLower();
            return name == "purple" ? QString("violet") : name;  // (LaTeX's purple is a red)
        }
    return {};
}

std::optional<QColor> ownColorNamed(const QString& name)
{
    for (auto& known : schema::kAnnotationColors)
        if (const QString own = QString(known.name).toLower(); own == name || (own == "purple" && name == "violet"))
            return QColor(QString(known.hex));
    return std::nullopt;
}

std::optional<QColor> latexColor(const QString& written, const QString& model)
{
    const QString s = written.trimmed();
    auto numbers = [&](int count) {
        std::vector<qreal> out;
        for (auto& part : s.split(',')) {
            bool ok = false;
            const qreal v = part.trimmed().toDouble(&ok);
            if (!ok || !std::isfinite(v))
                return std::vector<qreal>();
            out.push_back(v);
        }
        return int(out.size()) == count ? out : std::vector<qreal>();
    };
    static const QRegularExpression hex("^#?([0-9A-Fa-f]{6})$"), few("^#([0-9A-Fa-f]{3})$");
    if (model.trimmed() == "HTML") {
        const auto m = hex.match(s);
        return m.hasMatch() ? std::optional(QColor("#" + m.captured(1))) : std::nullopt;
    }
    if (model.trimmed() == "RGB") {
        const auto v = numbers(3);
        return v.empty() ? std::nullopt : std::optional(ofParts(v[0] / 255, v[1] / 255, v[2] / 255));
    }
    if (model.trimmed() == "rgb") {
        const auto v = numbers(3);
        return v.empty() ? std::nullopt : std::optional(ofParts(v[0], v[1], v[2]));
    }
    if (model.trimmed() == "gray") {
        const auto v = numbers(1);
        return v.empty() ? std::nullopt : std::optional(ofParts(v[0], v[0], v[0]));
    }
    if (model.trimmed() == "cmyk") {
        const auto v = numbers(4);
        return v.empty() ? std::nullopt : std::optional(ofParts(1 - v[0] - v[3], 1 - v[1] - v[3], 1 - v[2] - v[3]));
    }
    if (few.match(s).hasMatch() || (s.startsWith('#') && hex.match(s).hasMatch()))
        return QColor(s);
    // red!50!blue: half of it and half of blue; red!50: half of it and half white
    const auto parts = s.split('!');
    auto c = named(parts.front().trimmed());
    for (qsizetype i = 1; c && i < parts.size(); i += 2) {
        bool ok = false;
        const qreal of = parts[i].trimmed().toDouble(&ok);
        const auto with = i + 1 < parts.size() ? named(parts[i + 1].trimmed()) : std::optional(QColor(Qt::white));
        if (!ok || !with || !(of >= 0 && of <= 100))
            return std::nullopt;
        c = mixed(*with, *c, of / 100);
    }
    if (!c && hex.match(s).hasMatch())  // (as MicroTeX had it)
        return QColor("#" + s);
    if (const auto v = numbers(3); !c && !v.empty())
        return *std::max_element(v.begin(), v.end()) > 1 ? ofParts(v[0] / 255, v[1] / 255, v[2] / 255) : ofParts(v[0], v[1], v[2]);
    return c;
}

QString drawnColors(const QString& latex, const QColor& text)
{
    if (!latex.contains(QLatin1String("color")))
        return latex;
    Drawing drawing;
    QString tex = latex;
    static const QRegularExpression define(R"(\\definecolor\s*\{([^{}]*)\}\s*\{([^{}]*)\}\s*\{([^{}]*)\})");
    for (auto it = define.globalMatch(latex); it.hasNext();) {
        const auto m = it.next();
        if (auto c = latexColor(m.captured(3), m.captured(2)))
            drawing.own.insert(m.captured(1).trimmed(), *c);
    }
    tex.remove(define);
    const QColor ink(text.rgb());
    drawing.page = light(ink) > 0.18 ? QColor("#202227") : QColor(Qt::white);
    return drawing.draw(tex, drawing.page, ink);
}

} // namespace on::gui
