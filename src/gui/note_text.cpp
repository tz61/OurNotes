#include "gui/note_text.h"

#include <QFontDatabase>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextList>
#include <QTextTable>

#include <algorithm>
#include <cmath>
#include <vector>

#include "core/schema.h"
#include "gui/even_lines.h"
#include "gui/math_render.h"
#include "gui/note_html.h"
#include "gui/note_numbers.h"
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
bool isCodeFormat(const QTextCharFormat& f)
{
    if (f.hasProperty(kMathSourceProperty))  // (a formula's source, while it is written)
        return false;
    if (f.fontFixedPitch())
        return true;
    for (auto& family : f.fontFamilies().toStringList())
        for (auto* code : {"mono", "courier", "consolas", "menlo"})
            if (family.contains(QLatin1String(code), Qt::CaseInsensitive))
                return true;
    return false;
}

bool enterOnEmptyLine(QTextCursor& c)
{
    const auto block = c.block();
    const auto f = block.blockFormat();
    if (c.hasSelection() || block.length() > 1 || block.textList() || f.headingLevel() > 0 || f.leftMargin() > 0 || f.indent() > 0 ||
        f.nonBreakableLines() || (f.alignment() & (Qt::AlignHCenter | Qt::AlignRight)) || f.hasProperty(kCaptionProperty) ||
        f.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth))
        return false;
    c.insertBlock(f, QTextCharFormat());
    return true;
}

