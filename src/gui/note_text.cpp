#include "gui/note_text.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/schema.h"
#include "gui/even_lines.h"
#include "gui/math_render.h"
#include "gui/note_html.h"
#include "gui/rich_text_images.h"

namespace on::gui {

QTextCharFormat withoutLink(QTextCharFormat f)
{
    if (!f.isAnchor())
        return f;
    f.setAnchor(false);
    for (int p : {int(QTextFormat::AnchorHref), int(QTextFormat::AnchorName), int(QTextFormat::FontUnderline),
                  int(QTextFormat::TextUnderlineStyle)})
        f.clearProperty(p);
    f.clearForeground();
    return f;
}

void useNoteFont(QTextCharFormat& f)
{
    f.clearProperty(QTextFormat::FontFamilies);
    f.clearProperty(QTextFormat::FontFamily);
}

QStringList codeFamilies()
{
    return evenLines(QFont(QFontDatabase::systemFont(QFontDatabase::FixedFont).family())).families();
}

void useCodeFont(QTextCharFormat& f)
{
    f.setFontFamilies(codeFamilies());
    f.setFontFixedPitch(true);
}

// Code, in pasted rich text: fixed-width, or in a font a page names for code (Qt gives
// <code> "monospace").
static bool isCode(const QTextCharFormat& f)
{
    if (f.fontFixedPitch())
        return true;
    for (auto& family : f.fontFamilies().toStringList())
        for (auto* code : {"mono", "courier", "consolas", "menlo"})
            if (family.contains(QLatin1String(code), Qt::CaseInsensitive))
                return true;
    return false;
}

QString noteStyleSheet()
{
    return QStringLiteral(
        "p, ul, ol, li, pre, blockquote, h1, h2, h3, h4, h5, h6 { margin-top: 0px; margin-bottom: 0px; }");
}

const QRegularExpression& latexInText()
{
    static const QRegularExpression re(
        R"re(\$\$(\s*[^\s$][^$]*)\$\$|(?<![A-Za-z0-9_\\$])\$([^\s$](?:[^$]*[^\s$\\])?)\$(?=$|[^A-Za-z0-9_{]|(?:st|nd|rd|th|s)(?![A-Za-z0-9_])))re");
    return re;
}

void noParagraphSpacing(QTextDocument* doc)
{
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        auto bf = block.blockFormat();
        if (bf.topMargin() == 0 && bf.bottomMargin() == 0)
            continue;
        bf.setTopMargin(0);
        bf.setBottomMargin(0);
        QTextCursor(block).setBlockFormat(bf);
    }
}

qreal noteListIndent(const QFont& font)
{
    return std::ceil(QFontMetricsF(font).horizontalAdvance(QStringLiteral("00. ")));
}

QTextCharFormat headingCharFormat(QTextCharFormat f, int level)
{
    f.clearProperty(QTextFormat::FontPointSize);
    f.clearProperty(QTextFormat::FontPixelSize);
    if (level > 0)
        f.setProperty(QTextFormat::FontSizeAdjustment, std::max(0, 4 - level));
    else
        f.clearProperty(QTextFormat::FontSizeAdjustment);
    f.setFontWeight(level ? QFont::Bold : QFont::Normal);
    return f;
}

void applyHeading(QTextCursor cursor, int level)
{
    cursor.beginEditBlock();
    QTextBlockFormat bf = cursor.blockFormat();
    bf.setHeadingLevel(level);
    cursor.setBlockFormat(bf);
    auto block = cursor.block();
    std::vector<QTextFragment> fragments;
    for (auto it = block.begin(); !it.atEnd(); ++it)
        fragments.push_back(it.fragment());
    for (auto& fragment : fragments) {
        QTextCursor c(cursor.document());
        c.setPosition(fragment.position());
        c.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
        c.setCharFormat(headingCharFormat(fragment.charFormat(), level));
    }
    cursor.setBlockCharFormat(headingCharFormat(block.charFormat(), level));
    cursor.endEditBlock();
}

bool unreadableOn(const QColor& color, const QColor& base)
{
    for (auto& c : schema::kAnnotationColors)
        if (color.rgb() == QColor(c.hex).rgb())
            return false;
    return std::abs(color.lightness() - base.lightness()) < 90;
}

bool hideUnreadable(QTextCharFormat& f, const QColor& base)
{
    if (f.isAnchor() || f.hasProperty(kOriginalForegroundProperty) || !f.hasProperty(QTextFormat::ForegroundBrush) ||
        !unreadableOn(f.foreground().color(), base))
        return false;  // (a link's own colour is not kept: shown, nor saved, in either palette)
    f.setProperty(kOriginalForegroundProperty, f.foreground().color());
    f.clearForeground();
    return true;
}

