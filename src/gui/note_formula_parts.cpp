// NoteTextEdit: a formula selected in part (see note_editor.h)

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextLayout>
#include <QTextTable>

#include <algorithm>
#include <cmath>

#include "gui/math_render.h"
#include "gui/note_editor.h"
#include "gui/note_html.h"
#include "gui/note_text.h"
#include "gui/rich_text_images.h"

namespace on::gui {

namespace {

constexpr int kSlip = 4;  // (as far as a click may move)

QTextCursor signAt(QTextDocument* doc, int pos)
{
    QTextCursor c(doc);
    c.setPosition(pos);
    c.setPosition(pos + 1, QTextCursor::KeepAnchor);
    return c;
}

} // namespace

// The parts of the formula there, and where it is; none: it is no formula, or cannot be drawn
std::shared_ptr<const MathParts> NoteTextEdit::partsAt(int pos, qreal* scale, QRectF* rect) const
{
    const qreal dpr = devicePixelRatioF();
    const auto f = pos >= 0 ? images_->formulaAt(document(), pos, dpr) : std::nullopt;
    if (!f)
        return nullptr;
    if (scale)
        *scale = f->scale;
    if (rect) {
        *rect = f->rect;
        if (const auto drawn = drawnAt_.constFind(pos); drawn != drawnAt_.constEnd() && (drawn->topLeft() - f->rect.topLeft()).manhattanLength() < 5 &&
                                                        std::abs(drawn->width() - f->rect.width()) < 1)
            *rect = *drawn;
        rect->translate(-horizontalScrollBar()->value(), -verticalScrollBar()->value());
    }
    // (those looked at last: one is asked for at each move of the mouse, and each time it is drawn)
    struct Known {
        QString latex;
        bool display;
        qreal size, dpr;
        std::shared_ptr<const MathParts> parts;
    };
    static std::vector<Known> known;
    for (auto& k : known)
        if (k.latex == f->latex && k.display == f->display && k.size == f->pixelSize && k.dpr == dpr)
            return k.parts;
    auto parts = std::make_shared<MathParts>(f->latex);
    if (!parts->locate(f->display, f->pixelSize, dpr))
        parts = nullptr;
    if (known.size() >= 8)
        known.erase(known.begin());
    known.push_back({f->latex, f->display, f->pixelSize, dpr, parts});
    return parts;
}

QRectF NoteTextEdit::formulaRect(int pos) const
{
    QRectF rect;
    partsAt(pos, nullptr, &rect);
    return rect;
}

std::optional<NoteTextEdit::FormulaPoint> NoteTextEdit::formulaPoint(const QPoint& pos)
{
    const auto at = mathAt(pos);
    qreal scale = 1;
    QRectF rect;
    if (at.isNull() || !partsAt(at.selectionStart(), &scale, &rect))
        return std::nullopt;
    return FormulaPoint{at.selectionStart(), (QPointF(pos) + QPointF(0.5, 0.5) - rect.topLeft()) / scale};
}

std::vector<NoteTextEdit::FormulaPart> NoteTextEdit::formulaParts() const
{
    const auto c = textCursor();
    if (parts_.of.empty() || c.anchor() != parts_.anchor || c.position() != parts_.position || document()->revision() != parts_.revision)
        return {};
    return parts_.of;
}

void NoteTextEdit::setFormulaParts(std::vector<FormulaPart> parts)
{
    const auto before = formulaParts();
    const auto c = textCursor();
    parts_ = {std::move(parts), c.anchor(), c.position(), document()->revision()};
    if (before != parts_.of)
        viewport()->update();
}

bool NoteTextEdit::insideFormula() const
{
    if (runAtCursor())
        return true;
    const auto c = textCursor();
    return !formulaParts().empty() && c.selectionEnd() - c.selectionStart() == 1;
}

// --- the mouse -------------------------------------------------------------------------------

void NoteTextEdit::pressAtFormula(QMouseEvent* e)
{
    selecting_ = selectedFar_ = false;
    pressScroll_ = verticalScrollBar()->value();
    partsTo_.reset();
    if (e->button() != Qt::LeftButton)
        return;
    const auto parts = formulaParts();
    auto c = textCursor();
    if (e->modifiers() & Qt::ShiftModifier) {
        if (parts_.revision != document()->revision() || c.anchor() != partsAnchor_)
            partsFrom_.reset();
        return;
    }
    partsFrom_ = formulaPoint(e->position().toPoint());
    // A formula selected, or some of one, is not dragged away: what is pressed on begins a new selection
    const bool one = c.selectionEnd() - c.selectionStart() == 1 && partsFrom_ && partsFrom_->position() == c.selectionStart();
    if (!parts.empty() || one) {
        c.clearSelection();
        setTextCursor(c);
    }
}

void NoteTextEdit::pressedAtFormula(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton)
        return;
    // (a selection there already is one to drag, or a paragraph's: three clicks)
    // (Qt scrolls to show all of the line pressed on: a formula higher than the window went away
    // from under the pointer)
    if (mathPress_ == MathPress::None && (partsFrom_ || cursorRect().height() > viewport()->height()))
        verticalScrollBar()->setValue(pressScroll_);
    const bool shift = e->modifiers() & Qt::ShiftModifier;
    selecting_ = shift || !textCursor().hasSelection();
    if (shift && selecting_) {
        selectedFar_ = true;
        selectTo(e->position().toPoint());
    }
}

