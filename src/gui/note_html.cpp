#include "gui/note_html.h"

#include "gui/note_text.h"

#include <QFontMetricsF>
#include <QImage>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextBoundaryFinder>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

#include <algorithm>
#include <functional>
#include <numeric>
#include <optional>
#include <vector>

#include "gui/app_context.h"
#include "gui/common.h"
#include "core/formula_tag.h"
#include "gui/math_render.h"
#include "gui/note_layout.h"
#include "gui/rich_text_images.h"

namespace {
// what marks a caption's paragraph while the HTML becomes a document (noteHtmlForEditor):
// a block's user state, which QTextDocument keeps whatever the paragraph begins with
constexpr int kCaptionState = 0x43415054;
// a formula's own colour in a copy (Qt's HTML keeps no colour for an image, but its alt text)
const QString kColorMark = "ournotes-color:";
}

namespace on::gui {

bool isDisplayedFormula(const QTextBlock& block)
{
    if (block.length() != 2 || block.textList() || block.text() != QString(QChar::ObjectReplacementCharacter))
        return false;
    const auto bf = block.blockFormat();
    const auto name = block.begin().fragment().charFormat().toImageFormat().name();
    return name.startsWith(QLatin1String("math:d:")) && !bf.hasProperty(kCaptionProperty) && (!bf.nonBreakableLines() || bf.headingLevel() > 0);
}

// Zotero stores formulas as <span class="math">$…$</span> and <pre class="math">$$…$$</pre>.
QString mathMarkupToImages(const QString& html)
{
    // a display formula may have a colour (OurNotes writes it so; an inline one is in a
    // coloured span, like text)
    static const QRegularExpression display(R"re(<pre class="math"(?: style="color: (#[0-9A-Fa-f]{6})")?>([\s\S]*?)</pre>)re");
    static const QRegularExpression inl(R"re(<span class="math">([\s\S]*?)</span>)re");
    auto strip = [](QString tex, const QString& delim) {
        tex = qs(htmlUnescape(ss(tex))).trimmed();
        if (tex.startsWith(delim) && tex.endsWith(delim) && tex.size() >= 2 * delim.size())
            tex = tex.mid(delim.size(), tex.size() - 2 * delim.size());
        return tex.trimmed();
    };
    QString result;
    qsizetype i = 0;
    for (auto it = display.globalMatch(html); it.hasNext();) {
        auto m = it.next();
        result += html.mid(i, m.capturedStart() - i);
        QString img = "<img src=\"" + mathResourceName(strip(m.captured(2), "$$"), true) + "\" style=\"vertical-align: middle\">";
        if (!m.captured(1).isEmpty())
            img = "<span style=\"color: " + m.captured(1) + "\">" + img + "</span>";
        result += "<p align=\"center\">" + img + "</p>";
        i = m.capturedEnd();
    }
    result += html.mid(i);
    QString final;
    i = 0;
    auto it = inl.globalMatch(result);
    while (it.hasNext()) {
        auto m = it.next();
        final += result.mid(i, m.capturedStart() - i);
        final += "<img src=\"" + mathResourceName(strip(m.captured(1), "$"), false) +
                 "\" style=\"vertical-align: middle\">";
        i = m.capturedEnd();
    }
    final += result.mid(i);
    return final;
}

namespace {

struct Row {
    qsizetype end = 0;  // after its </tr> and the room after it
    QString cells;  // its own cells, the tables in them left out
};

// The row that starts at `at`, the tables in its cells passed over (a row's end is not the
// first </tr>: a table in a cell has its own); nothing when none starts there, or it is not
// closed before its table is.
std::optional<Row> rowAt(const QString& html, qsizetype at)
{
    constexpr auto ci = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression start(R"re(<tr\b[^>]*>)re", ci);
    static const QRegularExpression tag(R"re(<(/?)(table|tr)\b[^>]*>)re", ci);
    auto s = start.match(html, at, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
    if (!s.hasMatch())
        return std::nullopt;
    Row row;
    qsizetype from = s.capturedEnd();  // its own since here
    int depth = 0;  // in tables in its cells
    for (auto it = tag.globalMatch(html, s.capturedEnd()); it.hasNext();) {
        auto t = it.next();
        bool closing = !t.capturedView(1).isEmpty();
        bool table = t.capturedView(2).compare(u"table", Qt::CaseInsensitive) == 0;
        if (table && !closing) {
            if (depth++ == 0)
                row.cells += html.mid(from, t.capturedStart() - from);
        } else if (depth > 0) {
            if (table && --depth == 0)
                from = t.capturedEnd();
        } else if (table || !closing) {
            return std::nullopt;  // its table's end, or the next row: not closed
        } else {
            row.cells += html.mid(from, t.capturedStart() - from);
            row.end = t.capturedEnd();
            while (row.end < html.size() && html[row.end].isSpace())
                ++row.end;
            return row;
        }
    }
    return std::nullopt;
}

} // namespace

// The cells of a table that stands in a header cell: not bold for that
static QString plainCellsInHeaders(const QString& html)
{
    static const QRegularExpression tag(R"re(<(/?table|t[dh])\b[^>]*>)re", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression style(R"re(\bstyle\s*=\s*["'])re", QRegularExpression::CaseInsensitiveOption);
    QString out;
    qsizetype last = 0;
    std::vector<bool> header;  // of each table open: is its cell a header's
    for (auto it = tag.globalMatch(html); it.hasNext();) {
        const auto t = it.next();
        const auto name = t.capturedView(1);
        if (name.compare(u"table", Qt::CaseInsensitive) == 0) {
            header.push_back(false);
        } else if (name.startsWith('/')) {
            if (!header.empty())
                header.pop_back();
        } else if (!header.empty()) {
            header.back() = name.compare(u"th", Qt::CaseInsensitive) == 0;
            if (header.back() || std::find(header.begin(), header.end(), true) == header.end())
                continue;
            const auto has = style.match(html, t.capturedStart());
            const bool styled = has.hasMatch() && has.capturedEnd() < t.capturedEnd();
            const auto at = styled ? has.capturedEnd() : t.capturedEnd(1);
            out += html.mid(last, at - last) + (styled ? "font-weight: normal; " : " style=\"font-weight: normal\"");
            last = at;
        }
    }
    return out + html.mid(last);
}

QString tableHeadersForEditor(const QString& html)
{
    constexpr auto ci = QRegularExpression::CaseInsensitiveOption;
    constexpr auto here = QRegularExpression::AnchorAtOffsetMatchOption;
    static const QRegularExpression table(R"re(<table\b[^>]*>)re", ci);
    // what may come before the rows: room, a caption, column groups
    static const QRegularExpression before(R"re((?:\s+|<caption\b[\s\S]*?</caption\s*>|<colgroup\b[\s\S]*?</colgroup\s*>|<col\b[^>]*>)+)re", ci);
    static const QRegularExpression body(R"re(<tbody\b[^>]*>\s*)re", ci);
    static const QRegularExpression th(R"re(<th\b)re", ci), td(R"re(<td\b)re", ci);
    // each table's, in a table's cells too: what is taken out at a place, and put in
    struct Edit {
        qsizetype at, taken;
        QString put;
    };
    std::vector<Edit> edits;
    for (auto it = table.globalMatch(html); it.hasNext();) {
        auto m = it.next();
        qsizetype at = m.capturedEnd();
        if (auto b = before.match(html, at, QRegularExpression::NormalMatch, here); b.hasMatch())
            at = b.capturedEnd();
        qsizetype head = at;  // where the <thead> goes
        QString tbody;
        if (auto b = body.match(html, at, QRegularExpression::NormalMatch, here); b.hasMatch()) {
            tbody = b.captured(0);
            at = b.capturedEnd();
        }
        qsizetype rows = at;  // its first rows of header cells only
        while (auto r = rowAt(html, at)) {
            if (!r->cells.contains(th) || r->cells.contains(td))
                break;
            at = r->end;
        }
        if (at == rows)
            continue;
        edits.push_back({head, rows - head, "<thead>"});
        edits.push_back({at, 0, "</thead>" + tbody});
    }
    // in the order of their places (a table in a header cell: within its table's)
    std::stable_sort(edits.begin(), edits.end(), [](const Edit& a, const Edit& b) { return a.at < b.at; });
    QString out;
    qsizetype last = 0;
    for (auto& e : edits) {
        out += html.mid(last, e.at - last) + e.put;
        last = e.at + e.taken;
    }
    return out + html.mid(last);
}

constexpr qreal kTablePadding = 6;

void styleNoteTable(QTextTable* table)
{
    auto f = table->format();
    QTextTableFormat want = f;
    want.setBorder(1);
    want.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
    // a faint grey that shows on light and dark; on the phone there is more room
    auto line = table->document()->property(kTableLineProperty).value<QColor>();
    const auto desk = table->document()->property(kTableBorderProperty).value<QColor>();
    want.setBorderBrush(line.isValid() ? line : desk.isValid() ? desk : QColor(150, 150, 150));
    want.setBorderCollapse(true);
    want.setCellSpacing(0);
    if (line.isValid() || f.columnWidthConstraints().isEmpty())  // (else as fitTableColumns has it)
        want.setCellPadding(line.isValid() ? 7 : kTablePadding);
    want.setTopMargin(8);
    want.setBottomMargin(line.isValid() ? 14 : 8);
    if (want != f)
        table->setFormat(want);
    // each cell's content at the top of its row, as Zotero shows it (and as it is saved: a
    // table from a spreadsheet had its cells at the bottom)
    for (int r = 0; r < table->rows(); ++r)
        for (int c = 0; c < table->columns(); ++c) {
            auto cell = table->cellAt(r, c);
            auto cf = cell.format().toTableCellFormat();
            if (cell.row() != r || cell.column() != c || !cf.hasProperty(QTextFormat::TextVerticalAlignment))
                continue;  // (a span's, or as it should be)
            cf.clearProperty(QTextFormat::TextVerticalAlignment);
            cell.setFormat(cf);
        }
}

QTextCharFormat captionCharFormat()
{
    QTextCharFormat f;
    f.setForeground(QColor(0x88, 0x88, 0x88));  // (readable on dark and on light)
    f.setProperty(QTextFormat::FontSizeAdjustment, -1);
    f.setProperty(kCaptionProperty, true);
    return f;
}

void setCaption(QTextBlock block, bool caption)
{
    QTextCursor c(block);
    auto bf = block.blockFormat();
    if (caption)
        bf.setProperty(kCaptionProperty, true);
    else
        bf.clearProperty(kCaptionProperty);
    c.setBlockFormat(bf);
    c.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    auto cf = block.charFormat();
    if (caption) {
        cf.merge(captionCharFormat());
        // smaller and gray; text with a colour of its own keeps it
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto frag = it.fragment();
            auto f = frag.charFormat();
            auto add = captionCharFormat();
            if (f.hasProperty(QTextFormat::ForegroundBrush) || f.hasProperty(kOriginalForegroundProperty))
                add.clearProperty(QTextFormat::ForegroundBrush);
            QTextCursor part(c.document());
            part.setPosition(frag.position());
            part.setPosition(frag.position() + frag.length(), QTextCursor::KeepAnchor);
            part.mergeCharFormat(add);
        }
    } else {
        for (int p : {(int)QTextFormat::ForegroundBrush, (int)QTextFormat::FontSizeAdjustment, kCaptionProperty})
            cf.clearProperty(p);
        // its text as it was before it was a caption's: its own colour and size kept
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto frag = it.fragment();
            auto f = frag.charFormat();
            if (!f.hasProperty(kCaptionProperty))
                continue;
            if (f.foreground().color() == captionCharFormat().foreground().color())
                f.clearProperty(QTextFormat::ForegroundBrush);
            f.clearProperty(QTextFormat::FontSizeAdjustment);
            f.clearProperty(kCaptionProperty);
            QTextCursor part(c.document());
            part.setPosition(frag.position());
            part.setPosition(frag.position() + frag.length(), QTextCursor::KeepAnchor);
            part.setCharFormat(f);
        }
    }
    c.setBlockCharFormat(cf);
}

void markForCopy(QTextDocument* doc)
{
    struct Change {
        int start, end;
        QTextCharFormat format;
    };
    std::vector<Change> changes;
    auto gray = captionCharFormat().foreground().color();
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        if (block.blockFormat().hasProperty(kCaptionProperty) && block.length() > 1)
            block.setUserState(kCaptionState);
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto frag = it.fragment();
            auto f = frag.charFormat();
            bool changed = false;
            if (f.hasProperty(kOriginalForegroundProperty)) {  // (hidden for contrast: its own)
                if (const auto own = ownColor(f); own.isValid())
                    f.setForeground(own);
                else
                    f.clearForeground();
                f.clearProperty(kOriginalForegroundProperty);
                changed = true;
            }
            if (f.hasProperty(kCaptionProperty)) {  // (the caption's look: made again for a caption)
                if (f.foreground().color() == gray)
                    f.clearProperty(QTextFormat::ForegroundBrush);
                f.clearProperty(QTextFormat::FontSizeAdjustment);
                f.clearProperty(kCaptionProperty);
                changed = true;
            }
            if (f.isImageFormat() && parseMathResourceName(f.toImageFormat().name(), nullptr, nullptr) &&
                f.hasProperty(QTextFormat::ForegroundBrush)) {  // (a formula's colour: see readCopy)
                f.setProperty(QTextFormat::ImageAltText, kColorMark + f.foreground().color().name());
                changed = true;
            }
            if (changed)
                changes.push_back({frag.position(), frag.position() + frag.length(), f});
        }
    }
    QTextCursor c(doc);
    for (auto& change : changes) {
        c.setPosition(change.start);
        c.setPosition(change.end, QTextCursor::KeepAnchor);
        c.setCharFormat(change.format);
    }
    // an empty caption (one begun and left so, or where the selection ended) is not copied, as
    // it is not saved: its gray would be the line's it is pasted on
    std::vector<int> empty;
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        if (block.blockFormat().hasProperty(kCaptionProperty) && block.length() <= 1)
            empty.push_back(block.position());
    for (auto it = empty.rbegin(); it != empty.rend(); ++it) {
        auto block = doc->findBlock(*it);
        auto previous = block.previous();
        if (previous.isValid() && QTextCursor(previous).currentFrame() == QTextCursor(block).currentFrame()) {
            c.setPosition(block.position() - 1);
            c.setPosition(block.position(), QTextCursor::KeepAnchor);
            c.removeSelectedText();
        } else {  // (the copy's first line: a paragraph, empty)
            QTextCursor(block).setBlockFormat(QTextBlockFormat());
            QTextCursor(block).setBlockCharFormat(QTextCharFormat());
        }
    }
}

void readCopy(QTextDocument* doc)
{
    struct Change {
        int start, end;
        QTextCharFormat format;
    };
    std::vector<Change> changes;
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto f = it.fragment().charFormat();
            auto alt = f.property(QTextFormat::ImageAltText).toString();
            if (!f.isImageFormat() || !alt.startsWith(kColorMark))
                continue;
            f.setForeground(QColor(alt.mid(kColorMark.size())));
            f.clearProperty(QTextFormat::ImageAltText);
            changes.push_back({it.fragment().position(), it.fragment().position() + it.fragment().length(), f});
        }
    QTextCursor c(doc);
    for (auto& change : changes) {
        c.setPosition(change.start);
        c.setPosition(change.end, QTextCursor::KeepAnchor);
        c.setCharFormat(change.format);
    }
    markCaptions(doc);
}

void markCaptions(QTextDocument* doc)
{
    for (auto block = doc->begin(); block.isValid(); block = block.next())
        if (block.userState() == kCaptionState) {
            block.setUserState(-1);
            setCaption(block, true);
        }
}

void styleNoteTables(QTextDocument* doc)
{
    std::vector<QTextTable*> tables;
    std::function<void(QTextFrame*)> collect = [&](QTextFrame* frame) {
        for (auto* child : frame->childFrames()) {
            if (auto* t = qobject_cast<QTextTable*>(child))
                tables.push_back(t);
            collect(child);
        }
    };
    collect(doc->rootFrame());
    for (auto* t : tables)
        styleNoteTable(t);
}

namespace {

// What a column's cells have: as it is laid out, on one line, and what cannot be broken
struct ColumnNeed {
    qreal now = 0, whole = 0, unbroken = 0, word = 0;
};

constexpr qreal kLongestWord = 180;  // (an address is broken)

// The longest word of a paragraph; in Chinese, a character with the marks that go with it. A
// formula is one as well.
qreal longestWord(QTextDocument* doc, const QTextBlock& block)
{
    auto* pictures = doc->documentLayout()->handlerForObject(QTextFormat::ImageObject);
    const QString text = block.text();
    qreal longest = 0, word = 0;
    QTextBoundaryFinder ends(QTextBoundaryFinder::Line, text);
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        const auto fragment = it.fragment();
        const QFontMetricsF font(fragment.charFormat().font());
        const int from = fragment.position() - block.position(), to = from + fragment.length();
        for (int at = from; at < to;) {
            ends.setPosition(at);
            const int next = int(ends.toNextBoundary());
            const int end = next < 0 ? to : std::min(next, to);
            if (!fragment.charFormat().isImageFormat())
                word += font.horizontalAdvance(text.mid(at, end - at).trimmed());
            else if (pictures)
                word += (end - at) * pictures->intrinsicSize(doc, block.position() + at, fragment.charFormat()).width();
            longest = std::max(longest, word);
            if (end == next)
                word = 0;
            at = end;
        }
    }
    return longest;
}

std::vector<ColumnNeed> columnNeeds(QTextTable* table)
{
    auto* doc = table->document();
    auto* layout = doc->documentLayout();
    std::vector<ColumnNeed> out(table->columns());
    for (int r = 0; r < table->rows(); ++r)
        for (int c = 0; c < table->columns(); ++c) {
            const auto cell = table->cellAt(r, c);
            if (cell.row() != r || cell.column() != c || cell.columnSpan() > 1)
                continue;
            auto& need = out[c];
            for (auto block = cell.firstCursorPosition().block(); block.isValid() && block.position() <= cell.lastPosition(); block = block.next()) {
                layout->blockBoundingRect(block);  // (laid out)
                const auto* lines = block.layout();
                need.word = std::max(need.word, longestWord(doc, block));
                const qreal aside = block.blockFormat().leftMargin() + (block.textList() ? doc->indentWidth() * block.textList()->format().indent() : 0);
                qreal line = 0;
                for (int i = 0; i < lines->lineCount(); ++i) {
                    const auto l = lines->lineAt(i);
                    need.now = need.now ? std::min(need.now, l.width() + aside) : l.width() + aside;
                    line += l.naturalTextWidth();
                    need.whole = std::max(need.whole, line + aside);
                    if (const int end = l.textStart() + l.textLength(); end > 0 && end <= block.text().size() && block.text()[end - 1] == QChar::LineSeparator)
                        line = 0;
                }
                for (auto it = block.begin(); !it.atEnd(); ++it) {
                    const auto f = it.fragment().charFormat();
                    if (!f.isImageFormat())
                        continue;
                    if (auto* object = layout->handlerForObject(QTextFormat::ImageObject))
                        need.unbroken = std::max(need.unbroken, object->intrinsicSize(doc, it.fragment().position(), f).width() + aside);
                }
            }
        }
    return out;
}

} // namespace

