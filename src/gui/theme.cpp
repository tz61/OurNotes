#include "gui/theme.h"

#include <QApplication>
#include <QPalette>
#include <QStyle>
#include <QStyleHints>
#include <QPainter>
#include <QTimer>
#include <QWidget>

#include <algorithm>
#include <array>
#include <cmath>

#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/look.h"

namespace on::gui {

namespace {

Appearance g_current = Appearance::System;
Theme g_theme = Theme::Light;

bool systemIsDark() { return QGuiApplication::styleHints()->colorScheme() == Qt::ColorScheme::Dark; }

// The system turning light or dark while it is followed: the application follows, and so
// do what draws in its colours (dark PDF pages, notes, the picture behind the items).
void watchSystemScheme()
{
    static bool watching = false;
    if (watching)
        return;
    watching = true;
    QObject::connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, qApp, [] {
        if (g_current != Appearance::System)
            return;
        QTimer::singleShot(0, qApp, [] {  // after the platform's own palette change
            if (g_current != Appearance::System)
                return;
            applyAppearance(Appearance::System);
            if (auto* ctx = AppContext::tryGet())
                emit ctx->appearanceChanged();
        });
    });
}

QColor between(const QColor& a, const QColor& b, double part)
{
    auto mix = [part](int x, int y) { return int(std::lround(x + (y - x) * part)); };
    return QColor(mix(a.red(), b.red()), mix(a.green(), b.green()), mix(a.blue(), b.blue()));
}

QPalette makePalette(const Colors& c)
{
    QPalette p;
    p.setColor(QPalette::Window, c.sheet);
    p.setColor(QPalette::WindowText, c.ink);
    p.setColor(QPalette::Base, c.paper);
    p.setColor(QPalette::AlternateBase, between(c.paper, c.sheet, 0.45));
    p.setColor(QPalette::Text, c.ink);
    p.setColor(QPalette::Button, c.raised);
    p.setColor(QPalette::ButtonText, c.ink);
    p.setColor(QPalette::BrightText, Qt::white);
    p.setColor(QPalette::Highlight, c.accent);
    p.setColor(QPalette::HighlightedText, c.overAccent);
#if QT_VERSION >= QT_VERSION_CHECK(6, 6, 0)
    p.setColor(QPalette::Accent, c.accent);
#endif
    p.setColor(QPalette::Link, c.accent);
    p.setColor(QPalette::LinkVisited, c.visited);
    p.setColor(QPalette::ToolTipBase, c.raised);
    p.setColor(QPalette::ToolTipText, c.ink);
    p.setColor(QPalette::PlaceholderText, c.faint);
    p.setColor(QPalette::Light, c.dark ? between(c.raised, c.ink, 0.1) : QColor(Qt::white));
    p.setColor(QPalette::Midlight, c.fill);
    p.setColor(QPalette::Mid, c.border);
    p.setColor(QPalette::Dark, c.dark ? c.desk : between(c.border, c.ink, 0.25));
    p.setColor(QPalette::Shadow, c.dark ? QColor(Qt::black) : c.soft);
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        p.setColor(QPalette::Disabled, role, between(c.sheet, c.ink, 0.42));
    p.setColor(QPalette::Disabled, QPalette::Highlight, c.border);
    p.setColor(QPalette::Disabled, QPalette::HighlightedText, between(c.sheet, c.ink, 0.6));
    return p;
}

} // namespace

Appearance appearanceFromConfig(const Config& config)
{
    auto v = config.get("/ui/appearance", "system");
    auto s = v.is_string() ? v.get<std::string>() : std::string("system");
    return s == "dark" ? Appearance::Dark : s == "light" ? Appearance::Light : s == "hud" ? Appearance::Hud : Appearance::System;
}

QString appearanceKey(Appearance a)
{
    return a == Appearance::Dark ? "dark" : a == Appearance::Light ? "light" : a == Appearance::Hud ? "hud" : "system";
}

