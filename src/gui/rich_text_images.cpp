#include "gui/rich_text_images.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QFontInfo>
#include <QFontMetricsF>
#include <QImage>
#include <QPainter>
#include <QPixmap>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QUrl>

#include <algorithm>

#include "core/formula_tag.h"
#include "gui/math_render.h"
#include "gui/note_html.h"

namespace on::gui {

namespace {

QImage imageResource(QTextDocument* doc, const QString& name)
{
    QVariant v = doc->resource(QTextDocument::ImageResource, QUrl(name));
    if (v.canConvert<QImage>())
        return v.value<QImage>();
    if (v.canConvert<QPixmap>())
        return v.value<QPixmap>().toImage();
    if (v.typeId() == QMetaType::QByteArray)
        return QImage::fromData(v.toByteArray());
    return {};
}

// Width left for an object in its paragraph: page width minus margins, block
// indentation and list indentation.
qreal availableWidth(QTextDocument* doc, int pos)
{
    qreal w = doc->textWidth();
    if (w <= 0)
        return 1e9;
    w -= 2 * doc->documentMargin() + 6;
    QTextBlock block = doc->findBlock(pos);
    if (block.isValid()) {
        auto bf = block.blockFormat();
        w -= bf.leftMargin() + bf.rightMargin() + std::max<qreal>(0, bf.textIndent()) + bf.indent() * doc->indentWidth();
        if (auto* list = block.textList())
            w -= list->format().indent() * doc->indentWidth();
    }
    return std::max<qreal>(16, w);
}

QFont formatFont(QTextDocument* doc, const QTextFormat& format)
{
    return format.toCharFormat().font().resolve(doc->defaultFont());
}

// (from the block's fragments: a cursor would lay the block out, from within its layout)
QTextImageFormat imageFormatAt(const QTextDocument* doc, int pos)
{
    auto block = doc->findBlock(pos);
    for (auto it = block.begin(); !it.atEnd(); ++it)
        if (auto frag = it.fragment(); frag.position() <= pos && pos < frag.position() + frag.length())
            return frag.charFormat().toImageFormat();
    return {};
}

qreal aspectOf(const QSizeF& s) { return s.height() > 0 ? s.width() / s.height() : 1; }

// A formula's number taken out of its LaTeX, to be drawn at the end of its line; in a line of text
// right after it, where one was written by hand (what is counted are those on lines of their own)
void numberOf(const QTextDocument* doc, int pos, QString& latex, QString& number)
{
    if (!latex.contains(QLatin1String("\\tag")))
        return;
    if (!readFormulaTag(latex.toStdString()).counted || isDisplayedFormula(doc->findBlock(pos)))
        number = mathNumber(latex);
    latex = mathBody(latex);
}

} // namespace

bool isPicture(const QTextFormat& format)
{
    return format.isImageFormat() && !parseMathResourceName(format.toImageFormat().name(), nullptr, nullptr);
}

std::vector<int> pictureRow(const QTextBlock& block)
{
    std::vector<int> out;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        auto frag = it.fragment();
        if (!isPicture(frag.charFormat()))
            return {};
        for (int i = 0; i < frag.length(); ++i)
            out.push_back(frag.position() + i);
    }
    return out;
}

QSizeF naturalPictureSize(const QTextDocument* doc, const QTextImageFormat& format)
{
    QImage image = imageResource(const_cast<QTextDocument*>(doc), format.name());
    return image.isNull() ? QSizeF() : QSizeF(image.size()) / image.devicePixelRatio();
}

QTextCharFormat textFormatOf(QTextCharFormat format)
{
    const auto properties = format.properties();
    for (auto it = properties.begin(); it != properties.end(); ++it)
        if (it.key() >= QTextFormat::ImageName && it.key() < QTextFormat::ImageName + 0x100)
            format.clearProperty(it.key());
    for (int property : {int(QTextFormat::ObjectType), int(QTextFormat::ObjectIndex), int(QTextFormat::TextVerticalAlignment),
                         int(QTextFormat::TextToolTip)})
        format.clearProperty(property);
    return format;
}

bool pictureKnown(const QTextDocument* doc, const QTextImageFormat& format)
{
    return (format.width() > 0 && format.height() > 0) || !naturalPictureSize(doc, format).isEmpty();
}