bool fitTableColumns(QTextDocument* doc, qreal width)
{
    std::vector<std::pair<QTextTable*, QTextTableFormat>> changed;
    for (auto* frame : doc->rootFrame()->childFrames()) {
        auto* table = qobject_cast<QTextTable*>(frame);
        if (!table)
            continue;
        auto f = table->format();
        const auto needs = columnNeeds(table);
        const qreal room = width - f.border() - 2;
        auto sum = [](const std::vector<qreal>& widths) { return std::accumulate(widths.begin(), widths.end(), 0.0); };
        std::vector<qreal> whole, words, formulas;
        for (const qreal padding : {kTablePadding, kTablePadding / 2}) {  // (where it is narrow, less room in them)
            f.setCellPadding(padding);
            auto with = [&](qreal w) { return std::ceil(w + 2 * padding + f.border()) + 1; };
            whole.clear(), words.clear(), formulas.clear();
            for (auto& need : needs) {
                whole.push_back(with(std::max(need.whole, need.unbroken)));
                words.push_back(with(std::max(need.unbroken, std::min(need.word, kLongestWord))));
                formulas.push_back(with(std::max<qreal>(8, need.unbroken)));
            }
            if (sum(words) < room)
                break;
        }
        std::vector<qreal> widths;
        if (sum(whole) > room && sum(words) < room) {  // the rest to those that have more to say
            const qreal least = sum(words), more = sum(whole) - least;
            for (size_t c = 0; c < words.size(); ++c)
                widths.push_back(words[c] + std::floor((room - least) * (whole[c] - words[c]) / more));
        } else if (sum(whole) > room) {  // the narrow ones as they need, the others alike, none less than its formulas
            auto at = [&](qreal most) {
                std::vector<qreal> out;
                for (size_t c = 0; c < words.size(); ++c)
                    out.push_back(std::max(formulas[c], std::min(words[c], most)));
                return out;
            };
            qreal low = 0, high = room;
            for (int i = 0; i < 24; ++i) {
                const qreal most = (low + high) / 2;
                (sum(at(most)) <= room ? low : high) = most;
            }
            widths = at(std::floor(low));
        }
        QList<QTextLength> columns;
        for (qreal w : widths)
            columns << QTextLength(QTextLength::FixedLength, w);
        if (columns == table->format().columnWidthConstraints() && f.cellPadding() == table->format().cellPadding())
            continue;
        columns.isEmpty() ? f.clearColumnWidthConstraints() : f.setColumnWidthConstraints(columns);
        changed.push_back({table, f});
    }
    return setFormatsQuietly(doc, changed);
}