// A colour of a page's text or background, not one that marks something: black, white or a
// gray, tinted a little at most (a page's #141413 text, #faf9f5 background, code's gray
// box). Not one of the colour menu's (its Gray is one).
static bool pageColor(const QColor& c)
{
    for (auto& own : schema::kAnnotationColors)
        if (c.rgb() == QColor(own.hex).rgb())
            return false;
    return c.alpha() == 0 || c.hsvSaturation() < 40 || c.value() < 40;
}

// Rich text from another program as a note's own: what the text says is kept (bold, italic,
// underline, struck out, raised or lowered, code, links, a heading's size, a colour that
// marks something), not how the program showed it: its fonts, sizes, weights between
// normal and bold, spacing and capitals, and the colours of its text and background.
static void asNoteText(QTextCharFormat& f, bool heading)
{
    if (isCode(f))
        useCodeFont(f);
    else
        useNoteFont(f);
    f.clearProperty(QTextFormat::FontPointSize);
    f.clearProperty(QTextFormat::FontPixelSize);
    if (!heading)  // (a heading's size is the heading's)
        f.clearProperty(QTextFormat::FontSizeAdjustment);
    if (f.hasProperty(QTextFormat::FontWeight)) {
        if (f.fontWeight() >= QFont::DemiBold)
            f.setFontWeight(QFont::Bold);
        else
            f.clearProperty(QTextFormat::FontWeight);
    }
    for (int p : {QTextFormat::FontLetterSpacing, QTextFormat::FontLetterSpacingType, QTextFormat::FontWordSpacing,
                  QTextFormat::FontCapitalization, QTextFormat::FontStretch, QTextFormat::FontKerning,
                  QTextFormat::FontOverline, QTextFormat::TextOutline, QTextFormat::FontHintingPreference})
        f.clearProperty(p);
    if (f.hasProperty(QTextFormat::ForegroundBrush) && pageColor(f.foreground().color()))
        f.clearForeground();
    if (f.hasProperty(QTextFormat::BackgroundBrush) && pageColor(f.background().color()))
        f.clearBackground();
}

// A pasted paragraph's own line height, first-line indent and page-coloured background
// (asNoteText's), as a note's.
static void asNoteBlock(QTextDocument* doc)
{
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        auto bf = block.blockFormat();
        bool changed = false;
        for (int p : {QTextFormat::LineHeight, QTextFormat::LineHeightType, QTextFormat::TextIndent})
            if (bf.hasProperty(p)) {
                bf.clearProperty(p);
                changed = true;
            }
        if (bf.hasProperty(QTextFormat::BackgroundBrush) && pageColor(bf.background().color())) {
            bf.clearBackground();
            changed = true;
        }
        if (changed)
            QTextCursor(block).setBlockFormat(bf);
    }
}

void copyTextColor(const QTextCharFormat& from, QTextCharFormat& to)
{
    // (a caption's gray is the caption's, not the formula's own: kCaptionProperty)
    for (int property : {int(QTextFormat::ForegroundBrush), kOriginalForegroundProperty, kCaptionProperty}) {
        if (from.hasProperty(property))
            to.setProperty(property, from.property(property));
        else
            to.clearProperty(property);
    }
}

QTextImageFormat mathFormat(const QString& latex, bool display, const QTextCharFormat& text)
{
    QTextImageFormat f;
    copyTextColor(text, f);
    f.setName(mathResourceName(alignedLatex(latex), display));  // (whole LaTeX in the note, for other programs too)
    f.setVerticalAlignment(QTextCharFormat::AlignMiddle);
    f.setToolTip(latex);
    return f;
}

void formulasFromText(QTextDocument* doc)
{
    auto inCode = [doc](int at) {  // (Qt gives code "monospace", as a web page's own fonts for it end)
        QTextCursor c(doc);
        c.setPosition(at + 1);  // (the format of what is before)
        auto f = c.charFormat();
        return f.fontFixedPitch() || f.fontFamilies().toStringList().contains("monospace", Qt::CaseInsensitive);
    };
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        if (block.blockFormat().nonBreakableLines())
            continue;
        QString text = block.text();
        std::vector<QRegularExpressionMatch> found;
        for (auto it = latexInText().globalMatch(text); it.hasNext();)
            if (auto m = it.next(); !inCode(block.position() + int(m.capturedStart())) &&
                                    !inCode(block.position() + int(m.capturedEnd()) - 1))
                found.push_back(m);
        for (auto m = found.rbegin(); m != found.rend(); ++m) {
            bool display = m->capturedLength(1) > 0;
            QTextCursor c(doc);
            c.setPosition(block.position() + int(m->capturedStart()));
            c.setPosition(block.position() + int(m->capturedEnd()), QTextCursor::KeepAnchor);
            auto colour = c.charFormat();
            c.insertImage(mathFormat((display ? m->captured(1) : m->captured(2)).trimmed(), display, colour));
        }
        if (found.size() == 1 && found[0].capturedLength(1) > 0 && text.trimmed() == found[0].captured(0)) {
            auto bf = block.blockFormat();
            bf.setAlignment(Qt::AlignHCenter);
            QTextCursor(block).setBlockFormat(bf);
        }
    }
}