QSizeF pictureSize(const QTextDocument* doc, const QTextImageFormat& format)
{
    QSizeF natural = naturalPictureSize(doc, format);
    qreal w = std::min(format.width(), kLargestPictureSide), h = std::min(format.height(), kLargestPictureSide);
    if (w > 0 && h > 0)
        return {w, h};
    if (natural.isEmpty())
        return {w > 0 ? w : 16, h > 0 ? h : 16};
    if (w > 0)
        return {w, w / aspectOf(natural)};
    if (h > 0)
        return {h * aspectOf(natural), h};
    // small, unless it is smaller
    qreal scale = std::min({1.0, kDefaultPictureBox.width() / natural.width(), kDefaultPictureBox.height() / natural.height()});
    return natural * scale;
}

qreal rowHeight(const QTextDocument* doc, const QTextBlock& block)
{
    auto row = pictureRow(block);
    for (int p : row)
        if (auto f = imageFormatAt(doc, p); pictureKnown(doc, f))
            return pictureSize(doc, f).height();
    return row.empty() ? 0 : pictureSize(doc, imageFormatAt(doc, row.front())).height();
}

qreal maxPictureHeight(QTextDocument* doc, int pos)
{
    auto row = pictureRow(doc->findBlock(pos));
    if (row.empty())  // (one in a line of text)
        row = {pos};
    qreal aspects = 0, gaps = row.size() > 1 ? 2 * kPictureGap * row.size() : 0;
    for (int p : row) {  // (as the pictures are, not as their sizes were rounded: the same each time)
        auto f = imageFormatAt(doc, p);
        auto natural = naturalPictureSize(doc, f);
        aspects += aspectOf(natural.isEmpty() ? pictureSize(doc, f) : natural);
    }
    return std::max<qreal>(16, (availableWidth(doc, pos) - 1 - gaps) / aspects);
}

FittedImageHandler* FittedImageHandler::install(QTextDocument* doc, QObject* owner)
{
    auto* handler = new FittedImageHandler(owner);
    doc->documentLayout()->registerHandler(QTextFormat::ImageObject, handler);
    return handler;
}

