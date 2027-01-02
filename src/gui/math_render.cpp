#include "gui/math_render.h"

#include "core/formula_tag.h"
#include "gui/math_colors.h"

#include <QCache>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QFontDatabase>
#include <QFontMetricsF>
#include <QPaintEngine>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <memory>
#include <stdexcept>
#include <utility>

// latex.h first: MicroTeX's headers include their "common.h" by that name, which MSVC looks
// for in the folders of the files including them, this one's too, and finds OurNotes'
// gui/common.h there. latex.h, beside MicroTeX's, has it included first.
#include "latex.h"
#include "core/formula.h"
#include "core/macro.h"
#include "fonts/fonts.h"
#include "render.h"
#include "platform/qt/graphic_qt.h"

namespace on::gui {

namespace {

// MicroTeX loads its fonts from a resource folder at runtime.
QString findResources()
{
    QStringList candidates;
    if (qEnvironmentVariableIsSet("OURNOTES_MICROTEX_RES"))
        candidates << qEnvironmentVariable("OURNOTES_MICROTEX_RES");
    QString app = QCoreApplication::applicationDirPath();
    candidates << app + "/../share/ournotes/microtex"  // Linux install
               << app + "/microtex"                   // Windows
               << app + "/../Resources/microtex";     // macOS bundle
#ifdef OURNOTES_MICROTEX_BUILD_RES
    candidates << QStringLiteral(OURNOTES_MICROTEX_BUILD_RES);  // build tree
#endif
    for (auto& c : candidates)
        if (QFileInfo::exists(c + "/.clatexmath-res_root"))
            return QDir(c).absolutePath();
    return {};
}

// What a formula is drawn as: its colour is no part of how large it is
struct FormulaKey {
    QString latex;
    qreal pixelSize = 0, dpr = 1;
    QRgb color = 0;
    bool display = false;

    bool operator==(const FormulaKey& o) const
    {
        return pixelSize == o.pixelSize && dpr == o.dpr && color == o.color && display == o.display && latex == o.latex;
    }
    friend size_t qHash(const FormulaKey& k, size_t seed = 0) noexcept
    {
        return qHashMulti(seed, k.latex, k.pixelSize, k.dpr, k.color, k.display);
    }
};

// Where a formula's ink is, in the screen's pixels from where it is drawn, and its baseline there
struct Measured {
    QRect keep;
    qreal baseline = 0;
};

// The formulas drawn last, by their size in KB: room for the largest one drawn (see
// renderMath), and thousands of the usual ones. (Emptied at 500 formulas, a note with more
// rendered all of them again each time it was laid out, and large ones could take gigabytes.)
QCache<FormulaKey, MathImage>& cache()
{
    static QCache<FormulaKey, MathImage> c(160 * 1024);
    return c;
}

// How large they are, which laying a note out asks for: most are drawn later, or never
QCache<FormulaKey, Measured>& sizes()
{
    static QCache<FormulaKey, Measured> c(20000);
    return c;
}

int g_state = 0;  // 0 untried, 1 ready, -1 unavailable

// MicroTeX keeps QFonts in globals; free them while the application still exists.
void releaseMicroTeX()
{
    cache().clear();
    sizes().clear();
    if (g_state == 1)
        tex::LaTeX::release();
    g_state = 0;
}

bool initialise()
{
    if (g_state == 0) {
        auto res = findResources();
        g_state = -1;
        if (!res.isEmpty()) {
            try {
                tex::LaTeX::init(res.toStdString());
                // \magnification, \DeclareMathSizes: every formula after it resized
                tex::DefaultTeXFont::enableMagnification(false);
                g_state = 1;
                qAddPostRoutine(releaseMicroTeX);
            } catch (const std::exception&) {
            }
        }
    }
    return g_state == 1;
}

// Drawn on, it notes only how far the ink reaches: a formula is measured as it is drawn, in a
// fifth of the time.
class InkEngine : public QPaintEngine {
public:
    InkEngine() : QPaintEngine(AllFeatures) {}
    QRectF ink;  // in the device's pixels
    std::vector<MathSign>* signs = nullptr;  // (each by itself as well, in the colour told)
    QRgb color = 0;