void NoteTextEdit::selectTo(const QPoint& pos)
{
    if (!selecting_ || mathPress_ == MathPress::Source || mathPress_ == MathPress::Preview)
        return;
    if (!selectedFar_ && (pos - pressPos_).manhattanLength() < kSlip)
        return;
    selectedFar_ = true;
    partsTo_ = formulaPoint(pos);
    // Beside the formula it began in, no word passed: in it still (a numerator at its end, the pointer
    // a little too far); and begun right beside the one it is in
    auto at = [&](int sign, const QPoint& p) -> std::optional<FormulaPoint> {
        qreal scale = 1;
        QRectF rect;
        if (!partsAt(sign, &scale, &rect))
            return std::nullopt;
        return FormulaPoint{sign, (QPointF(p) + QPointF(0.5, 0.5) - rect.topLeft()) / scale};
    };
    // (a blank is no word)
    auto beside = [&](int sign, int position) {
        const auto block = document()->findBlock(sign);
        if (position < block.position() || position >= block.position() + block.length())
            return false;
        const int from = position > sign ? sign + 1 : position, to = position > sign ? position : sign;
        return block.text().mid(from - block.position(), to - from).trimmed().isEmpty();
    };
    const auto c = textCursor();
    if (partsFrom_ && !partsTo_) {
        if (beside(partsFrom_->position(), c.position()))
            partsTo_ = at(partsFrom_->position(), pos);
    } else if (partsTo_ && !partsFrom_) {
        if (beside(partsTo_->position(), c.anchor()))
            partsFrom_ = at(partsTo_->position(), pressPos_ + QPoint(0, pressScroll_ - verticalScrollBar()->value()));
    }
    selectParts();
}

// From partsFrom_ (else the cursor's anchor) to partsTo_ (else the cursor)
void NoteTextEdit::selectParts()
{
    auto c = textCursor();
    const int from = partsFrom_ ? partsFrom_->position() : -1, to = partsTo_ ? partsTo_->position() : -1;
    if ((from < 0 && to < 0) || c.hasComplexSelection()) {  // (cells of a table)
        setFormulaParts({});
        return;
    }
    std::vector<FormulaPart> parts;
    int anchor = c.anchor(), at = c.position();
    const bool forward = from >= 0 && to >= 0 ? from <= to : from >= 0 ? at > from : anchor <= to;
    // One end in a formula: that of it which is on the way to the other end, if any
    auto end = [&](const FormulaPoint& p, bool toItsEnd) {
        const int here = p.position();
        const auto all = partsAt(here);
        const auto part = !all ? std::nullopt : toItsEnd ? all->between(p.point, std::nullopt) : all->between(std::nullopt, p.point);
        if (part && !all->whole(*part))
            parts.push_back({here, *part});
        return part.has_value() || !all;
    };
    if (from >= 0 && from == to) {
        const auto all = partsAt(from);
        const auto part = all ? all->between(partsFrom_->point, partsTo_->point) : std::nullopt;
        const bool leftwards = partsTo_->point.x() < partsFrom_->point.x();
        anchor = part && leftwards ? from + 1 : from;
        at = !part ? from : leftwards ? from : from + 1;
        if (part && !all->whole(*part))
            parts.push_back({from, *part});
    } else {
        if (from >= 0)
            anchor = end(*partsFrom_, forward) == forward ? from : from + 1;
        if (to >= 0)
            at = end(*partsTo_, !forward) == forward ? to + 1 : to;
    }
    if (anchor != c.anchor() || at != c.position()) {
        c.setPosition(anchor);
        c.setPosition(at, QTextCursor::KeepAnchor);
        const int scroll = verticalScrollBar()->value();
        setTextCursor(c);
        verticalScrollBar()->setValue(scroll);  // (as when Qt selects)
    }
    partsAnchor_ = anchor;
    // (into a table, or out of a cell of one: whole cells are selected, or all of the table)
    const auto now = textCursor();
    auto cell = [&](int pos) {
        auto* table = qobject_cast<QTextTable*>(document()->frameAt(pos));
        return std::pair(table, table ? table->cellAt(pos).firstPosition() : -1);
    };
    const bool apart = now.hasComplexSelection() || cell(now.selectionStart()) != cell(now.selectionEnd());
    parts.erase(std::remove_if(parts.begin(), parts.end(), [&](auto& one) {
        return apart || (one.at != now.selectionStart() && one.at != now.selectionEnd() - 1);
    }), parts.end());
    std::sort(parts.begin(), parts.end(), [](auto& a, auto& b) { return a.at < b.at; });
    setFormulaParts(std::move(parts));
}