FittedImageHandler::Geometry FittedImageHandler::geometry(QTextDocument* doc, int pos, const QTextFormat& format,
                                                          qreal dpr)
{
    Geometry g;
    auto img = format.toImageFormat();
    QString latex, number;
    bool display = false;
    MathImage ink, count;
    if (parseMathResourceName(img.name(), &latex, &display)) {
        QFont font = formatFont(doc, format);
        const qreal size = QFontInfo(font).pixelSize() * 1.2;
        numberOf(doc, pos, latex, number);
        const auto m = ink = measureMath(latex, display, size, dpr);
        if (!number.isEmpty())
            count = measureMath(number, false, size, dpr);
        // Qt centres AlignMiddle objects a quarter of the x-height above the line; pad the box so that
        // the formula's own baseline lands on the text baseline.
        QFontMetricsF metrics(font);
        qreal halfX = metrics.xHeight() / 2;
        qreal over = m.ascent - m.descent - halfX;
        qreal padTop = over < 0 ? -over : 0, padBottom = over > 0 ? over : 0;
        if (img.verticalAlignment() != QTextCharFormat::AlignMiddle)
            padTop = padBottom = 0;
        g.size = QSizeF(m.width, m.ascent + m.descent + padTop + padBottom);
        g.top = padTop;
        // In a table, the cells' first lines line up on their text at the top of their row:
        // a formula reaches no higher above the line than the text does, so as not to push
        // its cell's text below the others'. What it has above that goes into the cell's
        // room at the top (the padding); only a taller formula makes its line taller. On a
        // later line (a later paragraph, after a <br>), that room would be the line above.
        // (A line that wraps is not told apart: the lines are not laid out yet.)
        auto* table = qobject_cast<QTextTable*>(doc->frameAt(pos));  // (not a cursor: it would lay out)
        auto block = doc->findBlock(pos);
        if (table && img.verticalAlignment() == QTextCharFormat::AlignMiddle &&
            table->cellAt(pos).firstPosition() == block.position() &&
            !block.text().left(pos - block.position()).contains(QChar::LineSeparator)) {
            qreal room = table->format().cellPadding() - (quick_ ? 3 : 0);  // (the phone's has more)
            qreal ascent = std::max(m.descent + halfX, m.ascent - room);
            // with no text in its paragraph to hold the line up, as high as text would be
            static const QRegularExpression text(QString("[^\\s") + QChar::ObjectReplacementCharacter + "]");
            if (!block.text().contains(text))
                ascent = std::max(ascent, metrics.ascent());
            g.size.setHeight(2 * ascent - halfX);  // as tall above the baseline as that, at AlignMiddle
            g.top = ascent - m.ascent;  // above the box when the formula is taller
        }
    } else {
        g.size = pictureSize(doc, img);
        // a row (or a picture being resized): as high as the row, and the row as a whole as
        // wide as the text at most
        auto block = doc->findBlock(pos);
        auto row = pictureRow(block);
        bool resizing = resizing_.height > 0 && resizing_.block == block.blockNumber() && (!row.empty() || resizing_.pos == pos);
        if (resizing && row.empty())  // one in a line of text
            g.size = QSizeF(resizing_.height * aspectOf(g.size), resizing_.height);
        if (row.size() > 1 || (resizing && !row.empty())) {
            qreal height = resizing ? resizing_.height : rowHeight(doc, block);
            g.gap = row.size() > 1 ? kPictureGap : 0;
            qreal widths = 0, gaps = 2 * g.gap * row.size();  // (the gaps stay as wide)
            for (int p : row)
                widths += height * aspectOf(pictureSize(doc, imageFormatAt(doc, p)));
            qreal fit = std::clamp<qreal>((availableWidth(doc, pos) - 1 - gaps) / std::max<qreal>(1, widths), 0.01, 1);
            g.size = QSizeF(height * aspectOf(g.size) * fit + 2 * g.gap, height * fit);
            return g;
        }
    }
    qreal avail = availableWidth(doc, pos);
    // (not in a table: its columns are as wide as what is in them)
    const auto own = latex.isEmpty() ? QTextBlock() : doc->findBlock(pos);
    const bool alone = own.isValid() && own.length() == 2 && doc->textWidth() > 0 && !qobject_cast<QTextTable*>(doc->frameAt(pos));
    const bool centred = alone && (own.blockFormat().alignment() & Qt::AlignHCenter);
    const qreal apart = number.isEmpty() ? 0 : 1.2 * QFontInfo(formatFont(doc, format)).pixelSize();
    if (const qreal most = alone ? avail : std::max<qreal>(16, avail - apart - count.width); g.size.width() > most) {
        g.scale = most / g.size.width();
        g.size *= g.scale;
        g.top *= g.scale;
    }
    if (!number.isEmpty()) {
        const qreal wide = g.size.width(), line = avail - 1;
        g.numbered = true;
        g.numberLeft = alone ? line - count.width : wide + apart;
        if (alone) {
            const bool beside = wide + apart + count.width <= line;
            // (in the middle of the line, or as far as the number lets it)
            g.left = !centred ? 0 : beside ? std::min((line - wide) / 2, g.numberLeft - apart - wide) : std::max(0.0, (line - wide) / 2);
            if (!beside)
                g.numberUnder = ink.descent * g.scale + count.ascent + count.descent * 0.5;
        }
        g.size.setWidth(alone ? line : wide + apart + count.width);
        // (Qt's own layout has the box's middle a quarter of the x-height over the line: as high on both sides)
        if (g.numberUnder > 0)
            g.size.setHeight(g.size.height() + 2 * (g.numberUnder + count.descent - ink.descent * g.scale)), g.top += g.numberUnder + count.descent - ink.descent * g.scale;
    }
    if (quick_ && !latex.isEmpty()) {
        auto block = own;
        if (centred && !g.numbered && avail - 1 > g.size.width()) {
            g.left = (avail - 1 - g.size.width()) / 2;
            g.size.setWidth(avail - 1);
        }
        // Qt Quick puts the middle of it in the middle of its line, not where the layout did
        // (a quarter of the x-height over what the words stand on): a little above them, more
        // with Chinese characters in the line. And it shows nothing of it that is outside its
        // size, such as what reaches into a table cell's room. So once it is laid out, its size
        // is what puts it on the line, whole. (While it is, its line is none yet.)
        auto line = block.layout() ? block.layout()->lineForTextPosition(pos - block.position()) : QTextLine();
        if (line.isValid() && img.verticalAlignment() == QTextCharFormat::AlignMiddle) {
            const qreal middle = (line.ascent() - line.descent()) / 2;  // over what the words stand on
            const qreal over = std::max(ink.ascent * g.scale, g.numbered && g.numberUnder <= 0 ? count.ascent : 0);
            const qreal under = std::max(ink.descent * g.scale, g.numbered ? g.numberUnder + count.descent : 0);
            // (in whole pixels of the screen, one more for the rounding: else it is blurred)
            g.size.setHeight((std::ceil(2 * std::max(over - middle, under + middle) * dpr) + 1) / dpr);
            g.top = std::round((middle + g.size.height() / 2 - ink.ascent * g.scale) * dpr) / dpr;
        }
    }
    return g;
}