bool fitNoteTables(QTextDocument* doc, qreal width, qreal least)
{
    std::vector<std::pair<QTextTable*, QTextTableFormat>> tables, changes;
    for (auto* frame : doc->rootFrame()->childFrames())
        if (auto* table = qobject_cast<QTextTable*>(frame))
            tables.push_back({table, table->format()});
    auto change = [&] {
        if (!setFormatsQuietly(doc, changes))
            for (auto& [table, format] : changes)
                table->setFormat(format);
        const bool any = !changes.empty();
        changes.clear();
        return any;
    };
    for (auto& [table, f] : tables)
        if (!f.columnWidthConstraints().isEmpty()) {  // (for another width: as Qt has them first)
            f.clearColumnWidthConstraints();
            changes.push_back({table, f});
        }
    bool changed = change();
    if (!tables.empty())
        doc->documentLayout()->documentSize();
    for (auto& [table, f] : tables) {
        const auto needs = columnNeeds(table);
        const qreal around = 2 * f.cellPadding() + f.border();
        qreal whole = 0, sum = 0;
        std::vector<qreal> widths;
        bool squeezed = false;
        for (auto& n : needs) {
            const qreal want = std::max({n.unbroken, std::min(n.word, kLongestWord), std::min(n.whole, least)});
            squeezed = squeezed || n.now < want - 1;
            widths.push_back(std::ceil(want + around) + 1);
            sum += widths.back();
            whole += n.whole + around;
        }
        if (!squeezed)
            continue;
        if (sum < width && whole > sum)  // the rest to those that have more to say
            for (size_t c = 0; c < needs.size(); ++c)
                widths[c] += std::floor((width - sum - 2) * std::max<qreal>(0, needs[c].whole + around - widths[c]) / whole);
        QList<QTextLength> columns;
        for (qreal w : widths)
            columns << QTextLength(QTextLength::FixedLength, w);
        f.setColumnWidthConstraints(columns);
        changes.push_back({table, f});
    }
    return change() || changed;
}