    void put(const QRectF& r)
    {
        ink |= r;
        if (signs)
            signs->push_back({r, color});
    }
    void add(const QRectF& rect, bool stroked = true)
    {
        const auto pen = painter()->pen();
        const qreal line = stroked && pen.style() != Qt::NoPen ? std::max<qreal>(pen.widthF(), 0) / 2 : 0;
        const qreal room = stroked ? 1 : 0;  // (a line is put on whole pixels)
        put(painter()->combinedTransform().mapRect(rect.normalized().adjusted(-line, -line, line, line)).adjusted(-room, -room, room + 0.01, room + 0.01));
    }
    bool begin(QPaintDevice*) override { return true; }
    bool end() override { return true; }
    void updateState(const QPaintEngineState&) override {}
    Type type() const override { return User; }
    void drawPath(const QPainterPath& path) override
    {
        if (!path.isEmpty())  // (letters are such as well)
            add(path.boundingRect(), painter()->pen().style() != Qt::NoPen);
    }
    void drawRects(const QRectF* rects, int count) override
    {
        for (int i = 0; i < count; ++i)
            add(rects[i]);
    }
    void drawLines(const QLineF* lines, int count) override
    {
        for (int i = 0; i < count; ++i)
            add(QRectF(lines[i].p1(), lines[i].p2()));
    }
    void drawPolygon(const QPointF* points, int count, PolygonDrawMode) override { add(QPolygonF(QList<QPointF>(points, points + count)).boundingRect()); }
    void drawPixmap(const QRectF& rect, const QPixmap&, const QRectF&) override { add(rect, false); }
    // (text: as its outline, drawPath)
};

class InkDevice : public QPaintDevice {
public:
    explicit InkDevice(qreal dpr) : like_(1, 1, QImage::Format_ARGB32_Premultiplied) { like_.setDevicePixelRatio(dpr); }
    ~InkDevice() override = default;
    QPaintEngine* paintEngine() const override { return &engine_; }
    QRectF ink() const { return engine_.ink; }
    void add(const QRectF& rect) { engine_.put(rect); }
    void tell(std::vector<MathSign>* signs) { engine_.signs = signs; }
    void setColor(QRgb color) { engine_.color = color; }

protected:
    int metric(PaintDeviceMetric m) const override  // (fonts as large as on an image)
    {
        switch (m) {
        case PdmWidth: case PdmHeight: return 1 << 15;
        case PdmDpiX: return like_.logicalDpiX();
        case PdmDpiY: return like_.logicalDpiY();
        case PdmPhysicalDpiX: return like_.physicalDpiX();
        case PdmPhysicalDpiY: return like_.physicalDpiY();
        case PdmDevicePixelRatio: return like_.devicePixelRatio();
        case PdmDevicePixelRatioScaled: return int(like_.devicePixelRatioF() * devicePixelRatioFScale());
        case PdmNumColors: return like_.colorCount();
        case PdmDepth: return like_.depth();
        default: break;
        }
        // Newer Qt asks for the pixel ratio as the two halves of a double, by the two names after
        // PdmDevicePixelRatioScaled (and writes a warning each time where it gets no answer)
        const double ratio = like_.devicePixelRatioF();
        int halves[2];
        std::memcpy(halves, &ratio, sizeof ratio);
        const int after = int(m) - int(PdmDevicePixelRatioScaled);
        return after == 1 || after == 2 ? halves[int(m) & 1] : QPaintDevice::metric(m);  // (as QPaintDevice::encodeMetricF)
    }

private:
    QImage like_;
    mutable InkEngine engine_;
};

// Its signs measured once each: the same few hundred make up all formulas
class InkGraphics : public tex::Graphics2D_qt {
public:
    InkGraphics(QPainter* painter, InkDevice* device) : tex::Graphics2D_qt(painter), device_(device) {}

    void setColor(tex::color c) override
    {
        tex::Graphics2D_qt::setColor(c);
        device_->setColor(getColor());
    }