std::optional<FittedImageHandler::OnLine> FittedImageHandler::formulaOnLine(QTextDocument* doc, int pos, const QTextFormat& format)
{
    QString latex;
    bool display = false;
    if (!parseMathResourceName(format.toImageFormat().name(), &latex, &display))
        return std::nullopt;
    const QFont font = formatFont(doc, format);
    const qreal size = QFontInfo(font).pixelSize() * 1.2;
    QString number;
    numberOf(doc, pos, latex, number);
    const auto ink = measureMath(latex, display, size, qApp->devicePixelRatio());
    const auto g = geometry(doc, pos, format, qApp->devicePixelRatio());
    const QFontMetricsF words(font);
    const auto block = doc->findBlock(pos);
    // a formula by itself has some room around it
    const qreal around = display && block.length() == 2 ? words.xHeight() * 0.7 : 0;
    qreal over = ink.ascent * g.scale, under = ink.descent * g.scale;
    if (g.numbered) {
        const auto count = measureMath(number, false, size, qApp->devicePixelRatio());
        under = std::max(under, g.numberUnder + count.descent);
        over = std::max(over, count.ascent - g.numberUnder);
    }
    // in a table a high one goes into its cell's room at the top, so that the row's first lines
    // stay beside each other
    auto* table = qobject_cast<QTextTable*>(doc->frameAt(pos));
    if (table && table->cellAt(pos).firstPosition() == block.position() &&
        !block.text().left(pos - block.position()).contains(QChar::LineSeparator))
        over -= table->format().cellPadding() - (quick_ ? 3 : 0);
    return OnLine{g.size.width(), std::max(over, words.ascent()) + around, std::max(under, words.descent()) + around};
}

QSizeF FittedImageHandler::intrinsicSize(QTextDocument* doc, int pos, const QTextFormat& format)
{
    // Qt Quick asks for a picture of this name before it lets a formula be drawn here: with
    // none it goes to fetch it, and shows the sign of a missing file until that has failed,
    // or for good. (A null picture is none missing. This is before anything is painted.)
    if (quick_)
        if (auto name = format.toImageFormat().name(); parseMathResourceName(name, nullptr, nullptr))
            doc->addResource(QTextDocument::ImageResource, QUrl(name), QImage());
    return geometry(doc, pos, format, qApp->devicePixelRatio()).size;
}

void FittedImageHandler::drawObject(QPainter* painter, const QRectF& rect, QTextDocument* doc, int pos,
                                    const QTextFormat& format)
{
    qreal dpr = painter->device() ? painter->device()->devicePixelRatioF() : qApp->devicePixelRatio();
    auto g = geometry(doc, pos, format, dpr);
    auto img = format.toImageFormat();
    painter->save();
    painter->setRenderHint(QPainter::SmoothPixmapTransform);
    QString latex;
    bool display = false;
    if (parseMathResourceName(img.name(), &latex, &display)) {
        const qreal size = QFontInfo(formatFont(doc, format)).pixelSize() * 1.2;
        QString number;
        numberOf(doc, pos, latex, number);
        dpr_ = dpr;
        if (later_ && !mathDrawn(latex, display, size, color(format), dpr) && later_(pos)) {
            painter->restore();
            return;
        }
        auto m = renderMath(latex, display, size, color(format), dpr);
        qreal top = rect.top() + g.top;
        // Qt puts it at the middle of its line: from there to what the words stand on (whole pixels)
        const auto block = doc->findBlock(pos);
        const auto line = quick_ || !block.layout() ? QTextLine() : block.layout()->lineForTextPosition(pos - block.position());
        if (line.isValid() && img.verticalAlignment() == QTextCharFormat::AlignMiddle) {
            const qreal stand = rect.top() - (line.height() - rect.height()) / 2 + line.ascent() + std::max<qreal>(0, line.leading());
            top = std::round((stand - m.ascent * g.scale) * dpr) / dpr;
        }
        const QRectF place(rect.left() + g.left, top, m.width * g.scale, (m.ascent + m.descent) * g.scale);
        painter->drawImage(place, m.image);
        if (g.numbered) {  // (in the colour of the note's formulas, whatever this one's is)
            const auto count = renderMath(number, false, size, colorSource_ ? colorSource_() : QColor(Qt::black), dpr);
            const qreal stand = top + m.ascent * g.scale + g.numberUnder;
            painter->drawImage(QRectF(std::round((rect.left() + g.numberLeft) * dpr) / dpr, std::round((stand - count.ascent) * dpr) / dpr, count.width, count.ascent + count.descent), count.image);
        }
        if (drawn_)
            drawn_(pos, painter->worldTransform().mapRect(place));
    } else {
        QImage image = imageResource(doc, img.name());
        QRectF at = rect.adjusted(g.gap, 0, -g.gap, 0);
        if (image.isNull()) {
            painter->setPen(QPen(Qt::gray, 1, Qt::DashLine));
            painter->drawRect(at.adjusted(0.5, 0.5, -0.5, -0.5));
        } else {
            painter->drawImage(at, image);
        }
    }
    painter->restore();
}