QString noteHtmlForEditor(const QString& rawHtml, int64_t libraryId, QTextDocument* doc)
{
    QString html = tableHeadersForEditor(mathMarkupToImages(rawHtml));
    // #rrggbbaa, which Qt reads as #aarrggbb
    static const QRegularExpression seenThrough(R"re((color\s*:\s*)#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})(?![0-9a-f]))re",
                                                QRegularExpression::CaseInsensitiveOption);
    for (qsizetype at = 0;;) {
        const auto m = seenThrough.match(html, at);
        if (!m.hasMatch())
            break;
        const auto part = [&](int i) { return m.captured(i).toInt(nullptr, 16); };
        const auto rgba = m.captured(1) + QString("rgba(%1, %2, %3, %4%)").arg(part(2)).arg(part(3)).arg(part(4)).arg(100.0 * part(5) / 255, 0, 'f', 2);
        html.replace(m.capturedStart(), m.capturedLength(), rgba);
        at = m.capturedStart() + rgba.size();
    }
    // a caption (<p class="caption">) is marked by a user state, which QTextDocument keeps
    // (it keeps no class); markCaptions makes it a caption. (An empty one is left out: an
    // empty paragraph is dropped, and its state would go to the one after it. Empty: nothing
    // in it but room and tags, spans, comments, <br>; a picture is something.)
    constexpr auto ci = QRegularExpression::CaseInsensitiveOption;
    static const QRegularExpression caption(R"re(<p\b([^>]*?)\s*\bclass\s*=\s*["']caption["']([^>]*)>)re", ci);
    static const QRegularExpression end(R"re(</p\s*>)re", ci);
    static const QRegularExpression tag(R"re(<!--[\s\S]*?-->|<(?!img\b)[^>]*>)re", ci);
    static const QRegularExpression style(R"re(\bstyle\s*=\s*(["'])(.*?)\1)re", ci);
    QString marked;
    qsizetype done = 0;
    for (auto it = caption.globalMatch(html); it.hasNext();) {
        auto m = it.next();
        auto close = end.match(html, m.capturedEnd());
        if (close.hasMatch() && html.mid(m.capturedEnd(), close.capturedStart() - m.capturedEnd()).remove(tag).trimmed().isEmpty())
            continue;
        QString attrs = m.captured(1) + m.captured(2), state = QString("-qt-user-state: %1").arg(kCaptionState);
        if (auto s = style.match(attrs); s.hasMatch()) {
            QString css = s.captured(2).trimmed().replace('"', '\'');  // (in double quotes now: font-family: "Times")
            if (css.endsWith(';'))
                css.chop(1);
            attrs.replace(s.capturedStart(), s.capturedLength(), "style=\"" + (css.isEmpty() ? state : css + "; " + state) + "\"");
        } else {
            attrs += " style=\"" + state + "\"";
        }
        marked += html.mid(done, m.capturedStart() - done) + "<p" + attrs + ">";
        done = m.capturedEnd();
    }
    html = marked + html.mid(done);
    static const QRegularExpression img(R"re(<img\b([^>]*?)data-attachment-key="([A-Za-z0-9]+)"([^>]*)>)re");
    auto& lib = AppContext::get().library();
    QString out;
    qsizetype last = 0;
    auto it = img.globalMatch(html);
    while (it.hasNext()) {
        auto m = it.next();
        out += html.mid(last, m.capturedStart() - last);
        auto key = m.captured(2);
        auto name = "attachment:" + key;
        if (auto att = lib.item(libraryId, ss(key))) {
            QImage image(qpath(lib.attachmentFile(libraryId, *att)));
            if (!image.isNull())
                doc->addResource(QTextDocument::ImageResource, QUrl(name), image);
        }
        out += "<img" + m.captured(1) + "src=\"" + name + "\"" + m.captured(3) + ">";
        last = m.capturedEnd();
    }
    out += html.mid(last);
    out = plainCellsInHeaders(out);
    // an empty paragraph, heading or list item: Qt leaves it out, so there is something in it
    // until it is read (settleEmptyBlocks)
    static const QRegularExpression empty(R"re(<(p|h[1-6]|li)\b((?:(?!caption|-qt-user-state)[^>])*)>\s*(?=</\1\s*>|<(?:ul|ol)\b))re", ci);
    out.replace(empty, "<\\1\\2>" + QString(kEmptyBlock));
    static const QRegularExpression emptyCell(R"re((<t[dh]\b[^>]*>)\s*(?=</t[dh]\s*>))re", ci);  // (it would not be centred)
    out.replace(emptyCell, "\\1" + QString(kEmptyBlock));
    // code's empty lines at its start (after the line break that is not read) and its end
    static const QRegularExpression first(R"re((<pre\b[^>]*>)\n)re", ci), firstEmpty(R"re((<pre\b[^>]*>)(?=\n|</pre>))re", ci),
        lastEmpty(R"re(\n(?=</pre>))re", ci);
    out.replace(first, "\\1");
    out.replace(firstEmpty, "\\1" + QString(kEmptyBlock));
    out.replace(lastEmpty, "\n" + QString(kEmptyBlock));
    return out;
}

