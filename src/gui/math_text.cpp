#include "gui/math_text.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <cmath>

#include "gui/math_render.h"

namespace on::gui {

namespace {

// The $ (or $$) that closes a formula opened before `from`; -1: none.
qsizetype closing(const QString& s, qsizetype from, bool display)
{
    for (qsizetype i = from; i < s.size(); ++i) {
        if (s[i] == '\\') {
            ++i;
            continue;
        }
        if (!display && s[i] == '\n')
            return -1;  // (an inline formula is on one line)
        if (s[i] != '$')
            continue;
        if (display) {
            if (i + 1 < s.size() && s[i + 1] == '$')
                return i;
            continue;
        }
        bool digit = i + 1 < s.size() && s[i + 1] >= '0' && s[i + 1] <= '9';
        return i > from && !s[i - 1].isSpace() && !digit ? i : -1;
    }
    return -1;
}

struct Piece {  // a word with the spaces after it, or a formula
    QString text;
    MathImage image;
    bool formula = false;
    qreal width = 0;  // without the spaces at its end
    qreal advance = 0;
};

} // namespace

std::vector<MathTextRun> mathTextRuns(const QString& source)
{
    auto s = plainLineBreaks(source);
    std::vector<MathTextRun> runs;
    QString text;
    auto flush = [&] {
        if (!text.isEmpty())
            runs.push_back({MathTextRun::Text, text});
        text.clear();
    };
    for (qsizetype i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size() && s[i + 1] == '$') {
            text += '$';
            ++i;
            continue;
        }
        if (s[i] == '$') {
            bool display = i + 1 < s.size() && s[i + 1] == '$';
            qsizetype from = i + (display ? 2 : 1);
            if (display || (from < s.size() && !s[from].isSpace()))
                if (auto end = closing(s, from, display); end > from) {
                    auto latex = s.mid(from, end - from).trimmed();
                    if (!latex.isEmpty()) {
                        flush();
                        runs.push_back({display ? MathTextRun::Display : MathTextRun::Inline, latex});
                        i = end + (display ? 1 : 0);
                        continue;
                    }
                }
            if (display) {  // (not one $ of a $$ alone)
                text += "$$";
                ++i;
                continue;
            }
        }
        text += s[i];
    }
    flush();
    return runs;
}

QString asMathText(const std::vector<MathTextRun>& runs)
{
    const QChar joiner(0x2060);  // (seen nowhere: parts a $ from a digit after it, or a \\ before)
    QString out;
    bool formula = false;
    for (auto& run : runs) {
        const auto latex = run.text.trimmed();
        if (run.kind != MathTextRun::Text && !latex.isEmpty() && !latex.contains('$')) {
            if (out.endsWith('\\') || formula)
                out += joiner;
            out += '$' + latex + '$';
            formula = true;
            continue;
        }
        if (formula && !run.text.isEmpty() && run.text[0].isDigit())
            out += joiner;
        out += QString(run.text).replace('$', "\\$");
        formula = formula && run.text.isEmpty();
    }
    return out;
}

void drawMathLine(QPainter* p, const QRectF& box, const QString& text, const QFont& font, const QColor& color, qreal dpr)
{
    const QFontMetricsF fm(font);
    const QString more(QChar(0x2026));
    struct Part {
        QString words;
        MathImage image;
        bool formula = false;
        qreal width = 0;
    };
    std::vector<Part> parts;
    qreal all = 0;
    for (auto& run : mathTextRuns(text)) {
        Part part;
        part.words = run.text;
        if (run.kind != MathTextRun::Text) {
            part.image = renderMath(run.text, false, QFontInfo(font).pixelSize() * 1.2, color, dpr);
            if (part.formula = part.image.ok; part.formula) {
                auto& m = part.image;
                // (its baseline on that of the words, both halves within the box)
                const qreal over = std::max(m.ascent / std::max<qreal>(1, (box.height() + fm.ascent() - fm.descent()) / 2),
                                            m.descent / std::max<qreal>(1, (box.height() - fm.ascent() + fm.descent()) / 2));
                const qreal by = over > 1 ? 1 / over : 1;
                m.width *= by;
                m.ascent *= by;
                m.descent *= by;
                part.width = m.width;
            }
        }
        if (!part.formula)
            part.width = fm.horizontalAdvance(part.words);
        all += part.width;
        parts.push_back(std::move(part));
    }
    p->save();
    p->setRenderHint(QPainter::SmoothPixmapTransform);
    p->setFont(font);
    p->setPen(color);
    const qreal base = box.center().y() + (fm.ascent() - fm.descent()) / 2, end = box.right();
    const qreal room = all <= box.width() + 0.5 ? end + 1 : end - fm.horizontalAdvance(more);
    qreal x = box.left();
    auto snap = [&](qreal v) { return std::round(v * dpr) / dpr; };
    for (auto& part : parts) {
        const bool fits = x + part.width <= room;
        if (part.formula && fits) {
            auto& m = part.image;
            p->drawImage(QRectF(snap(x), snap(base - m.ascent), m.width, m.ascent + m.descent), m.image);
        } else {
            // (what does not fit is cut so that the sign for it does)
            p->drawText(QPointF(x, base), fits ? part.words : part.formula ? more : fm.elidedText(part.words + QString(12, 'M'), Qt::ElideRight, std::max<qreal>(0, end - x)));
        }
        if (!fits)
            break;
        x += part.width;
    }
    p->restore();
}

