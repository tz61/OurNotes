#pragma once

#include <QColor>
#include <QObject>
#include <QSizeF>
#include <QTextFormat>
#include <QTextObjectInterface>

#include <functional>
#include <optional>
#include <vector>

class QTextBlock;
class QTextDocument;

namespace on::gui {

// Pictures in notes (images that are no formulas). One without a size of its own is shown
// small: within kDefaultPictureBox, never larger than it is. Pictures alone on a line are a
// row: all as high as the first, a little apart (kPictureGap on each side). Whatever is wider
// than the text is made smaller, a row as a whole, so that it stays on one line.
constexpr QSizeF kDefaultPictureBox(360, 240);
constexpr qreal kPictureGap = 4;
// A side of a picture as laid out or saved, at most (a size stored that is larger is no
// picture's: from others, odd).
constexpr qreal kLargestPictureSide = 100000;
bool isPicture(const QTextFormat& format);
// The positions of a block's pictures when it has nothing else; empty otherwise.
std::vector<int> pictureRow(const QTextBlock& block);
// As large as it is (in logical pixels); empty when it cannot be read.
QSizeF naturalPictureSize(const QTextDocument* doc, const QTextImageFormat& format);
// A picture's or a formula's format as one for text after it: no object, no image. (Text
// pasted in Qt's way takes the format of what is before it, and was saved as more of them.)
QTextCharFormat textFormatOf(QTextCharFormat format);
// Whether its shape is known: it has a size of its own, or it is here to be measured (a
// picture not downloaded yet is a placeholder, of no shape of its own).
bool pictureKnown(const QTextDocument* doc, const QTextImageFormat& format);
// As large as it is shown alone: its own size, else the default; before fitting the width.
QSizeF pictureSize(const QTextDocument* doc, const QTextImageFormat& format);
// The height of a row (that of its first picture, of the first known), before fitting the width.
qreal rowHeight(const QTextDocument* doc, const QTextBlock& block);
// The highest the picture at `pos` (with the rest of its row) can be shown and still fit in
// the width of the text.
qreal maxPictureHeight(QTextDocument* doc, int pos);

// Lays out images in rich text (notes): pictures wider than the text area are
// scaled down to fit, so there is never horizontal scrolling, and "math:" images
// are rendered from their LaTeX and sit on the text baseline. A displayed formula with a number
// (core/formula_tag.h), alone in its paragraph, has the whole line: the number is at its right end,
// on the formula's own line, or under it where there is no room beside it.
class FittedImageHandler : public QObject, public QTextObjectInterface {
    Q_OBJECT
    Q_INTERFACES(QTextObjectInterface)
public:
    // Installs the handler on `doc` (re-install after replacing the document layout).
    static FittedImageHandler* install(QTextDocument* doc, QObject* owner);
    using QObject::QObject;  // (for a layout of the note's own: note_layout.h)

    // Colour for formulas, queried when laying out and painting (follows theme changes).
    void setColorSource(std::function<QColor()> source) { colorSource_ = std::move(source); }

    // Shown by Qt Quick. A formula alone on a centred line is as wide as the line then, in the
    // middle of it: Qt Quick draws what is alone on a line at its left, however it is aligned.
    void setQuick(bool quick) { quick_ = quick; }

    // Formulas not drawn yet that need not be now: asked with each one's place, true leaves its room
    // empty; drawAhead draws it for later. (Qt Quick has all of a note drawn, a long one took long.)
    void setLater(std::function<bool(int)> later) { later_ = std::move(later); }
    void drawAhead(QTextDocument* doc, int posInDocument, const QTextFormat& format);

    QSizeF intrinsicSize(QTextDocument* doc, int posInDocument, const QTextFormat& format) override;
    void drawObject(QPainter* painter, const QRectF& rect, QTextDocument* doc, int posInDocument,
                    const QTextFormat& format) override;

    // What a formula takes of its line, over and under what the words stand on: as much as a word
    // does, or as it needs; nothing for a picture. (For the note's layout: note_layout.h.)
    struct OnLine {
        qreal width = 0, ascent = 0, descent = 0;
    };
    std::optional<OnLine> formulaOnLine(QTextDocument* doc, int pos, const QTextFormat& format);

    // A formula and where it is drawn, in the document's coordinates; `scale`: how much smaller it is
    // than its image (one wider than the text).
    struct Formula {
        QString latex;  // (without its number)
        bool display = false;
        qreal pixelSize = 0, scale = 1;
        QRectF rect;
        QRectF number;  // where its number is; empty: it has none
        QTextCharFormat format;
    };
    std::optional<Formula> formulaAt(QTextDocument* doc, int pos, qreal dpr);
    // Told by each formula as it is drawn, to the pixel: its place in the note, and its rectangle on
    // what is painted on. (formulaAt has it within a pixel or two.) Null: nobody listens.
    void setDrawn(std::function<void(int, const QRectF&)> drawn) { drawn_ = std::move(drawn); }

    // Where the picture at `pos` is drawn, in the document's coordinates (no room around it).
    QRectF pictureRect(QTextDocument* doc, int pos);
    // While the picture at `pos` is being resized: it (and its row) shown that high; 0: as
    // stored again.
    void setResizing(QTextDocument* doc, int pos, qreal height);

private:
    struct Geometry {
        QSizeF size;     // laid-out size
        qreal top = 0;   // math: offset of the formula inside the box
        qreal scale = 1;
        qreal left = 0;  // math: as top
        qreal gap = 0;  // a picture in a row: room on each side
        // a formula's number: from the box's left, and how far under the formula's line its own is
        bool numbered = false;
        qreal numberLeft = 0, numberUnder = 0;
    };
    Geometry geometry(QTextDocument* doc, int posInDocument, const QTextFormat& format, qreal dpr);

    // a formula's own colour (that of the text it was typed in), else the formula colour
    QColor color(const QTextFormat& format) const
    {
        if (format.hasProperty(QTextFormat::ForegroundBrush))
            return format.brushProperty(QTextFormat::ForegroundBrush).color();
        return colorSource_ ? colorSource_() : QColor(Qt::black);
    }
    std::function<QColor()> colorSource_;
    std::function<bool(int)> later_;
    std::function<void(int, const QRectF&)> drawn_;
    bool quick_ = false;
    qreal dpr_ = 0;  // of what it was drawn on last
    struct {
        int block = -1, pos = -1;
        qreal height = 0;
    } resizing_;
};

} // namespace on::gui