void settleEmptyBlocks(QTextDocument* doc)
{
    QTextCursor all(doc);
    all.beginEditBlock();  // (Qt lays out half a table otherwise, after the first of the changes, and crashes)
    for (auto block = doc->lastBlock(); block.isValid();) {
        const auto before = block.previous();
        const auto text = block.text();
        if (text.size() == 1 && text[0] == kEmptyBlock) {
            QTextCursor c(block);
            c.deleteChar();
        } else if (text.isEmpty() && block.next().isValid() && sameCell(doc, block.position(), block.next().position()) && !block.blockFormat().nonBreakableLines() &&
                   !block.blockFormat().hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) {
            removeEmptyBlock(block);  // one that Qt made, after a table say, and not the note's
        } else if (text.startsWith(kEmptyBlock)) {  // (a list item with a list under it, as others write it)
            QTextCursor c(block);
            c.deleteChar();
        }
        block = before;
    }
    all.endEditBlock();
}

namespace {

QString esc(const QString& s) { return s.toHtmlEscaped(); }

// Text as it is seen: HTML has a space at a line's start, a second one and a tab as nothing. `open`:
// at a line's start, or after a space, before the text; and after it.
QString shownText(const QString& s, bool& open)
{
    QString out;
    for (const QChar c : s) {
        if (c == ' ') {
            out += open ? "&nbsp;" : " ";
            open = !open;  // (every other: a long gap can still be a line's end)
        } else if (c == '\t') {
            out += "&nbsp;&nbsp;&nbsp;&nbsp;";
            open = false;
        } else if (c == QChar::LineSeparator) {
            out += "<br>";
            open = true;
        } else {
            out += c == QChar::Nbsp ? QStringLiteral("&nbsp;") : esc(c);
            open = false;
        }
    }
    return out;
}

bool isMonospace(const QTextCharFormat& f)
{
    if (f.fontFixedPitch())
        return true;
    auto families = f.fontFamilies().toStringList();
    for (auto& fam : families)
        if (fam.contains("mono", Qt::CaseInsensitive) || fam.contains("courier", Qt::CaseInsensitive))
            return true;
    return false;
}

QString mathSourceLatex(const QString& text, bool display)
{
    QString delim = display ? "$$" : "$";
    QString t = text;
    if (t.startsWith(delim) && t.endsWith(delim) && t.size() >= 2 * delim.size())
        t = t.mid(delim.size(), t.size() - 2 * delim.size());
    return t.trimmed();
}

// The colour a formula has of its own (that of the text it was typed in), also when hidden
// for contrast in dark mode; invalid if none.
QColor ownFormulaColor(const QTextCharFormat& f)
{
    if (f.hasProperty(kOriginalForegroundProperty))
        return f.property(kOriginalForegroundProperty).value<QColor>();
    return f.hasProperty(QTextFormat::ForegroundBrush) ? f.foreground().color() : QColor();
}

// An inline formula with a colour of its own is in a coloured span, as Zotero colours text. (A number
// that was counted is not one's in a line: KaTeX draws none there.)
QString inlineFormula(const QTextCharFormat& f, QString latex)
{
    if (const auto tag = readFormulaTag(ss(latex)); tag.counted)
        latex = qs(tag.body);
    static const QRegularExpression gaps(QStringLiteral("[ \\t\\x{a0}]+"));  // (one space in LaTeX, and in HTML)
    latex = latex.replace(gaps, " ").trimmed();
    QString html = "<span class=\"math\">$" + esc(latex) + "$</span>";
    QColor colour = ownFormulaColor(f);
    return colour.isValid() ? "<span style=\"color: " + colour.name() + "\">" + html + "</span>" : html;
}

QString displayFormula(const QTextCharFormat& f, const QString& latex)
{
    QColor colour = ownFormulaColor(f);
    return "<pre class=\"math\"" + (colour.isValid() ? " style=\"color: " + colour.name() + "\"" : QString()) + ">$$" + esc(latex) +
           "$$</pre>";
}

// caption: the fragment is in a caption, whose gray (the text's unless it has a colour of its
// own) is not saved, hidden as too near the background to read (adaptColors) or not.
struct Piece {
    QString open, text, close;  // its tags around it
};

Piece fragmentHtml(const QTextFragment& frag, const QTextCharFormat& blockDefault, bool& spaceOpen, QSizeF size = {}, bool caption = false)
{
    auto f = frag.charFormat();
    auto gray = captionCharFormat().foreground().color();
    if (caption && (f.hasProperty(kOriginalForegroundProperty)
                        ? f.property(kOriginalForegroundProperty).value<QColor>() == gray
                        : f.hasProperty(QTextFormat::ForegroundBrush) && f.foreground().color() == gray)) {
        f.clearProperty(kOriginalForegroundProperty);
        f.clearProperty(QTextFormat::ForegroundBrush);
    }
    if (f.property(kMathSourceProperty).toInt() || f.isImageFormat())
        spaceOpen = false;
    if (int kind = f.property(kMathSourceProperty).toInt()) {
        auto latex = mathSourceLatex(frag.text(), kind == 2);
        // an empty one is its signs, as text: what stays when it is left so
        return {{}, latex.isEmpty() ? esc(kind == 2 ? "$$$$" : "$$") : inlineFormula(f, latex), {}};
    }
    if (f.isImageFormat()) {
        auto img = f.toImageFormat();
        QString attrs;
        qreal w = size.isValid() ? size.width() : img.width(), h = size.isValid() ? size.height() : img.height();
        if (w > 0)  // (a pixel at least; no larger than a picture is: past an int's range, qRound is undefined)
            attrs += QString(" width=\"%1\"").arg(qRound(std::clamp<qreal>(w, 1, kLargestPictureSide)));
        if (h > 0)
            attrs += QString(" height=\"%1\"").arg(qRound(std::clamp<qreal>(h, 1, kLargestPictureSide)));
        auto name = img.name();
        QString latex;
        if (parseMathResourceName(name, &latex, nullptr))
            return {{}, inlineFormula(f, latex), {}};
        if (name.startsWith("attachment:"))
            return {{}, "<img data-attachment-key=\"" + esc(name.mid(11)) + "\"" + attrs + ">", {}};
        return {{}, "<img src=\"" + esc(name) + "\"" + attrs + ">", {}};
    }
    const QString text = shownText(frag.text(), spaceOpen);
    QString open, close;
    auto wrap = [&](const QString& tag, const QString& attrs = {}) {
        open += "<" + tag + attrs + ">";
        close = "</" + tag + ">" + close;
    };
    if (f.isAnchor() && !f.anchorHref().isEmpty())
        wrap("a", " href=\"" + esc(f.anchorHref()) + "\"");
    if (f.fontWeight() >= QFont::DemiBold && blockDefault.fontWeight() < QFont::DemiBold)
        wrap("strong");
    if (f.fontItalic())
        wrap("em");
    if (f.fontUnderline() && !f.isAnchor())
        wrap("u");
    if (f.fontStrikeOut())
        wrap("s");
    if (f.verticalAlignment() == QTextCharFormat::AlignSuperScript)
        wrap("sup");
    else if (f.verticalAlignment() == QTextCharFormat::AlignSubScript)
        wrap("sub");
    if (isMonospace(f) && !isMonospace(blockDefault))
        wrap("code");
    QStringList style;
    if (const auto own = ownColor(f); own.isValid() && !f.isAnchor())  // (a link's colour is not its own)
        style << "color: " + own.name();
    if (f.hasProperty(QTextFormat::BackgroundBrush) && f.background().style() != Qt::NoBrush)
    {
        // (one seen through has its strength after it, as Zotero writes it: #ffd40080)
        const QColor mark = f.background().color();
        style << "background-color: " + mark.name() + (mark.alpha() < 255 ? QString("%1").arg(mark.alpha(), 2, 16, QChar('0')) : QString());
    }
    if (!style.isEmpty())
        wrap("span", " style=\"" + style.join("; ") + "\"");
    return {open, text, close};
}

// Where a block is, for the weight its text has unless it is marked bold: a heading's and a
// header cell's text is bold by definition; another cell's is not (Qt reads a <th> as bold
// text, which a cell not in the header row keeps as <strong>).
enum class Cell { None, Header, Body };

QString blockContent(const QTextBlock& block, Cell cell = Cell::None)
{
    QString out, open, close;
    // (pieces side by side in the same tags are one: they differ in what is not saved)
    auto add = [&](const Piece& piece) {
        if (piece.open != open) {
            out += close + piece.open;
            open = piece.open;
            close = piece.close;
        }
        out += piece.text;
    };
    auto def = block.charFormat();
    if (cell == Cell::Body)
        def.setFontWeight(QFont::Normal);
    if (block.blockFormat().headingLevel() > 0 || cell == Cell::Header)
        def.setFontWeight(QFont::Bold);  // headings are bold by definition
    bool caption = block.blockFormat().hasProperty(kCaptionProperty);
    // pictures alone on a line: all as high as the row, as they are shown (when all can be
    // measured: one not downloaded yet keeps the size it has, or has none)
    auto row = pictureRow(block);
    qreal height = row.size() > 1 ? rowHeight(block.document(), block) : 0;
    for (auto it = block.begin(); height > 0 && !it.atEnd(); ++it)
        if (!pictureKnown(block.document(), it.fragment().charFormat().toImageFormat()))
            height = 0;
    bool spaceOpen = true;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        auto frag = it.fragment();
        if (!frag.isValid())
            continue;
        if (!isPicture(frag.charFormat())) {
            add(fragmentHtml(frag, def, spaceOpen, {}, caption));
            continue;
        }
        QSizeF size;  // (as stored)
        if (height > 0) {
            auto own = pictureSize(block.document(), frag.charFormat().toImageFormat());
            size = QSizeF(height * own.width() / std::max<qreal>(1, own.height()), height);
        }
        for (int i = 0; i < frag.length(); ++i)  // (the same picture twice is one fragment)
            add(fragmentHtml(frag, def, spaceOpen, size));
    }
    return out + close;
}