    void drawChar(wchar_t c, float x, float y) override
    {
        const auto* font = static_cast<const tex::Font_qt*>(getFont());
        if (font->getFile().isEmpty())
            return tex::Graphics2D_qt::drawChar(c, x, y);
        static QHash<std::pair<QString, quint64>, QRectF> signs;
        const std::pair<QString, quint64> key(font->getFile(), quint64(font->getSize() * 1024) << 32 | quint32(c));
        auto it = signs.constFind(key);
        if (it == signs.constEnd()) {
            InkDevice alone(1);
            QPainter p(&alone);
            tex::Graphics2D_qt g(&p);
            g.setFont(font);
            g.drawChar(c, 0, 0);
            it = signs.insert(key, alone.ink());
        }
        if (!it->isEmpty())
            device_->add(getQPainter()->combinedTransform().mapRect(it->translated(x, y)));
    }

private:
    InkDevice* device_;
};

// Shows the LaTeX source when it cannot be rendered.
MathImage sourceImage(const QString& latex, bool display, qreal pixelSize, qreal dpr, const QString& error)
{
    QFont font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    font.setPixelSize(std::max(8, int(pixelSize * 0.9)));
    QFontMetricsF fm(font);
    QString text = display ? "$$" + latex + "$$" : "$" + latex + "$";
    MathImage m;
    m.ok = false;
    m.error = error;
    m.width = std::ceil(fm.horizontalAdvance(text)) + 4;
    m.ascent = std::ceil(fm.ascent()) + 1;
    m.descent = std::ceil(fm.descent()) + 1;
    m.image = QImage(QSize(int(m.width * dpr), int((m.ascent + m.descent) * dpr)), QImage::Format_ARGB32_Premultiplied);
    m.image.setDevicePixelRatio(dpr);
    m.image.fill(QColor(220, 60, 60, 28));
    QPainter p(&m.image);
    p.setFont(font);
    p.setPen(QColor(200, 50, 50));
    p.drawText(QPointF(2, m.ascent), text);
    return m;
}

} // namespace

QString plainLineBreaks(QString latex)
{
    latex.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    for (QChar c : {QChar('\r'), QChar(QChar::LineSeparator), QChar(QChar::ParagraphSeparator)})
        latex.replace(c, QChar('\n'));
    return latex;
}

QString mathResourceName(const QString& latex, bool display)
{
    return QString(display ? "math:d:" : "math:i:") +
           QString::fromLatin1(plainLineBreaks(latex).toUtf8().toBase64(QByteArray::Base64UrlEncoding |
                                                                         QByteArray::OmitTrailingEquals));
}

bool parseMathResourceName(const QString& name, QString* latex, bool* display)
{
    if (!name.startsWith("math:i:") && !name.startsWith("math:d:"))
        return false;
    if (display)
        *display = name.startsWith("math:d:");
    if (latex)
        *latex = QString::fromUtf8(QByteArray::fromBase64(name.mid(7).toLatin1(), QByteArray::Base64UrlEncoding));
    return true;
}

// MicroTeX crashes on a style command (\displaystyle, \textstyle, ...) with nothing after it
// to style: followed by the end of a row or a cell (\\, \cr, \hline, &), of a group (}, \right)
// or of the formula. An empty group after it keeps it from that.
static QString guardStyles(QString tex)
{
    static const QRegularExpression re(
        R"((\\(?:display|text|script|scriptscript)style)(?![A-Za-z])(\s*)(?=\\\\|\\cr|\\hline|&|\}|\\right|$))");
    return tex.replace(re, "\\1{}\\2");
}

// The places in LaTeX that are in no group and no environment: `at` is given each, with the
// character there (a command's or an escaped one's is its \\); true ends it.
static void atTop(const QString& tex, const std::function<bool(qsizetype, QChar)>& at)
{
    int groups = 0, environments = 0;
    for (qsizetype i = 0; i < tex.size(); ++i) {
        const auto rest = QStringView(tex).mid(i);
        if (rest.startsWith(u"\\begin{"))
            ++environments;
        else if (rest.startsWith(u"\\end{"))
            environments = std::max(0, environments - 1);
        else if (tex[i] == '}')
            groups = std::max(0, groups - 1);
        else if (groups == 0 && environments == 0 && at(i, tex[i]))
            return;
        if (tex[i] == '{')
            ++groups;
        else if (tex[i] == '\\')
            ++i;
    }
}

QString mathBody(const QString& latex)
{
    return latex.contains("\\tag") ? QString::fromStdString(withoutFormulaTag(latex.toStdString())) : latex;
}

QString mathNumber(const QString& latex)
{
    if (!latex.contains("\\tag"))
        return {};
    const auto number = shownFormulaNumber(readFormulaTag(latex.toStdString()));
    // (3.1: no room after a full stop, as MicroTeX has it in a formula)
    return number.empty() ? QString() : "\\text{" + QString::fromStdString(number).replace(".", "{.}") + "}";
}

QString alignedLatex(const QString& latex)
{
    auto tag = readFormulaTag(latex.toStdString());  // (the number is the whole formula's, not in its lines)
    const QString body = tag.tagged ? QString::fromStdString(tag.body) : latex;
    bool marked = false;
    atTop(body, [&](qsizetype, QChar c) { return marked = c == '&'; });
    const QString whole = marked ? "\\begin{aligned} " + body.trimmed() + " \\end{aligned}" : body;
    if (!tag.tagged)
        return whole;
    tag.body = whole.toStdString();
    return QString::fromStdString(withFormulaTag(tag));
}

AlignedLine alignedLine(const QString& latex, int at)
{
    AlignedLine out;
    at = std::clamp(at, 0, int(latex.size()));
    static const QRegularExpression marks(R"((?<!\\)&|\\begin\{)");
    if (!latex.contains(marks)) {
        // before its first relation (none: at its start, so that the lines begin under each other)
        static const QRegularExpression relation(
            R"([=<>]|\\(?:leq?|geq?|neq?|approx|equiv|simeq|sim|cong|propto|to|coloneqq|triangleq|ll|gg|leqslant|geqslant|Rightarrow|iff)(?![A-Za-z]))");
        int inside = 0;
        out.mark = 0;
        atTop(latex, [&](qsizetype i, QChar c) {
            if (i >= at)
                return true;
            inside = std::max(0, inside + (c == '(' || c == '[' ? 1 : c == ')' || c == ']' ? -1 : 0));
            if (inside || !relation.matchView(QStringView(latex).mid(i), 0, QRegularExpression::NormalMatch,
                                              QRegularExpression::AnchorAtOffsetMatchOption).hasMatch())
                return false;
            out.mark = int(i);
            return true;
        });
    }
    out.text = QString(at > 0 && !latex[at - 1].isSpace() ? " " : "") + "\\\\ &= ";
    return out;
}

// What LaTeX as papers have it needs before it is drawn: environments with a star are those
// without numbers (none is drawn), an equation is the formula itself, and a label names it.
static QString plainEnvironments(QString tex)
{
    if (!tex.contains('\\'))
        return tex;
    static const QRegularExpression whole(R"(\\(?:begin|end)\{(?:equation|displaymath|math)\*?\})");
    static const QRegularExpression star(R"(\\(begin|end)\{(align|gather|multline|eqnarray|alignat)\*\})");
    static const QRegularExpression flush(R"(\\(begin|end)\{flalign\*?\})");
    static const QRegularExpression names(R"(\\label\s*\{[^{}]*\}|\\(?:nonumber|notag)(?![A-Za-z]))");
    // (\operatorname*{arg\,max}: MicroTeX took the star for its name)
    static const QRegularExpression starred(R"(\\operatorname\*\s*(\{(?:[^{}]|\{[^{}]*\})*\}))");
    return tex.replace(starred, "\\mathop{\\mathrm\\1}").replace(whole, "").replace(star, "\\\\1{\\2}").replace(flush, "\\\\1{align}").replace(names, "");
}

// An inline formula is one line, as MathJax has it: \\ and \newline outside an environment
// (matrix, cases...) and a group are a space in it. MicroTeX stacked what came after them
// under the rest, and the formula stood below the text of its line.
static QString oneLine(const QString& tex)
{
    QString out;
    int groups = 0, environments = 0;
    for (qsizetype i = 0; i < tex.size(); ++i) {
        if (tex[i] != '\\' || i + 1 >= tex.size()) {
            if (tex[i] == '{')
                ++groups;
            else if (tex[i] == '}')
                groups = std::max(0, groups - 1);
            out += tex[i];
            continue;
        }
        if (QStringView(tex).mid(i).startsWith(u"\\begin{"))
            ++environments;
        else if (QStringView(tex).mid(i).startsWith(u"\\end{"))
            environments = std::max(0, environments - 1);
        bool top = groups == 0 && environments == 0;
        if (top && tex[i + 1] == '\\') {  // \\, and its [length] if it has one
            i += 1;
            qsizetype j = i + 1;
            while (j < tex.size() && tex[j].isSpace())
                ++j;
            if (j < tex.size() && tex[j] == '[')
                if (auto close = tex.indexOf(']', j); close > 0)
                    i = close;
            out += ' ';
            continue;
        }
        if (top && QStringView(tex).mid(i).startsWith(u"\\newline") &&
            (i + 8 >= tex.size() || !tex[i + 8].isLetter())) {
            i += 7;
            out += ' ';
            continue;
        }
        out += tex[i];  // a command, or an escaped character (\{ is no group)
        out += tex[++i];
    }
    return out;
}

// Every { closed, and no } that opens nothing (\{ and \} are braces as text). MicroTeX
// takes a group left open at the end as closed, and showed half a formula as all of it.
static bool bracesBalanced(const QString& tex)
{
    int open = 0;
    for (qsizetype i = 0; i < tex.size(); ++i) {
        if (tex[i] == '\\') {
            ++i;  // an escaped character, or a command's first letter
        } else if (tex[i] == '{') {
            ++open;
        } else if (tex[i] == '}' && --open < 0) {
            return false;
        }
    }
    return open == 0;
}

namespace {

std::unique_ptr<tex::TeXRender> readMath(const QString& written, bool display, qreal pixelSize, QRgb color, bool asDrawn = true)
{
    // as LaTeX::parse, but an inline formula in text style (not with "\textstyle "
    // before it, which made MicroTeX crash on some formulas), and with no width of
    // text (a width of 0): gather, multline and align spread over all of it, 100000
    // pixels then, and were shrunk to a dot to fit in a note
    if (!bracesBalanced(written))
        throw std::runtime_error(QObject::tr("A { is not closed, or a } opens nothing").toStdString());
    // (its number after it, where nobody puts it at the end of the line)
    const auto number = mathNumber(written), body = mathBody(written);
    const auto latex = asDrawn ? drawnColors(body, QColor(color)) : body;
    tex::Formula formula;
    auto whole = alignedLatex(plainEnvironments(latex));
    if (!number.isEmpty())
        whole = "{" + whole + "}\\qquad " + number;
    formula.setLaTeX(guardStyles(display ? whole : oneLine(whole)).toStdWString());
    tex::TeXRenderBuilder builder;
    return std::unique_ptr<tex::TeXRender>(builder.setStyle(display ? tex::TexStyle::display : tex::TexStyle::text)
                                               .setTextSize(float(pixelSize))
                                               .setWidth(tex::UnitType::pixel, 0, tex::Alignment::left)
                                               .setLineSpace(tex::UnitType::pixel, float(pixelSize) / 3.f)
                                               .setForeground(color)
                                               .build(formula));
}

// Ink reaches outside the TeX box (radicals, fraction parts, smoothing) and MicroTeX rounds the box
// down to whole pixels: cut to the box, formulas lost e.g. a subscript's tail.
Measured measure(tex::TeXRender& r, qreal pixelSize, qreal dpr)
{
    const int w = std::max(1, r.getWidth()), h = std::max(1, r.getHeight());
    // Where its line is, from its top: told in whole pixels, up to one off, unless it is
    // asked of a much larger one
    constexpr float kLarge = 10000;
    r.setTextSize(kLarge);
    const qreal over = (qreal(r.getBaseline()) * r.getHeight() - r.getInsets().top) / kLarge;
    r.setTextSize(float(pixelSize));
    qreal line = r.getInsets().top + over * pixelSize;
    if (!std::isfinite(line)) {  // (nothing high: 0 of 0. Its line was endless, and all under it gone)
        if (r.getWidth() <= r.getInsets().left + r.getInsets().right)
            throw std::runtime_error(QObject::tr("There is nothing in the formula").toStdString());
        line = h;
    }
    InkDevice device(dpr);
    {
        QPainter p(&device);
        InkGraphics g(&p, &device);
        r.draw(g, 0, 0);
    }
    Measured m;
    // (a pixel or two more around the ink: it is put on whole pixels, letters up and down as well, and smoothed)
    m.keep = QRect(QPoint(0, 0), QPoint(int(std::ceil(w * dpr)) - 1, int(std::ceil(h * dpr)) - 1));
    if (const auto ink = device.ink(); !ink.isEmpty()) {
        // \scalebox{1e6}{x} and the like: an image of hundreds of megabytes, or none
        if (!(std::abs(ink.left()) < 1e6 && std::abs(ink.right()) < 1e6 && std::abs(ink.top()) < 1e6 && std::abs(ink.bottom()) < 1e6))
            throw std::runtime_error(QObject::tr("The formula is too large to show").toStdString());
#ifdef Q_OS_DARWIN
        m.keep |= ink.toAlignedRect().adjusted(-2, -3, 1, 2);  // (Apple's letters are drawn a little wider than their outline)
#else
        m.keep |= ink.toAlignedRect().adjusted(-1, -2, 1, 2);
#endif
    }
    if (m.keep.width() > 16384 || m.keep.height() > 16384 || qreal(m.keep.width()) * m.keep.height() > 32.0 * 1024 * 1024)
        throw std::runtime_error(QObject::tr("The formula is too large to show").toStdString());
    m.baseline = line * dpr;
    return m;
}

MathImage sized(const Measured& in, qreal dpr)
{
    MathImage m;
    m.width = in.keep.width() / dpr;
    m.ascent = (in.baseline - in.keep.top()) / dpr;
    m.descent = (in.keep.bottom() + 1 - in.baseline) / dpr;
    return m;
}

} // namespace

MathImage measureMath(const QString& source, bool display, qreal pixelSize, qreal dpr)
{
    const FormulaKey key{plainLineBreaks(source), pixelSize, dpr, 0, display};
    if (const auto* known = sizes().object(key))
        return sized(*known, dpr);
    if (initialise()) {
        try {
            auto r = readMath(key.latex, display, pixelSize, qRgb(0, 0, 0));
            const auto m = measure(*r, pixelSize, dpr);
            sizes().insert(key, new Measured(m));
            return sized(m, dpr);
        } catch (const std::exception&) {
        }
    }
    auto shown = renderMath(source, display, pixelSize, Qt::black, dpr);  // (as its source)
    shown.image = {};
    return shown;
}

std::vector<MathSign> mathSigns(const QString& source, bool display, qreal pixelSize, qreal dpr, bool asDrawn)
{
    std::vector<MathSign> signs;
    if (!initialise())
        return signs;
    try {
        auto r = readMath(plainLineBreaks(source), display, pixelSize, qRgb(0, 0, 0), asDrawn);
        const auto size = measure(*r, pixelSize, dpr);
        InkDevice device(dpr);
        device.tell(&signs);
        QPainter p(&device);
        InkGraphics g(&p, &device);
        r->draw(g, 0, 0);
        for (auto& s : signs)
            s.rect = QRectF((s.rect.topLeft() - size.keep.topLeft()) / dpr, s.rect.size() / dpr);
    } catch (const std::exception&) {
        signs.clear();
    }
    return signs;
}

std::pair<int, int> mathArguments(const QString& command)
{
    const auto* known = tex::MacroInfo::get(command.toStdWString());
    return known ? std::pair(known->_argc, known->_posOpts) : std::pair(0, 0);
}

bool mathDrawn(const QString& source, bool display, qreal pixelSize, const QColor& color, qreal dpr)
{
    return cache().contains({plainLineBreaks(source), pixelSize, dpr, color.rgba(), display});
}

MathImage renderMath(const QString& source, bool display, qreal pixelSize, const QColor& color, qreal dpr)
{
    const FormulaKey key{plainLineBreaks(source), pixelSize, dpr, color.rgba(), display};  // (one saved before with Qt's separators in it too)
    if (const auto* cached = cache().object(key))
        return *cached;

    MathImage m;
    if (!initialise()) {
        m = sourceImage(key.latex, display, pixelSize, dpr, QObject::tr("LaTeX fonts not found"));
    } else {
        try {
            auto r = readMath(key.latex, display, pixelSize, color.rgba());
            const FormulaKey any{key.latex, pixelSize, dpr, 0, display};
            const auto* known = sizes().object(any);
            const auto size = known ? *known : measure(*r, pixelSize, dpr);
            if (!known)
                sizes().insert(any, new Measured(size));
            m = sized(size, dpr);
            m.image = QImage(size.keep.size(), QImage::Format_ARGB32_Premultiplied);
            m.image.fill(Qt::transparent);
            m.image.setDevicePixelRatio(dpr);
            QPainter p(&m.image);
            p.setRenderHint(QPainter::Antialiasing);
            p.setRenderHint(QPainter::TextAntialiasing);
            p.translate(-size.keep.left() / dpr, -size.keep.top() / dpr);
            tex::Graphics2D_qt g(&p);
            r->draw(g, 0, 0);
        } catch (const std::exception& e) {
            m = sourceImage(key.latex, display, pixelSize, dpr, QString::fromLocal8Bit(e.what()));
        }
    }
    cache().insert(key, new MathImage(m), std::max<qsizetype>(1, m.image.sizeInBytes() / 1024));
    return m;
}

} // namespace on::gui