void useTheme(Theme theme)
{
    g_theme = theme;
    const auto& c = themeColors(g_theme);
    auto palette = makePalette(c);
    QApplication::setPalette(palette);
    // What is chosen in a list is behind its words and icons, not in place of them
    for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled}) {
        palette.setColor(group, QPalette::Highlight, group == QPalette::Active ? c.chosen : between(c.chosen, c.fill, 0.5));
        palette.setColor(group, QPalette::HighlightedText, c.ink);
    }
    QApplication::setPalette(palette, "QAbstractItemView");
}

void applyAppearance(Appearance a)
{
    g_current = a;
    watchSystemScheme();
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
    // lets platforms that support it (title bars on Windows/macOS) follow along
    QGuiApplication::styleHints()->setColorScheme(a == Appearance::Light    ? Qt::ColorScheme::Light
                                                  : a == Appearance::System ? Qt::ColorScheme::Unknown
                                                                            : Qt::ColorScheme::Dark);
#endif
    if (!dynamic_cast<Look*>(QApplication::style()))
        QApplication::setStyle(new Look);
    auto theme = a == Appearance::Hud                                                     ? Theme::Hud
                 : a == Appearance::Dark || (a == Appearance::System && systemIsDark()) ? Theme::Dark
                                                                                        : Theme::Light;
    useTheme(theme);
    // Qt passes the change to top-level widgets through their native windows, so
    // widgets never shown yet (dialogs, menus) would keep the old colours
    for (auto* w : QApplication::topLevelWidgets())
        if (!w->windowHandle()) {
            QEvent change(QEvent::ApplicationPaletteChange);
            QCoreApplication::sendEvent(w, &change);
        }
}

Theme currentTheme() { return g_theme; }
const Colors& colors() { return themeColors(g_theme); }

bool isDarkTheme() { return QApplication::palette().color(QPalette::Window).lightness() < 128; }

bool darkPdfPages()
{
    bool dark = isDarkTheme();
    auto* ctx = AppContext::tryGet();
    if (!ctx)
        return dark;
    auto v = ctx->config().get(dark ? "/reader/darkPages" : "/reader/darkPagesInLightMode", dark);
    return v.is_boolean() ? v.get<bool>() : dark;
}

void setDarkPdfPages(bool dark)
{
    auto& ctx = AppContext::get();
    ctx.config().set(isDarkTheme() ? "/reader/darkPages" : "/reader/darkPagesInLightMode", dark);
    ctx.config().save();
    emit ctx.appearanceChanged();
}

bool adaptPageColors()
{
    auto* ctx = AppContext::tryGet();
    auto v = ctx ? ctx->config().get("/reader/adaptColors", true) : Json(true);
    return !v.is_boolean() || v.get<bool>();
}

void setAdaptPageColors(bool on)
{
    auto& ctx = AppContext::get();
    ctx.config().set("/reader/adaptColors", on);
    ctx.config().save();
    emit ctx.appearanceChanged();
}

bool highlightPdfLinks()
{
    auto* ctx = AppContext::tryGet();
    auto v = ctx ? ctx->config().get("/reader/highlightLinks", true) : Json(true);
    return !v.is_boolean() || v.get<bool>();
}

void setHighlightPdfLinks(bool on)
{
    auto& ctx = AppContext::get();
    ctx.config().set("/reader/highlightLinks", on);
    ctx.config().save();
    emit ctx.appearanceChanged();
}

static int g_defaultTones[2] = {0, 0};
void setDefaultPageTones(int light, int dark)
{
    g_defaultTones[0] = light;
    g_defaultTones[1] = dark;
}

int pageTone(bool darkPages)
{
    const int none = g_defaultTones[darkPages];
    auto* ctx = AppContext::tryGet();
    if (!ctx)
        return none;
    auto v = ctx->config().get(darkPages ? "/reader/pageTone/dark" : "/reader/pageTone/light", none);
    return v.is_number_integer() ? std::clamp(v.get<int>(), 0, 100) : none;
}