// A paragraph holding only a display formula (rendered, or being edited): as Zotero keeps it.
std::optional<QString> displayFormulaHtml(const QTextBlock& block)
{
    if (auto first = block.begin(); !first.atEnd() && first.fragment().charFormat().property(kMathSourceProperty).toInt() == 2 &&
                                    first.fragment().length() == block.length() - 1 &&
                                    !mathSourceLatex(first.fragment().text(), true).isEmpty())
        return displayFormula(first.fragment().charFormat(), mathSourceLatex(first.fragment().text(), true));
    if (block.text() == QString(QChar::ObjectReplacementCharacter)) {
        auto f = block.begin().fragment().charFormat();
        QString latex;
        bool display = false;
        if (f.isImageFormat() && parseMathResourceName(f.toImageFormat().name(), &latex, &display) && display)
            return displayFormula(f, latex);
    }
    return std::nullopt;
}

void serializeBlocks(QTextFrame::iterator it, QString& out, Cell cell = Cell::None);

// A cell whose blocks are all plain paragraphs: written as their text, lines apart, as Zotero
// writes such a cell too; anything else (a list, a heading, a quote, code, a formula on a
// line of its own) is written as the blocks it is.
bool plainCell(const QTextTableCell& cell)
{
    for (auto it = cell.begin(); !it.atEnd(); ++it) {
        auto block = it.currentBlock();
        if (it.currentFrame() || !block.isValid())
            continue;
        auto bf = block.blockFormat();
        if (block.textList() || bf.headingLevel() > 0 || bf.nonBreakableLines() || bf.leftMargin() >= 20 ||
            bf.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth) || displayFormulaHtml(block))
            return false;
    }
    return true;
}