qreal drawMathText(QPainter* p, const QRectF& box, const QString& text, const QFont& font, const QColor& color, qreal dpr)
{
    QFontMetricsF fm(font);
    qreal y = box.top();
    std::vector<Piece> line;
    qreal x = 0;  // the line's width so far
    auto finish = [&] {
        qreal ascent = fm.ascent(), descent = fm.descent();
        for (auto& piece : line)
            if (piece.formula) {
                ascent = std::max(ascent, piece.image.ascent);
                descent = std::max(descent, piece.image.descent);
            }
        if (p) {
            qreal at = box.left();
            for (auto& piece : line) {
                if (piece.formula) {
                    auto& m = piece.image;
                    // on whole device pixels, or it is blurred
                    auto snap = [&](qreal v) { return std::round(v * dpr) / dpr; };
                    p->drawImage(QRectF(snap(at), snap(y + ascent - m.ascent), m.width, m.ascent + m.descent), m.image);
                } else {
                    p->drawText(QPointF(at, y + ascent), piece.text);
                }
                at += piece.advance;
            }
        }
        y += ascent + descent + std::max<qreal>(0, fm.leading());
        line.clear();
        x = 0;
    };
    auto add = [&](Piece piece) {
        if (!line.empty() && x + piece.width > box.width())
            finish();
        x += piece.advance;
        line.push_back(std::move(piece));
    };
    auto measured = [&](const QString& word) {
        Piece piece;
        piece.text = word;
        piece.advance = fm.horizontalAdvance(word);
        auto end = word.size();
        while (end > 0 && word[end - 1].isSpace())
            --end;
        piece.width = fm.horizontalAdvance(word.left(end));
        return piece;
    };
    auto addWord = [&](const QString& word) {
        auto piece = measured(word);
        if (piece.width <= box.width() || box.width() <= 1)
            return add(std::move(piece));
        QTextBoundaryFinder letters(QTextBoundaryFinder::Grapheme, word);  // longer than a line: broken
        QString part;
        for (qsizetype from = 0; from < word.size();) {
            auto to = letters.toNextBoundary();
            if (to <= from)
                to = word.size();
            auto letter = word.mid(from, to - from);
            if (!part.isEmpty() && !letter.trimmed().isEmpty() && fm.horizontalAdvance(part + letter) > box.width()) {
                add(measured(part));
                part.clear();
            }
            part += letter;
            from = to;
        }
        add(measured(part));
    };
    if (p) {
        p->setFont(font);
        p->setPen(color);
    }
    bool afterDisplay = false;  // (the line break after a display formula is its own)
    for (auto& run : mathTextRuns(text)) {
        auto shown = run.text;
        if (run.kind != MathTextRun::Text) {
            bool display = run.kind == MathTextRun::Display;
            auto m = renderMath(run.text, display, font.pixelSize() * 1.2, color, dpr);
            if (m.ok) {
                if (m.width > box.width() && box.width() > 1) {  // as wide as the box at most
                    qreal by = box.width() / m.width;
                    m.width *= by;
                    m.ascent *= by;
                    m.descent *= by;
                }
                if (display && !line.empty())
                    finish();
                Piece piece;
                piece.formula = true;
                piece.width = piece.advance = m.width;
                piece.image = std::move(m);
                add(std::move(piece));
                if (display)
                    finish();
                afterDisplay = display;
                continue;
            }
            shown = display ? "$$" + run.text + "$$" : "$" + run.text + "$";
        }
        if (afterDisplay && shown.startsWith('\n'))
            shown.remove(0, 1);
        afterDisplay = false;
        auto lines = shown.split('\n');
        for (qsizetype i = 0; i < lines.size(); ++i) {
            if (i > 0)
                finish();
            QTextBoundaryFinder words(QTextBoundaryFinder::Line, lines[i]);
            for (qsizetype from = 0; from < lines[i].size();) {
                auto to = words.toNextBoundary();
                if (to < 0)
                    to = lines[i].size();
                if (to > from)
                    addWord(lines[i].mid(from, to - from));
                from = std::max(to, from + 1);
            }
        }
    }
    if (!line.empty())
        finish();
    return y - box.top();
}

qreal drawBoxText(QPainter* p, const QRectF& box, const QString& text, const QFont& font, const QColor& color, qreal dpr)
{
    if (text.contains('$'))
        return drawMathText(p, box, text, font, color, dpr);
    constexpr int flags = Qt::TextWordWrap | Qt::TextWrapAnywhere | Qt::AlignLeft | Qt::AlignTop | Qt::TextDontClip;
    if (p) {
        p->setFont(font);
        p->setPen(color);
        p->drawText(box, flags, text);
    }
    return text.isEmpty() ? 0 : QFontMetricsF(font).boundingRect(QRectF(0, 0, box.width(), 1e6), flags, text).height();
}

qreal boxTextHeight(const QString& text, QFont font, qreal fontSize, qreal width)
{
    constexpr int finer = 4;  // (laid out larger, for widths finer than a pixel)
    font.setPixelSize(std::max(4, int(fontSize * finer)));
    return drawBoxText(nullptr, QRectF(0, 0, width * finer, 1e6), text, font, Qt::black, 1) / finer;
}

const std::vector<double>& boxTextSizes()
{
    static const std::vector<double> sizes{6, 7, 8, 9, 10, 11, 12, 14, 16, 18, 20, 24, 30, 36, 48, 72};
    return sizes;
}

QRectF boxForTextSize(const QString& text, const QFont& font, const QRectF& box, qreal from, qreal to, const QRectF& room)
{
    const qreal by = from > 0 ? to / from : 1;
    const qreal width = std::min(box.width() * by, room.width());
    QRectF r(box.topLeft(), QSizeF(width, std::max(box.height() * by, boxTextHeight(text, font, to, width))));
    r.moveLeft(std::max(room.left(), std::min(r.left(), room.right() - r.width())));
    r.moveTop(std::max(room.top(), std::min(r.top(), room.bottom() - r.height())));
    return r;
}

} // namespace on::gui