void setPageTone(bool darkPages, int tone)
{
    auto& ctx = AppContext::get();
    ctx.config().set(darkPages ? "/reader/pageTone/dark" : "/reader/pageTone/light", std::clamp(tone, 0, 100));
    emit ctx.pageToneChanged();
}

QStringList annotationPalette()
{
    QStringList colors = {"#ffd400", "#ff6666", "#5fb236"};  // as kAnnotationColors begins
    auto* ctx = AppContext::tryGet();
    auto stored = ctx ? ctx->config().get("/reader/palette", Json()) : Json();
    for (int i = 0; stored.is_array() && i < 3 && i < (int)stored.size(); ++i)
        if (stored[i].is_string() && QColor(qs(stored[i].get<std::string>())).isValid())
            colors[i] = qs(stored[i].get<std::string>());
    return colors;
}

void setAnnotationPalette(const QStringList& colors)
{
    auto& ctx = AppContext::get();
    Json list = Json::array();
    for (auto& c : colors.mid(0, 3))
        list.push_back(ss(QColor(c).name()));
    ctx.config().set("/reader/palette", list);
    ctx.config().save();
    emit ctx.annotationPaletteChanged();
}

QColor pageToneColor(bool darkPages, int tone)
{
    constexpr int kGray = 128;  // where both ends meet
    int t = std::clamp(tone, 0, 100);
    int g = darkPages ? (kGray * t + 50) / 100 : 255 - ((255 - kGray) * t + 50) / 100;
    return QColor(g, g, g);
}

namespace {
// paper and ink after recolouring: black paper (the page colour lifts it towards gray, see
// pageToneColor), soft white ink
constexpr int kPaper[3] = {0, 0, 0};
constexpr int kInk[3] = {226, 226, 226};
} // namespace

QColor darkPageColor() { return QColor(kPaper[0], kPaper[1], kPaper[2]); }

void darkenPage(QImage& image, const std::vector<pdf::Rect>& keep, double scale, pdf::Size page)
{
    QImage original = image;  // shares the pixels until darkenPage() writes
    darkenPage(image);
    QPainter p(&image);
    p.setCompositionMode(QPainter::CompositionMode_Source);
    double pageArea = double(page.width) * page.height;
    for (auto& r : keep) {
        if (double(r.width()) * r.height() > 0.75 * pageArea)
            continue;
        QRect px = QRectF(r.x0 * scale, r.y0 * scale, r.width() * scale, r.height() * scale).toAlignedRect() &
                   image.rect();
        if (px.isEmpty())
            continue;  // (a picture outside a part of a page: an empty source would draw all of it)
        p.drawImage(px.topLeft(), original, px);
    }
}

void darkenPage(QImage& image)
{
    if (image.format() != QImage::Format_RGB888)
        image = image.convertToFormat(QImage::Format_RGB888);
    // Shifting every channel by 255 - max - min mirrors the HSL lightness and keeps
    // hue and saturation; the result is then mapped onto the paper..ink range.
    static const auto lut = [] {
        std::array<std::array<uchar, 256>, 3> t{};
        for (int c = 0; c < 3; ++c)
            for (int v = 0; v < 256; ++v)
                t[c][v] = uchar(kPaper[c] + (v * (kInk[c] - kPaper[c]) + 127) / 255);
        return t;
    }();
    for (int y = 0; y < image.height(); ++y) {
        uchar* px = image.scanLine(y);
        for (int x = 0; x < image.width(); ++x, px += 3) {
            int r = px[0], g = px[1], b = px[2];
            int shift = 255 - std::max({r, g, b}) - std::min({r, g, b});
            px[0] = lut[0][r + shift];
            px[1] = lut[1][g + shift];
            px[2] = lut[2][b + shift];
        }
    }
}

QColor formulaColor(const QColor& textColor)
{
    if (auto* ctx = AppContext::tryGet()) {
        auto v = ctx->config().get("/notes/formulaColor", "");
        if (v.is_string()) {
            QColor c(qs(v.get<std::string>()));
            if (c.isValid())
                return c;
        }
    }
    return textColor;
}

} // namespace on::gui