// The header row's cells are <th>, and say how they are aligned (a <th> is centred unless
// it says otherwise); other cells say so when centred or to the right.
void serializeTable(QTextTable* table, QString& out)
{
    int headerRows = table->format().headerRowCount();
    out += "<table>";
    for (int r = 0; r < table->rows(); ++r) {
        bool header = r < headerRows;
        QString tag = header ? "th" : "td";
        out += "<tr>";
        for (int c = 0; c < table->columns(); ++c) {
            auto cell = table->cellAt(r, c);
            if (cell.row() != r || cell.column() != c)
                continue;  // covered by a span
            QString attrs;
            if (cell.rowSpan() > 1)
                attrs += QString(" rowspan=\"%1\"").arg(cell.rowSpan());
            if (cell.columnSpan() > 1)
                attrs += QString(" colspan=\"%1\"").arg(cell.columnSpan());
            bool plain = plainCell(cell);
            auto align = cell.firstCursorPosition().blockFormat().alignment();
            if (!plain)  // each of its paragraphs says how it is aligned (in a header cell, where it is not to the left)
                attrs += header ? " align=\"left\"" : "";
            else if (align & Qt::AlignHCenter)
                attrs += " align=\"center\"";
            else if (align & Qt::AlignRight)
                attrs += " align=\"right\"";
            else if (header)
                attrs += " align=\"left\"";
            out += "<" + tag + attrs + ">";
            auto kind = header ? Cell::Header : Cell::Body;
            if (plain) {
                bool afterText = false;  // <br> only between two lines of text: a table breaks the line itself
                for (auto it = cell.begin(); !it.atEnd(); ++it) {
                    if (auto* inner = qobject_cast<QTextTable*>(it.currentFrame())) {  // a table in the cell
                        serializeTable(inner, out);
                        afterText = false;
                    } else if (it.currentBlock().isValid()) {
                        if (afterText)
                            out += "<br>";
                        auto content = blockContent(it.currentBlock(), kind);
                        static const QRegularExpression room("^(?:&nbsp;| )+(?=<|$)");
                        if (!afterText && out.endsWith("</table>"))
                            content.remove(room);  // (not read again after a table)
                        out += content;
                        afterText = true;
                    }
                }
            } else {
                serializeBlocks(cell.begin(), out, kind);
            }
            out += "</" + tag + ">";
        }
        out += "</tr>";
    }
    out += "</table>";
}

bool hasPicture(const QTextBlock& block)
{
    for (auto it = block.begin(); !it.atEnd(); ++it)
        if (isPicture(it.fragment().charFormat()))
            return true;
    return false;
}