// Over the note as it is drawn: Qt lays the colour of what is selected over a formula, half through,
// and one selected in part is drawn as not selected (see paintEvent).
void NoteTextEdit::drawSelectedFormulas(QPainter& p, const QHash<int, QRectF>& drawn) const
{
    const auto c = textCursor();
    if (!c.hasSelection() || c.hasComplexSelection())
        return;
    const auto group = hasFocus() ? QPalette::Active : QPalette::Inactive;
    const auto ground = palette().brush(group, QPalette::Highlight);
    const auto ink = palette().color(group, QPalette::HighlightedText);
    const qreal dpr = devicePixelRatioF();
    const auto parts = formulaParts();
    for (auto it = drawn.constBegin(); it != drawn.constEnd(); ++it) {
        const int at = it.key();
        const QRectF& place = it.value();
        const auto f = at >= c.selectionStart() && at < c.selectionEnd() ? images_->formulaAt(document(), at, dpr) : std::nullopt;
        if (!f)
            continue;
        const auto part = std::find_if(parts.begin(), parts.end(), [&](auto& one) { return one.at == at; });
        std::vector<QRectF> rects{QRectF(QPointF(), place.size() / f->scale)};
        if (part != parts.end()) {
            const auto all = partsAt(at);
            rects = all ? all->rects(part->part) : std::vector<QRectF>();
        }
        const auto image = renderMath(f->latex, f->display, f->pixelSize, ink, dpr);
        for (auto r : rects) {
            r = QRectF(place.topLeft() + r.topLeft() * f->scale, r.size() * f->scale);
            if (part != parts.end()) {
                const auto block = document()->findBlock(at);
                const auto line = block.layout()->lineForTextPosition(at - block.position());
                if (rects.size() == 1 && r.height() > place.height() - 6 && line.isValid()) {  // as high as words selected beside it
                    const qreal top = document()->documentLayout()->blockBoundingRect(block).top() + line.y() - verticalScrollBar()->value();
                    r.setTop(std::min(r.top(), top));
                    r.setBottom(std::max(r.bottom(), top + line.height()));
                }
                r.adjust(-1, -1, 1, 1);
            }
            // (on whole pixels: else its edges are half drawn. All of one: beside the text cursor)
            const qreal out = part != parts.end() ? 0 : 1 / dpr;
            r = QRectF(QPointF(std::floor(r.left() * dpr) / dpr + out, std::floor(r.top() * dpr) / dpr),
                       QPointF(std::ceil(r.right() * dpr) / dpr - out, std::ceil(r.bottom() * dpr) / dpr));
            p.save();
            p.setClipRect(r, Qt::IntersectClip);
            p.fillRect(r, ground);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            p.drawImage(place, image.image);
            p.restore();
        }
    }
}

// --- what is done with them ------------------------------------------------------------------

// Its source, the part selected in it
void NoteTextEdit::openFormulaPart()
{
    const auto parts = formulaParts();
    if (parts.empty() || isReadOnly())
        return;
    const auto one = parts.front();
    editMathInPlace(signAt(document(), one.at));
    if (const auto run = runAtCursor()) {
        const int from = run->start + (run->display ? 2 : 1);
        auto c = textCursor();
        c.setPosition(from + one.part.from);
        c.setPosition(from + one.part.to, QTextCursor::KeepAnchor);
        setTextCursor(c);
    }
}