QString noteStyleSheet()
{
    return QStringLiteral(
        "p, ul, ol, li, pre, blockquote { margin-top: 0px; margin-bottom: 0px; }"
        "blockquote { margin-left: 24px; margin-right: 0px; }"
        "h1, h2, h3, h4, h5, h6 { margin-top: %1px; margin-bottom: 2px; }").arg(kHeadingRoom);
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
        const bool heading = bf.headingLevel() > 0;
        const qreal above = heading ? kHeadingRoom : 0, below = heading ? 2 : 0;
        if (bf.topMargin() == above && bf.bottomMargin() == below)
            continue;
        bf.setTopMargin(above);
        bf.setBottomMargin(below);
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
    bf.setTopMargin(level ? kHeadingRoom : 0);
    bf.setBottomMargin(level ? 2 : 0);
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
    if (isCodeFormat(f))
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

bool looksLikeMarkdown(const QString& text)
{
    static const QRegularExpression markdownRe(
        R"(^(#{1,6} |\s*[-*+] |\s*\d+[.)] |> |```)|^ {0,3}\|? *:?-+:? *\|[ :|-]*$|\*\*[^*\n]+\*\*|__[^_\n]+__|`[^`\n]+`|\[[^\]\n]+\]\([^)\s]+\))",
        QRegularExpression::MultilineOption);
    return markdownRe.match(text).hasMatch();
}

void alignCell(QTextTableCell cell, Qt::Alignment align)
{
    auto c = cell.firstCursorPosition();
    c.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
    QTextBlockFormat bf;
    bf.setAlignment(align);
    c.mergeBlockFormat(bf);
}

void readText(const QString& source, bool markdown, QTextDocument* out)
{
    // Markdown's code, whose $ are its own: `…` and ``` blocks
    std::vector<std::pair<qsizetype, qsizetype>> code;
    if (markdown) {
        static const QRegularExpression codeRe(R"re(^ {0,3}```[\s\S]*?(?:^ {0,3}```|\z)|`[^`\n]+`)re",
                                               QRegularExpression::MultilineOption);
        for (auto it = codeRe.globalMatch(source); it.hasNext();) {
            auto m = it.next();
            code.push_back({m.capturedStart(), m.capturedEnd()});
        }
    }
    auto inCode = [&](qsizetype at) {
        return std::any_of(code.begin(), code.end(), [at](auto& span) { return at >= span.first && at < span.second; });
    };
    // set aside first: Markdown would read the _ and * in them as emphasis
    std::vector<std::pair<QString, bool>> formulas;
    QString text;
    qsizetype last = 0;
    for (auto it = latexInText().globalMatch(source); it.hasNext();) {
        auto m = it.next();
        if (inCode(m.capturedStart()))
            continue;
        bool display = m.capturedLength(1) > 0;
        text += source.mid(last, m.capturedStart() - last);
        text += QChar(0xE000) + QString::number(formulas.size()) + QChar(0xE001);
        formulas.push_back({(display ? m.captured(1) : m.captured(2)).trimmed(), display});
        last = m.capturedEnd();
    }
    text += source.mid(last);
    if (markdown)
        out->setMarkdown(text, QTextDocument::MarkdownDialectGitHub);
    else
        out->setPlainText(text);
    for (auto* frame : out->rootFrame()->childFrames())
        if (auto* table = qobject_cast<QTextTable*>(frame)) {  // a Markdown table's first row
            auto f = table->format();
            f.setHeaderRowCount(1);
            table->setFormat(f);
            for (int c = 0; c < table->columns() && table->rows() > 1; ++c)  // aligned as its column
                alignCell(table->cellAt(0, c),
                          table->cellAt(1, c).firstCursorPosition().blockFormat().alignment() & Qt::AlignHorizontal_Mask);
        }
    styleNoteTables(out);
    static const QRegularExpression token(QString(QChar(0xE000)) + "(\\d+)" + QChar(0xE001));
    for (auto c = out->find(token); !c.isNull(); c = out->find(token, c)) {
        size_t i = c.selectedText().mid(1).chopped(1).toULong();
        if (i >= formulas.size())
            continue;
        auto [latex, display] = formulas[i];
        bool alone = c.block().text().trimmed() == c.selectedText();
        c.insertImage(mathFormat(latex, display));
        if (display && alone) {
            auto bf = c.blockFormat();
            bf.setAlignment(Qt::AlignHCenter);
            c.setBlockFormat(bf);
        }
    }
}

bool sameCell(const QTextDocument* doc, int position, int other)
{
    auto* frame = doc->frameAt(position);
    if (frame != doc->frameAt(other))
        return false;
    auto* table = qobject_cast<QTextTable*>(frame);
    return !table || table->cellAt(position) == table->cellAt(other);
}

void removeEmptyBlock(const QTextBlock& block)
{
    const auto next = block.next();
    const auto chars = next.charFormat();
    const int state = next.userState();
    auto* list = next.textList();
    QTextCursor c(block);
    auto format = next.blockFormat();
    format.setObjectIndex(-1);
    c.beginEditBlock();
    c.setBlockFormat(format);
    c.setBlockCharFormat(chars);
    if (list)
        list->add(c.block());  // (before the next goes: a list left by its last item is no more)
    c.deleteChar();
    c.block().setUserState(state);
    c.endEditBlock();
}

bool deleteAtTable(QTextCursor& cursor, const QKeyEvent* key)
{
    const bool wordOn = key->matches(QKeySequence::DeleteEndOfWord), wordBack = key->matches(QKeySequence::DeleteStartOfWord);
    const bool on = wordOn || key->matches(QKeySequence::Delete);
    const bool back = wordBack || (key->key() == Qt::Key_Backspace && !(key->modifiers() & ~Qt::ShiftModifier));
    if (on == back || cursor.hasSelection())
        return false;
    auto* doc = cursor.document();
    QTextCursor to(cursor);
    if (!to.movePosition(on ? (wordOn ? QTextCursor::NextWord : QTextCursor::NextCharacter)
                            : (wordBack ? QTextCursor::PreviousWord : QTextCursor::PreviousCharacter)) ||
        sameCell(doc, cursor.position(), to.position()))
        return false;
    const auto block = cursor.block();
    if (!(on ? cursor.atBlockEnd() : cursor.atBlockStart())) {  // (a cell's last word)
        cursor.movePosition(on ? QTextCursor::EndOfBlock : QTextCursor::StartOfBlock, QTextCursor::KeepAnchor);
        cursor.removeSelectedText();
        return true;
    }
    const auto beside = on ? block.next() : block.previous();
    auto* frame = doc->frameAt(beside.position());
    if (block.length() > 1 || frame->parentFrame() != doc->frameAt(block.position()))
        return true;  // (out of a cell)
    const auto other = on ? block.previous() : block.next();
    if (!other.isValid() || !sameCell(doc, block.position(), other.position()))
        return true;  // (Qt has a line at a table's side where there is nothing else)
    if (on) {
        cursor.deletePreviousChar();
        cursor.setPosition(frame->firstPosition());
    } else {
        QTextCursor end(doc);
        end.setPosition(frame->lastPosition());
        removeEmptyBlock(block);
        cursor = end;
    }
    return true;
}

bool deleteFormula(QTextCursor& cursor, const QKeyEvent* key)
{
    const bool on = key->matches(QKeySequence::Delete), back = key->key() == Qt::Key_Backspace && !(key->modifiers() & ~Qt::ShiftModifier);
    if (on == back || cursor.hasSelection())
        return false;
    if (const auto beside = [&] {
            QTextCursor c(cursor.document());
            c.setPosition(std::min(cursor.position() + (on ? 1 : 0), cursor.document()->characterCount() - 1));
            return c.charFormat().anchorHref();
        }(); beside.contains(QLatin1String("?formula="))) {
        const auto text = cursor.block().text();
        const int at = cursor.positionInBlock();
        const int other = on ? int(text.indexOf(')', at)) + 1 : at > 0 ? int(text.lastIndexOf('(', at - 1)) : -1;
        const auto number = on ? text.mid(at, other - at) : text.mid(std::max(0, other), at - other);
        static const QRegularExpression whole(R"(^\([^()]*\)$)");
        if (other >= 0 && whole.match(number).hasMatch()) {
            QTextCursor reference(cursor);
            reference.setPosition(cursor.block().position() + other, QTextCursor::KeepAnchor);
            cursor.beginEditBlock();
            reference.removeSelectedText();
            cursor.endEditBlock();
            return true;
        }
    }
    QTextCursor formula(cursor);
    if (!formula.movePosition(on ? QTextCursor::NextCharacter : QTextCursor::PreviousCharacter, QTextCursor::KeepAnchor) ||
        formula.selectedText() != QString(QChar::ObjectReplacementCharacter))
        return false;
    QTextCursor after(cursor.document());
    after.setPosition(formula.selectionEnd());
    if (!parseMathResourceName(after.charFormat().toImageFormat().name(), nullptr, nullptr))
        return false;
    cursor.beginEditBlock();
    formula.removeSelectedText();
    cursor.endEditBlock();
    return true;
}

void prepareNote(QTextDocument* doc)
{
    settleEmptyBlocks(doc);
    // (laid out once, not after each change. Not with those before: where paragraphs were taken
    // out, the document knows its tables again only when that is done.)
    QTextCursor all(doc);
    all.beginEditBlock();
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto frag = it.fragment();
            auto f = frag.charFormat();
            QString latex;
            if (!f.isImageFormat() && isCodeFormat(f) && f.fontFamilies().toStringList() != codeFamilies()) {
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
    countFormulas(doc, [&] { return all; }, true);  // (changed elsewhere, by a program that does not count)
    all.endEditBlock();
}

// How far apart two colours are, as WCAG counts it: 1 (the same) to 21
static qreal contrast(const QColor& a, const QColor& b)
{
    auto light = [](const QColor& c) {
        auto part = [](qreal v) { return v <= 0.03928 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
        return 0.2126 * part(c.redF()) + 0.7152 * part(c.greenF()) + 0.0722 * part(c.blueF());
    };
    const qreal x = light(a) + 0.05, y = light(b) + 0.05;
    return x > y ? x / y : y / x;
}

QColor ownColor(const QTextCharFormat& f)
{
    if (f.hasProperty(kOriginalForegroundProperty))
        return f.property(kOriginalForegroundProperty).value<QColor>();
    return f.hasProperty(QTextFormat::ForegroundBrush) ? f.foreground().color() : QColor();
}

void showReadable(QTextCharFormat& f, const QColor& base)
{
    const QColor own = ownColor(f);
    QColor shown = own;
    if (f.hasProperty(QTextFormat::BackgroundBrush) && f.background().style() != Qt::NoBrush) {
        const QColor mark = f.background().color();
        const qreal a = mark.alphaF();
        const QColor ground = QColor::fromRgbF(float(mark.redF() * a + base.redF() * (1 - a)), float(mark.greenF() * a + base.greenF() * (1 - a)),
                                               float(mark.blueF() * a + base.blueF() * (1 - a)));
        const QColor dark("#15171c"), light("#ffffff"), words = own.isValid() ? own : base.lightness() < 128 ? light : dark;
        if (contrast(words, ground) < 3.5)
            shown = contrast(dark, ground) > contrast(light, ground) ? dark : light;
    } else if (own.isValid() && unreadableOn(own, base)) {
        shown = QColor();
    }
    if (shown.isValid())
        f.setForeground(shown);
    else
        f.clearForeground();
    if (shown == own)
        f.clearProperty(kOriginalForegroundProperty);
    else
        f.setProperty(kOriginalForegroundProperty, own);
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
            if (f.isAnchor() && !f.anchorHref().isEmpty()) {
                // a link: the palette's link colour, in this theme and back in the other (its
                // own is neither shown nor saved, as when pasted)
                if (!f.hasProperty(kOriginalForegroundProperty) && f.foreground().color() == link)
                    continue;
                f.clearProperty(kOriginalForegroundProperty);
                f.setForeground(link);
                changes.push_back({frag.position(), frag.position() + frag.length(), f});
                continue;
            }
            if (!f.hasProperty(kOriginalForegroundProperty) && !f.hasProperty(QTextFormat::ForegroundBrush) &&
                !f.hasProperty(QTextFormat::BackgroundBrush))
                continue;
            const auto before = f;
            showReadable(f, base);
            if (f == before)
                continue;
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