void FittedImageHandler::drawAhead(QTextDocument* doc, int pos, const QTextFormat& format)
{
    QString latex;
    bool display = false;
    if (dpr_ > 0 && parseMathResourceName(format.toImageFormat().name(), &latex, &display))
        renderMath(mathBody(latex), display, QFontInfo(formatFont(doc, format)).pixelSize() * 1.2, color(format), dpr_);
}

// (where drawObject has it, but for how Qt rounds)
std::optional<FittedImageHandler::Formula> FittedImageHandler::formulaAt(QTextDocument* doc, int pos, qreal dpr)
{
    Formula f;
    const auto format = imageFormatAt(doc, pos);
    if (!parseMathResourceName(format.name(), &f.latex, &f.display))
        return std::nullopt;
    QString number;
    numberOf(doc, pos, f.latex, number);
    const auto block = doc->findBlock(pos);
    const auto origin = doc->documentLayout()->blockBoundingRect(block).topLeft();  // (laid out)
    const auto* layout = block.layout();
    int at = pos - block.position();
    if (layout && !layout->preeditAreaText().isEmpty() && at >= layout->preeditAreaPosition())
        at += layout->preeditAreaText().size();
    const auto line = layout ? layout->lineForTextPosition(at) : QTextLine();
    if (!line.isValid())
        return std::nullopt;
    const auto g = geometry(doc, pos, format, dpr);
    f.format = format;
    f.pixelSize = QFontInfo(formatFont(doc, format)).pixelSize() * 1.2;
    f.scale = g.scale;
    const auto m = measureMath(f.latex, f.display, f.pixelSize, dpr);
    const qreal stand = origin.y() + line.y() + line.ascent() + std::max<qreal>(0, line.leading());
    const qreal top = std::round((stand - m.ascent * g.scale) * dpr) / dpr;
    const qreal left = origin.x() + std::min(line.cursorToX(at), line.cursorToX(at + 1));
    f.rect = QRectF(left + g.left, top, m.width * g.scale, (m.ascent + m.descent) * g.scale);
    if (g.numbered) {
        const auto count = measureMath(number, false, f.pixelSize, dpr);
        f.number = QRectF(left + g.numberLeft, top + m.ascent * g.scale + g.numberUnder - count.ascent, count.width, count.ascent + count.descent);
    }
    return f;
}

QRectF FittedImageHandler::pictureRect(QTextDocument* doc, int pos)
{
    QTextBlock block = doc->findBlock(pos);
    // (laid out; where the block is in the note, in a table's cell too: its layout's
    // position is the cell's)
    auto origin = doc->documentLayout()->blockBoundingRect(block).topLeft();
    auto* layout = block.layout();
    if (!layout)
        return {};
    int at = pos - block.position();
    // (while something is composed in its line, it is laid out before what follows it)
    if (!layout->preeditAreaText().isEmpty() && at >= layout->preeditAreaPosition())
        at += layout->preeditAreaText().size();
    QTextLine line = layout->lineForTextPosition(at);
    if (!line.isValid())
        return {};
    auto format = imageFormatAt(doc, pos);
    if (!isPicture(format))
        return {};
    auto g = geometry(doc, pos, format, qApp->devicePixelRatio());
    // its left: where the cursor is before it or after it, the lesser (right to left, after
    // it is its left); were they not as far apart as it is wide (text both ways around it),
    // by the way its paragraph goes
    qreal x0 = line.cursorToX(at), x1 = line.cursorToX(at + 1);
    qreal left = std::abs(std::abs(x1 - x0) - g.size.width()) < 1 ? std::min(x0, x1)
                 : block.textDirection() == Qt::RightToLeft ? x0 - g.size.width()
                                                            : x0;
    qreal x = origin.x() + left;
    qreal baseline = origin.y() + line.y() + line.ascent();  // (a picture stands on it)
    return QRectF(x + g.gap, baseline - g.size.height(), g.size.width() - 2 * g.gap, g.size.height());
}

void FittedImageHandler::setResizing(QTextDocument* doc, int pos, qreal height)
{
    resizing_.block = doc->findBlock(pos).blockNumber();
    resizing_.pos = pos;
    resizing_.height = height;
}

} // namespace on::gui