void NoteTextEdit::removeFormulaParts()
{
    const auto parts = formulaParts();
    if (parts.empty() || isReadOnly())
        return;
    auto c = textCursor();
    const int start = c.selectionStart(), end = c.selectionEnd();
    const bool first = parts.front().at == start, last = parts.back().at == end - 1;
    auto without = [&](const FormulaPart& one) {
        auto sign = signAt(document(), one.at);
        QString latex;
        bool display = false;
        parseMathResourceName(sign.charFormat().toImageFormat().name(), &latex, &display);
        sign.insertImage(mathFormat(MathParts(latex).without(one.part), display, sign.charFormat()));
    };
    c.beginEditBlock();
    if (last && end - start > 1)
        without(parts.back());
    c.setPosition(start + (first ? 1 : 0));
    c.setPosition(std::max(c.position(), end - (last ? 1 : 0)), QTextCursor::KeepAnchor);
    c.removeSelectedText();
    if (first) {
        const int at = c.position();
        without(parts.front());
        c.setPosition(at);
    }
    c.setCharFormat(textFormatOf(c.charFormat()));  // (what is typed after a formula is text)
    c.endEditBlock();
    setTextCursor(c);
}

bool NoteTextEdit::partsKey(QKeyEvent* e)
{
    if (isReadOnly() || formulaParts().empty())
        return false;
    const bool alone = insideFormula();
    if (e->matches(QKeySequence::Cut)) {
        copy();
        removeFormulaParts();
        return true;
    }
    if (e->key() == Qt::Key_Backspace || e->key() == Qt::Key_Delete || e->matches(QKeySequence::Delete)) {
        removeFormulaParts();
        return true;
    }
    if (alone && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) {
        openFormulaPart();
        return true;
    }
    // typed: in place of the part, in the formula's source
    const bool typed = !e->text().isEmpty() && (e->text()[0].isPrint() || e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) &&
                       (!(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) || e->modifiers() & Qt::GroupSwitchModifier);
    if (typed) {
        if (alone)
            openFormulaPart();
        else
            removeFormulaParts();
    }
    return false;
}

bool NoteTextEdit::colorFormula(const QString& name)
{
    if (isReadOnly())
        return false;
    if (const auto run = runAtCursor()) {
        const int from = run->start + (run->display ? 2 : 1), to = std::max(from, run->end - (run->display ? 2 : 1));
        QTextCursor source(document());
        source.setPosition(from);
        source.setPosition(to, QTextCursor::KeepAnchor);
        const auto latex = source.selectedText();
        auto c = textCursor();
        const auto format = sourceFormat(run->display, c.charFormat());
        const auto part = c.hasSelection() ? MathParts(latex).around(c.selectionStart() - from, c.selectionEnd() - from) : std::nullopt;
        if (part) {
            const auto done = MathParts(latex).colored(*part, name);
            if (done.latex == latex)
                return true;
            c.beginEditBlock();
            c.setPosition(from);
            c.setPosition(to, QTextCursor::KeepAnchor);
            c.insertText(done.latex, format);
            c.endEditBlock();
            c.setPosition(from + done.part.from);
            c.setPosition(from + done.part.to, QTextCursor::KeepAnchor);
        } else if (!name.isEmpty()) {
            c.setPosition(std::clamp(c.position(), from, to));
            c.insertText("\\textcolor{" + name + "}{}", format);
            c.movePosition(QTextCursor::PreviousCharacter);
        }
        setTextCursor(c);
        updateMathPreview();
        return true;
    }
    auto parts = formulaParts();
    if (parts.empty())
        return false;
    auto user = textCursor();
    const int anchor = user.anchor(), at = user.position();
    Colored change{document()->availableUndoSteps(), 0, parts, {}};
    auto step = user;  // (undone, the cursor is here)
    step.beginEditBlock();
    for (auto& one : parts) {
        auto sign = signAt(document(), one.at);
        QString latex;
        bool display = false;
        parseMathResourceName(sign.charFormat().toImageFormat().name(), &latex, &display);
        const auto done = MathParts(latex).colored(one.part, name);
        const auto kept = alignedLatex(done.latex);  // (as mathFormat keeps it)
        const int moved = kept == done.latex ? 0 : int(kept.indexOf(done.latex.trimmed()) - (done.latex.size() - QStringView(done.latex).trimmed().size()));
        one.part = {done.part.from + moved, done.part.to + moved};
        if (done.latex != latex)
            sign.insertImage(mathFormat(done.latex, display, sign.charFormat()));
    }
    step.endEditBlock();
    user.setPosition(anchor);
    user.setPosition(at, QTextCursor::KeepAnchor);
    setTextCursor(user);
    partsFrom_.reset();
    change.after = document()->availableUndoSteps();
    change.are = parts;
    colored_.erase(std::remove_if(colored_.begin(), colored_.end(), [&](auto& old) { return old.after > change.before; }), colored_.end());
    if (change.after > change.before)
        colored_.push_back(std::move(change));
    setFormulaParts(std::move(parts));
    return true;
}

} // namespace on::gui