void serializeBlocks(QTextFrame::iterator it, QString& out, Cell cell)
{
    QTextList* openList = nullptr;
    QList<QTextList*> listStack;
    bool inQuote = false, inPre = false;
    auto closeLists = [&](int toDepth) {
        while (listStack.size() > toDepth) {
            auto* l = listStack.takeLast();
            out += "</li>";
            out += l->format().style() == QTextListFormat::ListDecimal || l->format().style() == QTextListFormat::ListLowerAlpha ||
                           l->format().style() == QTextListFormat::ListUpperAlpha ||
                           l->format().style() == QTextListFormat::ListLowerRoman ||
                           l->format().style() == QTextListFormat::ListUpperRoman
                       ? "</ol>"
                       : "</ul>";
        }
    };
    for (; !it.atEnd(); ++it) {
        if (auto* child = it.currentFrame()) {
            closeLists(0);
            if (inPre) {
                out += "</pre>";
                inPre = false;
            }
            if (inQuote) {
                out += "</blockquote>";
                inQuote = false;
            }
            if (auto* table = qobject_cast<QTextTable*>(child))
                serializeTable(table, out);
            else
                serializeBlocks(child->begin(), out, cell);
            continue;
        }
        auto block = it.currentBlock();
        if (!block.isValid())
            continue;
        auto bf = block.blockFormat();
        auto* list = block.textList();
        // (code that was made a heading or a list's is that; a picture is not in code)
        bool pre = bf.nonBreakableLines() && !list && bf.headingLevel() == 0 && !hasPicture(block);
        bool quote = !list && !pre && bf.leftMargin() >= 20 && bf.headingLevel() == 0;
        if (!pre && inPre) {
            out += "</pre>";
            inPre = false;
        }
        if (quote != inQuote) {
            closeLists(0);
            out += quote ? "<blockquote>" : "</blockquote>";
            inQuote = quote;
        }
        if (list) {
            int depth = std::max(1, list->format().indent());
            int idx = listStack.indexOf(list);
            if (idx >= 0) {
                closeLists(idx + 1);
                out += "</li>";
            } else {
                while (!listStack.isEmpty() && listStack.last()->format().indent() >= depth)
                    closeLists(listStack.size() - 1);
                auto st = list->format().style();
                bool ordered = st == QTextListFormat::ListDecimal || st == QTextListFormat::ListLowerAlpha ||
                               st == QTextListFormat::ListUpperAlpha || st == QTextListFormat::ListLowerRoman ||
                               st == QTextListFormat::ListUpperRoman;
                out += ordered ? "<ol>" : "<ul>";
                listStack << list;
            }
            out += "<li>" + blockContent(block, cell);
            openList = list;
            continue;
        }
        closeLists(0);
        openList = nullptr;
        // (a caption that is only a formula: a caption still, the formula in its line)
        if (auto formula = pre ? std::nullopt : displayFormulaHtml(block); formula && !block.blockFormat().hasProperty(kCaptionProperty)) {
            out += *formula;
            continue;
        }
        auto content = blockContent(block, cell);
        if (bf.headingLevel() > 0) {
            auto tag = QString("h%1").arg(std::min(6, bf.headingLevel()));
            out += "<" + tag + ">" + content + "</" + tag + ">";
        } else if (pre) {
            if (!inPre) {
                out += "<pre>";
                if (block.text().isEmpty())
                    out += "\n";  // (the first line break in it is not read)
                inPre = true;
            } else {
                out += "\n";
            }
            for (auto part = block.begin(); !part.atEnd(); ++part) {
                QString latex;
                bool display = false;
                const auto f = part.fragment().charFormat();
                if (!f.isImageFormat())
                    out += esc(part.fragment().text()).replace(QChar(QChar::LineSeparator), "\n");
                else if (parseMathResourceName(f.toImageFormat().name(), &latex, &display))  // (code has a formula as it is written)
                    for (int i = 0; i < part.fragment().length(); ++i)
                        out += esc(display ? "$$" + latex + "$$" : "$" + latex + "$");
            }
        } else if (bf.hasProperty(QTextFormat::BlockTrailingHorizontalRulerWidth)) {
            out += "<hr>";
        } else {
            QString align;
            if (bf.alignment() & Qt::AlignHCenter)
                align = " style=\"text-align: center\"";
            else if (bf.alignment() & Qt::AlignRight)
                align = " style=\"text-align: right\"";
            bool caption = bf.hasProperty(kCaptionProperty);
            if (caption && block.text().trimmed().isEmpty())
                continue;  // a caption begun and left empty
            out += "<p" + QString(caption ? " class=\"caption\"" : "") + align + ">" + content + "</p>";
        }
    }
    (void)openList;
    closeLists(0);
    if (inPre)
        out += "</pre>";
    if (inQuote)
        out += "</blockquote>";
}

} // namespace

QString documentToNoteHtml(const QTextDocument* doc)
{
    QString body;
    auto first = doc->rootFrame()->begin();
    // (Qt has an empty line before a table that a note begins with)
    if (doc->begin().length() <= 1 && doc->begin().next().isValid() && doc->frameAt(doc->begin().next().position()) != doc->rootFrame())
        ++first;
    serializeBlocks(first, body);
    // drop trailing empty paragraphs
    while (body.endsWith("<p></p>"))
        body.chop(7);
    return "<div data-schema-version=\"9\">" + body + "</div>";
}

QString commentHtmlForEditor(const QString& comment)
{
    // as typed in notes: $…$ with no space inside its ends, so prices stay text
    static const QRegularExpression math(
        R"re(\$\$([^$]*\S[^$]*)\$\$|(?<![\\$])\$([^\s$](?:[^$]*[^\s$\\])?)\$(?!\d))re");
    static const QRegularExpression displayLine(R"re(^\s*\$\$[^$]*\S[^$]*\$\$\s*$)re");
    QString html;
    for (auto& line : comment.split('\n')) {
        QString body;
        qsizetype last = 0;
        auto it = math.globalMatch(line);
        while (it.hasNext()) {
            auto m = it.next();
            body += line.mid(last, m.capturedStart() - last).toHtmlEscaped();
            bool display = m.capturedLength(1) > 0;
            auto latex = (display ? m.captured(1) : m.captured(2)).trimmed();
            body += "<img src=\"" + mathResourceName(latex, display) + "\" style=\"vertical-align: middle\">";
            last = m.capturedEnd();
        }
        body += line.mid(last).toHtmlEscaped();
        html += displayLine.match(line).hasMatch() ? "<p align=\"center\">" + body + "</p>" : "<p>" + body + "</p>";
    }
    return html;
}

QString documentToComment(const QTextDocument* doc)
{
    QStringList lines;
    for (auto block = doc->begin(); block.isValid(); block = block.next()) {
        QString line;
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto frag = it.fragment();
            auto f = frag.charFormat();
            QString latex;
            bool display = false;
            if (f.isImageFormat()) {
                if (parseMathResourceName(f.toImageFormat().name(), &latex, &display))
                    line += display ? "$$" + latex + "$$" : "$" + latex + "$";
                continue;  // other pictures have no place in a comment
            }
            QString text = frag.text();  // a formula being edited is its $…$ source already
            text.replace(QChar::LineSeparator, '\n');
            text.replace(QChar::Nbsp, ' ');
            text.remove(QChar::ObjectReplacementCharacter);
            line += text;
        }
        lines << line;
    }
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty())
        lines.removeLast();
    return lines.join('\n');
}

} // namespace on::gui