void asNote(QTextDocument* doc, bool foreign, const QColor& base, const QColor& link)
{
    noParagraphSpacing(doc);
    styleNoteTables(doc);
    if (foreign)
        asNoteBlock(doc);
    std::vector<QTextFragment> fragments;
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it)
            fragments.push_back(it.fragment());
    for (auto& fragment : fragments) {
        auto f = fragment.charFormat();
        if (foreign && !isPicture(f))
            asNoteText(f, doc->findBlock(fragment.position()).blockFormat().headingLevel() > 0);
        else if (f.fontFixedPitch())  // (code copied in a note: still code's font)
            useCodeFont(f);
        else
            useNoteFont(f);
        if (f.isAnchor())  // (its own colour neither saved nor shown, in either palette: as links in a note opened)
            f.setForeground(link);
        else if (!isPicture(f))
            hideUnreadable(f, base);
        f.clearProperty(QTextFormat::FontPointSize);
        f.clearProperty(QTextFormat::FontPixelSize);
        QTextCursor c(doc);
        c.setPosition(fragment.position());
        c.setPosition(fragment.position() + fragment.length(), QTextCursor::KeepAnchor);
        c.setCharFormat(f);
    }
}

void prepareNote(QTextDocument* doc)
{
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto frag = it.fragment();
            auto f = frag.charFormat();
            QString latex;
            if (!f.isImageFormat() && isCode(f) && f.fontFamilies().toStringList() != codeFamilies()) {
                QTextCursor c(doc);
                c.setPosition(frag.position());
                c.setPosition(frag.position() + frag.length(), QTextCursor::KeepAnchor);
                useCodeFont(f);  // (as `code` typed)
                c.setCharFormat(f);
                it = block.begin();  // (what was one may be joined with the next)
                continue;
            }
            if (!f.isImageFormat() || !parseMathResourceName(f.toImageFormat().name(), &latex, nullptr))
                continue;
            if (f.verticalAlignment() == QTextCharFormat::AlignMiddle)
                continue;
            QTextCursor c(doc);
            c.setPosition(frag.position());
            c.setPosition(frag.position() + frag.length(), QTextCursor::KeepAnchor);
            auto img = f.toImageFormat();
            img.setVerticalAlignment(QTextCharFormat::AlignMiddle);
            img.setToolTip(latex);
            c.setCharFormat(img);
        }
    styleNoteTables(doc);
    markCaptions(doc);
}

void adaptNoteColors(QTextDocument* doc, const QColor& base, const QColor& link)
{
    struct Change {
        int start, end;
        QTextCharFormat format;
    };
    std::vector<Change> changes;
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto frag = it.fragment();
            auto f = frag.charFormat();
            if (f.isImageFormat() && !parseMathResourceName(f.toImageFormat().name(), nullptr, nullptr))
                continue;  // pictures have no colour; formulas do
            bool hidden = f.hasProperty(kOriginalForegroundProperty);
            if (f.isAnchor() && !f.anchorHref().isEmpty()) {
                // a link: the palette's link colour, in this theme and back in the other (its
                // own is neither shown nor saved, as when pasted)
                if (!hidden && f.foreground().color() == link)
                    continue;
                f.clearProperty(kOriginalForegroundProperty);
                f.setForeground(link);
                changes.push_back({frag.position(), frag.position() + frag.length(), f});
                continue;
            }
            if (!hidden && !f.hasProperty(QTextFormat::ForegroundBrush))
                continue;
            QColor original = hidden ? f.property(kOriginalForegroundProperty).value<QColor>() : f.foreground().color();
            bool unreadable = unreadableOn(original, base);
            if (unreadable && !hidden) {
                f.setProperty(kOriginalForegroundProperty, original);
                f.clearForeground();
            } else if (!unreadable && hidden) {
                f.setForeground(original);
                f.clearProperty(kOriginalForegroundProperty);
            } else {
                continue;
            }
            changes.push_back({frag.position(), frag.position() + frag.length(), f});
        }
    if (changes.empty())
        return;
    bool modified = doc->isModified();
    bool undo = doc->isUndoRedoEnabled();
    doc->setUndoRedoEnabled(false);  // display-only adjustment, not an edit
    for (auto& ch : changes) {
        QTextCursor c(doc);
        c.setPosition(ch.start);
        c.setPosition(ch.end, QTextCursor::KeepAnchor);
        c.setCharFormat(ch.format);
    }
    doc->setUndoRedoEnabled(undo);
    doc->setModified(modified);
}

} // namespace on::gui
