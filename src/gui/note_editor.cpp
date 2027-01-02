#include "gui/note_editor.h"

#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QPointer>
#include <QScrollBar>
#include <QStyle>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QLabel>
#include <QFontInfo>
#include <QFontDatabase>
#include <QWidgetAction>
#include <QFileDialog>
#include <QDesktopServices>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QInputDialog>
#include <QKeyEvent>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QMessageBox>
#include <QListWidget>
#include <QMimeData>
#include <QMouseEvent>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>
#include <QToolBar>
#include <QTimer>
#include <QToolButton>
#include <QHelpEvent>
#include <QToolTip>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <functional>
#include <optional>
#include <utility>

#include "core/formula_tag.h"
#include "core/hash.h"
#include "core/links.h"
#include "core/schema.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/even_lines.h"
#include "gui/icons.h"
#include "gui/math_colors.h"
#include "gui/math_dialog.h"
#include "gui/math_render.h"
#include "gui/note_html.h"
#include "gui/note_layout.h"
#include "gui/note_numbers.h"
#include "gui/note_outline.h"
#include "gui/note_place.h"
#include "gui/glyphs.h"
#include "gui/note_text.h"
#include "gui/search_field.h"
#include "gui/rich_text_images.h"
#include "gui/theme.h"
#include "gui/wrap_toolbar.h"

namespace on::gui {

// --- NoteTextEdit -----------------------------------------------------------------------

NoteTextEdit::NoteTextEdit(QWidget* parent) : QTextEdit(parent)
{
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setLineWrapMode(QTextEdit::WidgetWidth);
    setFrameShape(QFrame::NoFrame);
    setBackgroundRole(QPalette::Base);  // (beside the lines, too)
    setAutoFillBackground(true);
    auto* doc = new QTextDocument(this);
    images_ = FittedImageHandler::install(doc, this);
    useNoteLayout(doc, images_);
    setDocument(doc);
    doc->setIndentWidth(noteListIndent(font()));
    images_->setColorSource([this] { return formulaColor(palette().color(QPalette::Text)); });
    preview_ = new QLabel(viewport());
    preview_->setStyleSheet("QLabel { background: palette(base); border: 1px solid palette(mid); "
                            "border-radius: 4px; padding: 6px; }");
    preview_->setAttribute(Qt::WA_TransparentForMouseEvents);
    preview_->hide();
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (editingMath_ && !committing_ && !placingPreview_)
            updateMathPreview(false);
    });
    connect(this, &QTextEdit::cursorPositionChanged, this, &NoteTextEdit::cursorMoved);
    // at the end of a link (a reference pasted, say), what is typed is not more of it
    connect(this, &QTextEdit::cursorPositionChanged, this, [this] {
        auto c = textCursor();
        if (c.hasSelection() || c.atBlockStart() || !c.charFormat().isAnchor())
            return;
        if (!c.atBlockEnd()) {
            QTextCursor next(c);
            next.movePosition(QTextCursor::NextCharacter);
            if (next.charFormat().anchorHref() == c.charFormat().anchorHref())
                return;  // (inside it)
        }
        setCurrentCharFormat(withoutLink(c.charFormat()));
    });
    // the paragraph of a formula being typed made a list's, a table put after it: a formula done is
    // then not the note as it was and the formula (finishMathSession), or that would be gone
    connect(doc, &QTextDocument::contentsChange, this, [this](int from, int, int added) {
        const int steps = document()->availableUndoSteps();
        undoing_ = steps < std::exchange(steps_, steps) && !committing_;
        if (committing_ || session_.undoSteps < 0 || composingMath_)
            return;
        const auto runs = mathRuns();
        if (runs.size() == 1 && (from < runs.front().start || from + added > runs.front().end))
            session_.undoSteps = -1;
    });
    tablesTimer_.setSingleShot(true);
    connect(&tablesTimer_, &QTimer::timeout, this, &NoteTextEdit::fitTables);
    connect(doc, &QTextDocument::contentsChanged, &tablesTimer_, qOverload<>(&QTimer::start));
    connect(doc, &QTextDocument::contentsChanged, this, &NoteTextEdit::countAgain);
    markedTimer_.setSingleShot(true);
    connect(&markedTimer_, &QTimer::timeout, this, [this] {
        marked_ = -1;
        viewport()->update();
    });
    setUpPictures();
    if (auto* ctx = AppContext::tryGet())
        connect(ctx, &AppContext::appearanceChanged, this, [this] { viewport()->update(); });
}

// With the step before, so that one undo takes back both. (An undone note is as it was, its numbers
// too; a step here would forget what can be redone.)
void NoteTextEdit::countAgain()
{
    if (counting_ || internal_ || committing_ || isReadOnly() || document()->isRedoAvailable())
        return;
    counting_ = true;
    QTextCursor step;
    if (countFormulas(document(), [&] {
            step = QTextCursor(document());
            step.joinPreviousEditBlock();
            return step;
        }))
        step.endEditBlock();
    counting_ = false;
}

void NoteTextEdit::finishLine(bool leaving)
{
    if (written_.isNull() || counting_ || (!leaving && textCursor().block() == written_.block()))
        return;
    const auto block = std::exchange(written_, QTextCursor()).block();
    if (isReadOnly() || undoing_ || document()->isRedoAvailable() || !isAloneInline(block))
        return;
    counting_ = true;
    QTextCursor step(block);
    step.beginEditBlock();
    displayIfAlone(step, block);
    countFormulas(document(), [&] { return step; });
    step.endEditBlock();
    counting_ = false;
}

void NoteTextEdit::numberFormula(int at, bool on)
{
    if (isReadOnly())
        return;
    QTextCursor formula(document());
    formula.setPosition(at);
    at = committed(formula).position();
    QTextCursor step(document());  // (undone, one is at it: not where the text cursor was left)
    step.setPosition(at);
    step.beginEditBlock();
    setFormulaNumbered(step, at, on);
    step.endEditBlock();
}

void NoteTextEdit::numberFormulas(bool on)
{
    if (isReadOnly())
        return;
    commitMathEdits(true);
    auto step = seenCursor();
    step.beginEditBlock();
    setFormulasNumbered(step, on);
    step.endEditBlock();
}

void NoteTextEdit::cursorMoved()
{
    if (committing_)
        return;
    if (mathPress_ == MathPress::Source)
        keepInSource();
    if (mathPress_ != MathPress::None)
        return;  // (when the button is let go: releaseAtMath)
    if (textCursor().block().blockFormat().hasProperty(kHeadingMarkersProperty))
        revealed_ = QTextCursor(textCursor().block());  // (back in it after an undo, say)
    else if (!revealed_.isNull())
        finishHeading();
    // An undo that put the cursor outside the source it brought back: not rendered, which was
    // a step more to undo each time, and no going back past it.
    if (std::exchange(undoing_, false)) {
        editingMath_ = runAtCursor().has_value();
        updateMathPreview();
        return;
    }
    // only leaving a formula renders it, so undo can bring back the source text
    if (editingMath_)
        commitMathEdits(false);
    editingMath_ = runAtCursor().has_value();
    updateMathPreview();
    if (!QGuiApplication::mouseButtons())  // (nothing moves under one that is down: mouseReleaseEvent)
        finishLine();
}

void NoteTextEdit::changeEvent(QEvent* e)
{
    QTextEdit::changeEvent(e);
    if (e->type() == QEvent::FontChange) {  // (with the text's size)
        document()->setIndentWidth(noteListIndent(font()));
        centre();
    }
    if (e->type() == QEvent::PaletteChange) {
        adaptColors();
        viewport()->update();
    }
    if (e->type() == QEvent::ReadOnlyChange)
        updateCaret();
}

// A note's selection, copied or dragged, for another note: exactly as it was (Qt's HTML).
// Other programs get text and Zotero's HTML, with formulas as LaTeX.
static const QString kNoteFragmentMime = "application/x-ournotes-note-fragment";

namespace {
// What is done while it lives: one step to undo (back to where the cursor was), or part of
// the one before (join: a line just made for it).
struct UndoStep {  // (undone, the cursor is where it was at its start: not at the note's)
    explicit UndoStep(QTextEdit* edit, bool join = false) : edit(edit), cursor(edit->textCursor())
    {
        join ? cursor.joinPreviousEditBlock() : cursor.beginEditBlock();
    }
    ~UndoStep()
    {
        cursor.endEditBlock();
        edit->ensureCursorVisible();  // (laid out only now)
    }
    QTextEdit* edit;
    QTextCursor cursor;
};

// Lines pasted into a caption after its first: paragraphs, their text no caption's (one
// caption under the pictures, as Enter in it makes).
struct CaptionKept {
    explicit CaptionKept(QTextEdit* edit) : edit(edit)
    {
        // (where it lands: a selection's start, whichever way it was made)
        auto block = edit->document()->findBlock(edit->textCursor().selectionStart());
        if (block.blockFormat().hasProperty(kCaptionProperty))
            caption = block.position();
    }
    ~CaptionKept()
    {
        if (caption < 0)
            return;
        auto* doc = edit->document();
        int end = edit->textCursor().position();
        for (auto b = doc->findBlock(caption).next(); b.isValid() && b.position() <= end; b = b.next())
            setCaption(b, false);
    }
    QTextEdit* edit;
    int caption = -1;
};

} // namespace

static QString stripDelimiters(QString text, bool display)
{
    QString delim = display ? "$$" : "$";
    if (text.startsWith(delim) && text.endsWith(delim) && text.size() >= 2 * delim.size())
        return text.mid(delim.size(), text.size() - 2 * delim.size()).trimmed();
    while (text.startsWith('$'))
        text.remove(0, 1);
    while (text.endsWith('$') && !text.endsWith("\\$"))
        text.chop(1);
    return text.trimmed();
}

// Format for text around a formula: the text before it, without formula properties.
QTextCharFormat NoteTextEdit::outerFormat(const QTextBlock& block, int formulaPosInBlock) const
{
    QTextCharFormat f;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        auto frag = it.fragment();
        int pos = frag.position() - block.position();
        if (pos >= formulaPosInBlock)
            break;
        auto cf = frag.charFormat();
        if (!cf.isImageFormat() && !cf.hasProperty(kMathSourceProperty))
            f = cf;
    }
    f.clearProperty(QTextFormat::ObjectIndex);
    return f;
}

// --- formulas being edited in place -------------------------------------------------------
//
// A formula under edit is its LaTeX source between $…$ (or $$…$$), marked with the
// kMathSourceProperty char format property. Moving the cursor out renders it again.

QTextCharFormat NoteTextEdit::sourceFormat(bool display, QTextCharFormat base) const
{
    if (base.isImageFormat() || base.hasProperty(kMathSourceProperty)) {
        QTextCharFormat plain;  // a formula opened for editing keeps its colour
        copyTextColor(base, plain);
        base = plain;
    }
    base.setFontFamilies(codeFamilies());
    base.clearBackground();  // (its ground is painted: NoteMark::FormulaSource)
    base.setProperty(kMathSourceProperty, display ? 2 : 1);
    return base;
}

std::vector<NoteTextEdit::MathRun> NoteTextEdit::mathRuns(const QTextBlock& block) const
{
    std::vector<MathRun> runs;
    for (auto it = block.begin(); !it.atEnd(); ++it) {
        auto frag = it.fragment();
        int kind = frag.charFormat().property(kMathSourceProperty).toInt();
        if (!kind)
            continue;
        if (!runs.empty() && runs.back().end == frag.position() && runs.back().display == (kind == 2))
            runs.back().end = frag.position() + frag.length();
        else
            runs.push_back({frag.position(), frag.position() + frag.length(), kind == 2});
    }
    return runs;
}

std::vector<NoteTextEdit::MathRun> NoteTextEdit::mathRuns() const
{
    std::vector<MathRun> runs;
    for (auto block = document()->begin(); block.isValid(); block = block.next()) {
        auto inBlock = mathRuns(block);
        runs.insert(runs.end(), inBlock.begin(), inBlock.end());
    }
    return runs;
}

std::optional<NoteTextEdit::MathRun> NoteTextEdit::runAtCursor() const
{
    // (a run is within a block, the separator between two being none of it: the cursor's
    // block is enough, and not the whole note at each key and each move of the cursor)
    auto cursor = textCursor();
    int p = cursor.position();
    for (auto& r : mathRuns(cursor.block()))
        if (p > r.start && p < r.end)
            return r;
    return std::nullopt;
}

void NoteTextEdit::startMathEdit(QTextCursor cursor, const QString& latex, bool display, const QString& original)
{
    if (isReadOnly())
        return;
    cursor = committed(cursor);  // one formula at a time
    pairTyped_ = false;
    if (document()->isUndoRedoEnabled())
        session_ = {document()->availableUndoSteps(), cursor.selectionStart(),
                    cursor.selectionEnd() - cursor.selectionStart(), display, original};
    auto format = sourceFormat(display, cursor.charFormat());
    QString delim = display ? "$$" : "$";
    committing_ = true;  // don't render the new formula while it is being created
    cursor.beginEditBlock();
    cursor.removeSelectedText();
    if (display) {
        // a display formula gets its own centred paragraph
        if (cursor.positionInBlock() > 0)
            cursor.insertBlock();
        QTextBlockFormat centred = cursor.blockFormat();
        centred.setAlignment(Qt::AlignHCenter);
        cursor.setBlockFormat(centred);
    }
    int start = cursor.position();
    // its lines as lines of one paragraph (a \n would start another, and a formula being
    // edited is within one); written back as \n (plainLineBreaks)
    QString shown = QString(latex).replace(QChar('\n'), QChar(QChar::LineSeparator));
    cursor.insertText(delim + shown + delim, format);
    // at its end, before its number
    int end = int(shown.size());
    if (const int tag = display && readFormulaTag(ss(latex)).tagged ? int(shown.lastIndexOf("\\tag")) : -1; tag >= 0)
        for (end = tag; end > 0 && shown[end - 1].isSpace();)
            --end;
    cursor.setPosition(start + delim.size() + end);
    cursor.endEditBlock();
    setTextCursor(cursor);
    committing_ = false;
    editingMath_ = true;
    updateMathPreview();
}

// The cursor put between the signs of a formula left empty ($$|$$, or $|$ in a line): it
// opens again, to be typed into. Only when the user puts it there (a click, the arrow
// keys), not when an undo does, or undoing past it would open it again at once.
bool NoteTextEdit::reopenEmptyMath()
{
    auto cursor = textCursor();
    if (isReadOnly() || internal_ || committing_ || cursor.hasSelection() || runAtCursor())
        return false;
    auto block = cursor.block();
    QString text = block.text();
    int at = cursor.positionInBlock();
    int left = 0, right = 0;
    while (at - left > 0 && text[at - left - 1] == '$')
        ++left;
    while (at + right < text.size() && text[at + right] == '$')
        ++right;
    if (left != right || (left != 1 && left != 2) || (at - left > 0 && text[at - left - 1] == '\\'))
        return false;  // (\$ is a dollar sign)
    QTextCursor signs(document());
    signs.setPosition(block.position() + at - left);
    signs.setPosition(block.position() + at + right, QTextCursor::KeepAnchor);
    for (auto it = block.begin(); !it.atEnd(); ++it) {  // text, not a formula's source already
        auto frag = it.fragment();
        if (frag.position() < signs.selectionEnd() && frag.position() + frag.length() > signs.selectionStart() &&
            (frag.charFormat().hasProperty(kMathSourceProperty) || frag.charFormat().isImageFormat()))
            return false;
    }
    bool display = left == 2;
    signs = committed(signs);
    pairTyped_ = false;
    if (document()->isUndoRedoEnabled())
        session_ = {document()->availableUndoSteps(), signs.selectionStart(), 2 * left, display, QString()};
    committing_ = true;
    signs.setCharFormat(sourceFormat(display, signs.charFormat()));
    committing_ = false;
    editingMath_ = true;
    updateMathPreview();
    return true;
}

void NoteTextEdit::insertMath(bool display)
{
    if (runAtCursor())
        return;
    commitMathEdits(true);    // (one formula at a time: done before a line is made for this one)
    if (auto c = textCursor(); c.selectedText().contains(QChar::ObjectReplacementCharacter)) {
        c.clearSelection();  // (pictures or formulas selected are no formula's LaTeX: kept, not replaced)
        setTextCursor(c);
    }
    bool made = caretForText();  // (at pictures: on a line of its own, as text)
    auto cursor = textCursor();
    startMathEdit(cursor, cursor.selectedText().replace(QChar::ParagraphSeparator, ' ').trimmed(), display);
    if (session_.undoSteps >= 0)
        session_.joinLine = made;  // (the line and the formula: one step to undo)
}

bool NoteTextEdit::nextAlignedLine()
{
    const auto run = isReadOnly() ? std::nullopt : runAtCursor();
    if (!run)
        return false;
    const int signs = run->display ? 2 : 1, from = run->start + signs, to = run->end - signs;
    QTextCursor source(document());
    source.setPosition(from);
    source.setPosition(std::max(from, to), QTextCursor::KeepAnchor);
    auto cursor = textCursor();
    cursor.setPosition(std::clamp(cursor.position(), from, std::max(from, to)));
    const auto line = alignedLine(source.selectedText(), cursor.position() - from);
    cursor.beginEditBlock();
    const auto format = sourceFormat(run->display, cursor.charFormat());
    cursor.insertText(line.text, format);
    if (line.mark >= 0) {
        QTextCursor mark(document());
        mark.setPosition(from + line.mark);
        mark.insertText("&", format);
    }
    cursor.endEditBlock();
    setTextCursor(cursor);
    updateMathPreview();
    return true;
}

void NoteTextEdit::editMathInPlace(QTextCursor selection)
{
    QString latex;
    bool display = false;
    if (selection.isNull() || isReadOnly() ||
        !parseMathResourceName(selection.charFormat().toImageFormat().name(), &latex, &display))
        return;
    startMathEdit(selection, latex, display, latex);
}

QTextCursor NoteTextEdit::committed(QTextCursor c)
{
    const auto runs = mathRuns();
    const int anchor = c.anchor(), at = c.position(), length = document()->characterCount();
    commitMathEdits(true);
    if (runs.size() == 1) {
        const int now = document()->characterCount();
        auto moved = [&](int p) { return std::clamp(p <= runs.front().start ? p : p + now - length, 0, now - 1); };
        c.setPosition(moved(anchor));
        c.setPosition(moved(at), QTextCursor::KeepAnchor);
    }
    return c;
}

void NoteTextEdit::commitMathEdits(bool all)
{
    if (committing_)
        return;
    auto runs = mathRuns();
    if (runs.empty()) {
        session_.undoSteps = -1;
        return;
    }
    committing_ = true;
    if (runs.size() == 1 && session_.undoSteps >= 0) {
        auto run = runs.front();
        int p = textCursor().position();
        int fromEnd = document()->characterCount() - p;  // the text after the formula does not change
        if (all || !(p > run.start && p < run.end)) {
            QTextCursor c(document());
            c.setPosition(run.start);
            c.setPosition(run.end, QTextCursor::KeepAnchor);
            QTextCursor after;
            if (finishMathSession(stripDelimiters(c.selectedText(), run.display), &after)) {
                // keep the cursor where the user put it
                QTextCursor user(document());
                if (p <= run.start)
                    user.setPosition(p);
                else if (p >= run.end)
                    user.setPosition(std::clamp(document()->characterCount() - fromEnd, 0, document()->characterCount() - 1));
                if (p > run.start && (p < run.end || user.position() == after.position()))
                    user = after;
                setTextCursor(user);
                committing_ = false;
                if (all)
                    editingMath_ = false;
                countAgain();
                updateMathPreview();
                return;
            }
        }
    }
    auto user = textCursor();
    int p = user.position();
    bool after = false;  // the user's cursor ends up right after a rendered formula
    QTextCharFormat textFormat;
    for (auto it = runs.rbegin(); it != runs.rend(); ++it) {
        if (!all && p > it->start && p < it->end)
            continue;  // still being edited
        QTextCursor c(document());
        c.setPosition(it->start);
        c.setPosition(it->end, QTextCursor::KeepAnchor);
        QString latex = stripDelimiters(c.selectedText(), it->display);
        c.beginEditBlock();
        if (latex.isEmpty())  // its signs stay, as text (see finishMathSession)
            c.insertText(it->display ? "$$$$" : "$$", outerFormat(c.block(), c.selectionStart() - c.block().position()));
        else
            c.insertImage(mathFormat(latex, it->display, c.charFormat()));
        c.endEditBlock();
        if (p == it->end && !latex.isEmpty()) {
            after = true;
            textFormat = outerFormat(c.block(), c.positionInBlock() - 1);
        }
    }
    if (after) {
        user = textCursor();
        user.setCharFormat(textFormat);
        setTextCursor(user);
    }
    committing_ = false;
    if (all)
        editingMath_ = false;
    countAgain();
    updateMathPreview();
}

// Renders the formula of the session as one undoable edit: back to the document as it
// was when the formula was opened, then the whole change at once. `after` gets a
// cursor right after the formula. False when the history no longer allows it (the
// session's steps were undone, or the history was cleared).
bool NoteTextEdit::finishMathSession(const QString& latex, QTextCursor* after)
{
    auto* doc = document();
    auto session = session_;
    session_.undoSteps = -1;
    // availableUndoSteps() counts commands; undo() takes back a whole edit block
    int target = session.undoSteps;
    if (target < 0 || doc->availableUndoSteps() <= target || !doc->isUndoRedoEnabled())
        return false;
    while (doc->availableUndoSteps() > target) {
        int before = doc->availableUndoSteps();
        doc->undo();
        if (doc->availableUndoSteps() >= before)
            break;
    }
    if (doc->availableUndoSteps() != target) {  // a block reached back past the session: leave it
        while (doc->isRedoAvailable())
            doc->redo();
        return false;
    }
    doc->clearUndoRedoStacks(QTextDocument::RedoStack);
    QTextCursor c(doc);
    c.setPosition(session.start);
    if (!session.original.isEmpty() && latex == session.original) {
        c.setPosition(session.start + session.length);  // opened and closed unchanged: no step at all
        *after = c;
        return true;
    }
    c.setPosition(session.start + session.length, QTextCursor::KeepAnchor);
    // Left empty, its signs stay as text ($$$$, or $$ in a line), to type the formula into
    // later: the cursor put between them opens it again (reopenEmptyMath).
    QString signs = session.display ? "$$$$" : "$$";
    if (latex.isEmpty() && c.selectedText() == signs) {
        c.setPosition(session.start + session.length);  // as they were: no step
        *after = c;
        return true;
    }
    if (session.joinLine)
        c.joinPreviousEditBlock();  // (the line made for it at pictures: one step with it)
    else
        c.beginEditBlock();
    auto textFormat = outerFormat(c.block(), c.selectionStart() - c.block().position());
    auto colour = c.charFormat();  // the formula's, or that of the signs it was typed with
    c.removeSelectedText();
    if (latex.isEmpty()) {
        c.insertText(signs, textFormat);
    } else {
        if (session.display) {
            if (c.positionInBlock() > 0)
                c.insertBlock();
            QTextBlockFormat centred = c.blockFormat();
            centred.setAlignment(Qt::AlignHCenter);
            c.setBlockFormat(centred);
        }
        c.insertImage(mathFormat(session.original.isEmpty() ? asNewFormula(latex, session.display) : latex, session.display, colour));
        if (session.original.isEmpty() && !session.display) {
            written_ = c;
            written_.setPosition(c.position() - 1);
        }
        c.setCharFormat(outerFormat(c.block(), c.positionInBlock() - 1));
    }
    c.endEditBlock();
    *after = c;
    return true;
}

// A line that is a displayed formula, drawn
static bool isDisplayFormula(const QTextBlock& block)
{
    if (!block.isValid() || block.length() != 2)
        return false;
    const auto f = block.begin().fragment().charFormat();
    bool display = false;
    return f.isImageFormat() && parseMathResourceName(f.toImageFormat().name(), nullptr, &display) && display;
}

// Beside its source, under it or over it, never on it. Where it fits neither way, it is as large
// as the larger of the two lets it be; and where it could not be read then, the note is scrolled
// to make room (not as the user scrolls it).
void NoteTextEdit::updateMathPreview(bool mayScroll)
{
    auto run = runAtCursor();
    if (!run) {
        preview_->hide();
        return;
    }
    QTextCursor from(document()), c(document());
    from.setPosition(run->start);
    c.setPosition(run->start);
    c.setPosition(run->end, QTextCursor::KeepAnchor);
    constexpr int kGap = 6, kEdge = 4, kFrame = 2 * (1 + 6);  // (kFrame: the preview's border and room, see its style)
    const int height = viewport()->height(), text = QFontInfo(font()).pixelSize();
    QRect first, last;
    int under = 0, over = 0;
    auto look = [&] {
        first = cursorRect(from);
        last = cursorRect(c);
        under = height - last.bottom() - kGap - kEdge;
        over = first.top() - kGap - kEdge;
    };
    look();
    if (last.bottom() < 0 || first.top() > height) {  // (scrolled away)
        preview_->hide();
        return;
    }
    QString latex = stripDelimiters(c.selectedText(), run->display);
    if (latex.isEmpty()) {
        preview_->setText(tr("Type LaTeX, e.g. \\frac{a}{b}"));
    } else {
        auto source = c.charFormat();
        QColor colour = source.hasProperty(QTextFormat::ForegroundBrush) ? source.foreground().color()
                                                                         : formulaColor(palette().color(QPalette::Text));
        const qreal dpr = devicePixelRatioF(), readable = std::max(8.0, text * 0.5);
        const qreal wide = viewport()->width() - 2 * kEdge - kFrame;
        qreal size = text * 1.25;
        int needs = 0;
        auto fit = [&](qreal least) {
            size = text * 1.25;
            for (int i = 0; i < 5; ++i) {  // (its size is not quite in proportion)
                const auto m = measureMath(latex, run->display, size, dpr);
                needs = int(std::ceil(m.ascent + m.descent)) + kFrame;
                const qreal fits = std::min(wide / m.width, (std::max(under, over) - kFrame) / (m.ascent + m.descent));
                if (fits >= 1 || size <= least)
                    break;
                size = std::max(least, std::floor(size * fits * 4) / 4);
            }
        };
        fit(readable);
        if (auto* bar = verticalScrollBar(); mayScroll && needs > std::max(under, over)) {
            const int up = std::min(first.top() - kEdge, bar->maximum() - bar->value());   // the source at the top,
            const int down = std::min(height - last.bottom() - kEdge, bar->value());       // or at the bottom
            const int by = under + up >= over + down ? up : -down;
            if (std::max(under + up, over + down) > std::max(under, over)) {
                placingPreview_ = true;
                bar->setValue(bar->value() + by);
                placingPreview_ = false;
                look();
                fit(readable);
            }
        }
        if (needs > std::max(under, over))
            fit(6);  // (small, and not cut off)
        auto m = renderMath(latex, run->display, size, colour, dpr);
        preview_->setPixmap(QPixmap::fromImage(m.image));
        preview_->setToolTip(m.ok ? QString() : m.error);
    }
    preview_->adjustSize();
    // (more lines than one: in the middle of them)
    const int middle = first.top() == last.top() ? last.left() : viewport()->width() / 2;
    const int x = std::clamp(middle - preview_->width() / 2, kEdge, std::max(kEdge, viewport()->width() - preview_->width() - kEdge));
    int y = last.bottom() + kGap;
    if (preview_->height() > under && (preview_->height() <= over || over > under))
        y = first.top() - kGap - preview_->height();
    // The source fills the window: over its lines that are far from the cursor
    if (const QRect here = cursorRect(); std::max(under, over) < text)
        y = height - here.bottom() > here.top() ? std::max(here.bottom() + kGap, height - preview_->height())
                                                : std::min(here.top() - kGap - preview_->height(), 0);
    preview_->move(x, y);
    preview_->show();
    preview_->raise();
}

QTextCursor NoteTextEdit::mathAt(const QPoint& pos)
{
    auto hit = cursorForPosition(pos);
    for (int p : {hit.position(), hit.position() - 1}) {
        if (p < 0)
            continue;
        QTextCursor c(document());
        c.setPosition(p);
        c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        if (c.selectedText() != QString(QChar::ObjectReplacementCharacter))
            continue;
        auto f = c.charFormat();
        if (!f.isImageFormat() || !parseMathResourceName(f.toImageFormat().name(), nullptr, nullptr))
            continue;
        QTextCursor before(document()), after(document());
        before.setPosition(p);
        after.setPosition(p + 1);
        qreal left = cursorRect(before).left(), right = cursorRect(after).left();
        if (const auto formula = images_->formulaAt(document(), p, devicePixelRatioF()); formula && !formula->number.isEmpty()) {
            // (it has all of its line: itself, or its number)
            const QPointF at = pos + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
            if (formula->rect.adjusted(-4, -4, 4, 4).contains(at) || formula->number.adjusted(-4, -4, 4, 4).contains(at))
                return c;
            continue;
        }
        if (pos.x() >= std::min(left, right) - 2 && pos.x() <= std::max(left, right) + 2)
            return c;
    }
    return {};
}

bool NoteTextEdit::editMathInDialog(QTextCursor selection)
{
    QString latex;
    bool display = false;
    if (selection.isNull() || !parseMathResourceName(selection.charFormat().toImageFormat().name(), &latex, &display))
        return false;
    if (isReadOnly())
        return true;
    selection = committed(selection);
    MathDialog dlg(latex, display, this);
    if (dlg.exec() != QDialog::Accepted)
        return true;
    if (dlg.latex().isEmpty())
        selection.removeSelectedText();
    else
        selection.insertImage(mathFormat(dlg.latex(), dlg.isDisplay(), selection.charFormat()));
    return true;
}

void NoteTextEdit::prepareDocument()
{
    editingMath_ = false;
    mathPress_ = MathPress::None;
    preview_->hide();
    ++internal_;
    prepareNote(document());
    fitTables();
    --internal_;
    adaptColors();
}

void NoteTextEdit::adaptColors()
{
    ++internal_;
    if (const QColor line = colors().border; document()->property(kTableBorderProperty).value<QColor>() != line) {
        document()->setProperty(kTableBorderProperty, line);
        if (!document()->rootFrame()->childFrames().isEmpty()) {  // (as the colours below: shown, no edit)
            const bool modified = document()->isModified(), undo = document()->isUndoRedoEnabled();
            document()->setUndoRedoEnabled(false);
            styleNoteTables(document());
            document()->setUndoRedoEnabled(undo);
            document()->setModified(modified);
        }
    }
    adaptNoteColors(document(), palette().color(QPalette::Base), palette().link().color());
    --internal_;
}

// Typing a $ that closes a formula turns it into one: matched up with the $$ or $ before
// it in the line, $$…$$ (or $$… and a single $) is a display formula, centred on a line of
// its own when it is the line; $…$ an inline one. Like Zotero, inline math must not start
// or end with a space, so "$5 and $10" stays text.
bool NoteTextEdit::convertTypedMath()
{
    auto cursor = textCursor();
    if (cursor.hasSelection())
        return false;
    auto block = cursor.block();
    QString before = block.text().left(cursor.positionInBlock());
    bool lineEnds = cursor.atBlockEnd();
    static const QRegularExpression displayRe(R"((^|[^\\$])\$\$([^$]*\S[^$]*)\$(\$?)$)");
    static const QRegularExpression inlineRe(R"((?:^|[^\\$])\$([^\s$](?:[^$]*[^\s$\\])?)\$$)");
    QTextCursor sel(document());
    if (auto m = displayRe.match(before); m.hasMatch()) {
        int start = int(m.capturedStart(0) + m.capturedLength(1));
        sel.setPosition(block.position() + start);
        sel.setPosition(cursor.position(), QTextCursor::KeepAnchor);
        commitAs(sel, m.captured(2).trimmed(), true, start == 0 && lineEnds);
        swallowDollar_ = m.captured(3).isEmpty();  // closed with one $: the second one typed is not text
        return true;
    }
    if (auto m = inlineRe.match(before); m.hasMatch()) {
        sel.setPosition(block.position() + m.capturedStart(1) - 1);
        sel.setPosition(cursor.position(), QTextCursor::KeepAnchor);
        commitAs(sel, m.captured(1), false);
        return true;
    }
    // "$$" starts an empty formula to type into: a display formula on an empty line,
    // an inline one anywhere else
    static const QRegularExpression pairRe(R"((?:^|[^\\$])\$\$$)");
    if (pairRe.match(before).hasMatch()) {
        sel.setPosition(cursor.position() - 2);
        sel.setPosition(cursor.position(), QTextCursor::KeepAnchor);
        bool display = before == "$$" && block.length() - 1 == 2;
        startMathEdit(sel, {}, display);
        pairTyped_ = !display;
        return true;
    }
    return false;
}

// --- Markdown -------------------------------------------------------------------------------
//
// As in Zotero's note editor: a block marker typed at the start of a paragraph, or the
// closing delimiter of an inline one, turns into formatting. It is a step of its own,
// so Ctrl+Z gives back the typed markup.

bool NoteTextEdit::convertTypedMarkdown(const QString& typed)
{
    auto cursor = textCursor();
    if (cursor.hasSelection())
        return false;
    auto block = cursor.block();
    QString before = block.text().left(cursor.positionInBlock());

    static const QRegularExpression blockRe(R"(^(#{1,3}|[-*+]|\d{1,3}[.)]|>) $)");
    if (typed == " " && markdownBlock)
        if (auto m = blockRe.match(before); m.hasMatch()) {
            auto marker = m.captured(1);
            QString kind = marker.startsWith('#')  ? QString("heading%1").arg(marker.size())
                           : marker == ">"         ? QString("quote")
                           : marker[0].isDigit()   ? QString("numbered")
                                                   : QString("bullet");
            if ((kind == "bullet" || kind == "numbered") && block.textList())
                return false;  // already a list item
            QTextCursor marked = cursor;
            marked.beginEditBlock();
            marked.setPosition(block.position(), QTextCursor::KeepAnchor);
            marked.removeSelectedText();
            markdownBlock(kind);
            marked.endEditBlock();
            return true;
        }

    // the closing delimiter was just typed: nothing but a space or punctuation before the
    // opening one, no space just inside either
    struct Inline {
        QRegularExpression re;
        int delimiter;
        std::function<void(QTextCharFormat&, bool on)> style;
    };
    static const std::vector<Inline> rules = {
        {QRegularExpression(R"((?:^|[^\w*])\*\*([^*\s](?:[^*]*[^*\s])?)\*\*$)"), 2,
         [](QTextCharFormat& f, bool on) { f.setFontWeight(on ? QFont::Bold : QFont::Normal); }},
        {QRegularExpression(R"((?:^|[^\w_])__([^_\s](?:[^_]*[^_\s])?)__$)"), 2,
         [](QTextCharFormat& f, bool on) { f.setFontWeight(on ? QFont::Bold : QFont::Normal); }},
        {QRegularExpression(R"((?:^|[^\w*])\*([^*\s](?:[^*]*[^*\s])?)\*$)"), 1,
         [](QTextCharFormat& f, bool on) { f.setFontItalic(on); }},
        {QRegularExpression(R"((?:^|[^\w_])_([^_\s](?:[^_]*[^_\s])?)_$)"), 1,
         [](QTextCharFormat& f, bool on) { f.setFontItalic(on); }},
        {QRegularExpression(R"((?:^|[^~])~~([^~\s](?:[^~]*[^~\s])?)~~$)"), 2,
         [](QTextCharFormat& f, bool on) { f.setFontStrikeOut(on); }},
        {QRegularExpression(R"((?:^|[^`])`([^`]+)`$)"), 1,
         [](QTextCharFormat& f, bool on) {
             if (on) {
                 useCodeFont(f);
             } else {
                 useNoteFont(f);
                 f.setFontFixedPitch(false);
             }
         }},
    };
    for (auto& rule : rules) {
        auto m = rule.re.match(before);
        if (!m.hasMatch())
            continue;
        int start = block.position() + int(m.capturedStart(1)), end = block.position() + int(m.capturedEnd(1));
        QTextCursor c = cursor;  // undo puts the cursor back where the step began
        c.beginEditBlock();
        c.setPosition(end);
        c.setPosition(end + rule.delimiter, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        c.setPosition(start - rule.delimiter);
        c.setPosition(start, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        c.setPosition(start - rule.delimiter);
        c.setPosition(end - rule.delimiter, QTextCursor::KeepAnchor);
        QTextCharFormat on;
        rule.style(on, true);
        c.mergeCharFormat(on);
        c.endEditBlock();
        // what is typed next is plain again (set, not merged: merging cannot take a font away)
        QTextCharFormat off = currentCharFormat();
        rule.style(off, false);
        setCurrentCharFormat(off);
        return true;
    }
    static const QRegularExpression linkRe(R"(\[([^\]]+)\]\(([^)\s]+)\)$)");
    if (auto m = linkRe.match(before); m.hasMatch()) {
        QTextCursor c = cursor;
        c.beginEditBlock();
        c.setPosition(block.position() + int(m.capturedStart(0)));
        c.setPosition(block.position() + int(m.capturedEnd(0)), QTextCursor::KeepAnchor);
        QTextCharFormat f = c.charFormat();
        f.setAnchor(true);
        f.setAnchorHref(m.captured(2));
        f.setFontUnderline(true);
        f.setForeground(palette().link());
        c.insertText(m.captured(1), f);
        c.endEditBlock();
        QTextCharFormat plain = f;
        plain.setAnchor(false);
        plain.setAnchorHref({});
        plain.setFontUnderline(false);
        plain.clearForeground();
        setCurrentCharFormat(plain);
        return true;
    }
    return false;
}

// --- Tables ---------------------------------------------------------------------------------
//
// Typed as Markdown (a row of cells between |s, a row of dashes under it, and Enter) or
// pasted as Markdown, kept as Zotero keeps them: <table>, the header row's cells <th>.
// Tab and Shift+Tab go from cell to cell, Enter to the cell below; past the last row they
// add one, and Enter in an empty last row leaves the table without it.

namespace {

Qt::Alignment cellAlignment(char markdown)
{
    return markdown == 'c' ? Qt::AlignHCenter : markdown == 'r' ? Qt::AlignRight : Qt::AlignLeft;
}

void boldCell(QTextTableCell cell)
{
    auto c = cell.firstCursorPosition();
    c.setPosition(cell.lastCursorPosition().position(), QTextCursor::KeepAnchor);
    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);
    c.mergeBlockCharFormat(bold);
    c.mergeCharFormat(bold);
}

// The cells of `row` (just added) aligned as those of the row above or below, and bold in
// the header row. A new first row under the header is aligned as the body under it (a <th>
// from Zotero or the web is centred by default, the cells of its column are not).
void likeTheirColumn(QTextTable* table, int row)
{
    int header = table->format().headerRowCount();
    int other = row == 0 || (row == header && row + 1 < table->rows()) ? row + 1 : row - 1;
    for (int c = 0; c < table->columns(); ++c) {
        if (other < table->rows())
            alignCell(table->cellAt(row, c),
                      table->cellAt(other, c).firstCursorPosition().blockFormat().alignment() & Qt::AlignHorizontal_Mask);
        if (row < table->format().headerRowCount())
            boldCell(table->cellAt(row, c));
    }
}

void likeTheirRow(QTextTable* table, int column)
{
    for (int r = 0; r < table->rows(); ++r) {
        auto cell = table->cellAt(r, column);
        if (cell.row() != r || cell.column() != column)
            continue;  // a cell spanning over the new column: as it was
        alignCell(cell, Qt::AlignLeft);
        if (r < table->format().headerRowCount())
            boldCell(cell);
    }
}

// The whole table away; the lines before and after it stay lines of their own, each with
// its own format (Qt joins them, as the first).
void removeTable(QTextTable* table)
{
    auto* doc = table->document();
    int at = table->firstPosition() - 1;  // where it begins
    QTextBlock next = doc->findBlock(table->lastPosition() + 1);  // the line after it
    QTextBlockFormat nextFormat = next.blockFormat();
    QTextCharFormat nextChars = next.charFormat();
    nextChars.clearProperty(QTextFormat::ObjectIndex);  // (that of the table's end)
    nextChars.clearProperty(QTextFormat::ObjectType);
    table->removeRows(0, table->rows());
    QTextCursor c(doc);
    c.setPosition(std::min(at, doc->characterCount() - 1));
    if (!c.atBlockStart() && !c.atBlockEnd())
        c.insertBlock(nextFormat, nextChars);
    else if (c.atBlockStart())
        c.setBlockCharFormat(nextChars);
}

// A Markdown table's row as it is in the document, cell by cell (split as markdownTableCells
// splits its text): each cell's text with its formulas, links and formats.
std::vector<QTextDocumentFragment> rowCells(QTextDocument* doc, const QTextBlock& block)
{
    QString text = block.text();
    int b = 0, e = int(text.size());
    while (b < e && text[b].isSpace())
        ++b;
    while (e > b && text[e - 1].isSpace())
        --e;
    if (b < e && text[b] == '|')
        ++b;
    if (e > b && text[e - 1] == '|' && !(e - 2 >= b && text[e - 2] == '\\'))
        --e;
    std::vector<QTextDocumentFragment> cells;
    auto add = [&](int from, int to) {
        while (from < to && text[from].isSpace())
            ++from;
        while (to > from && text[to - 1].isSpace())
            --to;
        QTextCursor c(doc);
        c.setPosition(block.position() + from);
        c.setPosition(block.position() + to, QTextCursor::KeepAnchor);
        cells.push_back(c.selection());
    };
    int start = b;
    for (int i = b; i < e; ++i) {
        if (text[i] == '\\' && i + 1 < e && text[i + 1] == '|')
            ++i;  // \| is a | in the cell
        else if (text[i] == '|') {
            add(start, i);
            start = i + 1;
        }
    }
    add(start, e);
    return cells;
}

bool rowEmpty(QTextTable* table, int row)
{
    for (int c = 0; c < table->columns(); ++c) {
        auto cell = table->cellAt(row, c);
        if (cell.lastCursorPosition().position() > cell.firstCursorPosition().position())
            return false;
    }
    return true;
}

// A table with a header row (its cells' content as given, \| as |) and an empty row.
QTextTable* newTable(QTextCursor& at, const std::vector<QTextDocumentFragment>& header, const std::string& aligns)
{
    QTextTableFormat tf;
    tf.setHeaderRowCount(1);
    int columns = int(aligns.size());
    auto* table = at.insertTable(2, columns, tf);
    styleNoteTable(table);
    auto* doc = table->document();
    for (int c = 0; c < columns; ++c) {
        if (c < (int)header.size() && !header[c].isEmpty()) {
            table->cellAt(0, c).firstCursorPosition().insertFragment(header[c]);
            for (auto found = doc->find("\\|", table->cellAt(0, c).firstCursorPosition());
                 !found.isNull() && found.selectionEnd() <= table->cellAt(0, c).lastPosition();
                 found = doc->find("\\|", found)) {
                QTextCursor slash(doc);
                slash.setPosition(found.selectionStart());
                slash.deleteChar();
            }
        }
        for (int r = 0; r < 2; ++r)
            alignCell(table->cellAt(r, c), cellAlignment(aligns[c]));
        boldCell(table->cellAt(0, c));
    }
    // the line Qt makes after the table is one of its own when empty, not a copy of the
    // line the table was put after (a heading, a list item)
    QTextCursor after(doc);
    after.setPosition(table->lastPosition() + 1);
    if (after.block().length() <= 1) {
        if (auto* list = after.block().textList())
            list->remove(after.block());
        after.setBlockFormat(QTextBlockFormat());
        after.setBlockCharFormat(QTextCharFormat());
    }
    return table;
}

} // namespace

bool NoteTextEdit::convertTypedTable()
{
    auto cursor = textCursor();
    auto block = cursor.block(), above = block.previous();
    if (cursor.hasSelection() || !cursor.atBlockEnd() || !above.isValid() || cursor.currentTable() ||
        QTextCursor(above).currentTable() || block.textList() || above.textList())
        return false;
    auto aligns = markdownTableAlignments(ss(block.text()));
    auto cells = markdownTableCells(ss(above.text()));
    if (aligns.empty() || aligns.size() != cells.size())
        return false;
    auto header = rowCells(document(), above);  // with the formulas and links typed in it
    if (header.size() != aligns.size())
        return false;
    auto here = textCursor();  // one step: Ctrl+Z gives back the two lines, and the cursor to them
    here.beginEditBlock();
    QTextCursor c(document());
    c.beginEditBlock();
    // the table right after the line before, if there is one (and it is not a table's):
    // put into an empty line, the table would have it before it
    auto before = above.previous();
    bool afterText = before.isValid() && !QTextCursor(before).currentTable();
    c.setPosition(afterText ? above.position() - 1 : above.position());
    c.setPosition(block.position() + block.length() - 1, QTextCursor::KeepAnchor);
    c.removeSelectedText();
    if (!afterText)
        c.setBlockFormat(QTextBlockFormat());
    auto* table = newTable(c, header, aligns);
    c.endEditBlock();
    here.endEditBlock();
    setTextCursor(table->cellAt(1, 0).firstCursorPosition());
    return true;
}

void NoteTextEdit::insertTable(const QTextCursor& at, int columns, int rows)
{
    if (at.currentTable() || isReadOnly())
        return;  // (no tables in tables from here)
    auto block = at.block();
    auto here = textCursor();  // (undone, the cursor is there again)
    here.beginEditBlock();
    QTextCursor c(document());
    c.beginEditBlock();
    if (block.length() > 1) {
        c.setPosition(block.position() + block.length() - 1);  // after its line, which stays above it
    } else if (auto before = block.previous(); before.isValid() && before.length() > 1 && !QTextCursor(before).currentTable()) {
        c.setPosition(before.position() + before.length() - 1);  // an empty line: after the text before it
        c.setPosition(block.position(), QTextCursor::KeepAnchor);
        c.removeSelectedText();
    } else {
        c.setPosition(block.position());  // in the empty line (at the top, after a table)
    }
    auto* table = newTable(c, {}, std::string(std::max(1, columns), 'l'));
    if (rows > 2) {
        table->appendRows(rows - 2);
        styleNoteTable(table);
    }
    // Qt puts an empty line after the table, the rest of the line it was put after: the line
    // after that takes its place, as it was (not a table's: a line stays between two tables)
    QTextCursor after(document());
    after.setPosition(table->lastPosition() + 1);
    if (auto next = after.block().next(); after.block().length() <= 1 && next.isValid() && !QTextCursor(next).currentTable()) {
        auto format = next.blockFormat();
        auto chars = next.charFormat();
        auto* list = next.textList();
        after.deleteChar();
        after.setBlockFormat(format);
        after.setBlockCharFormat(chars);
        if (list && after.block().textList() != list)
            list->add(after.block());
    }
    c.endEditBlock();
    here.endEditBlock();
    setTextCursor(table->cellAt(0, 0).firstCursorPosition());
}

bool NoteTextEdit::tableKey(QKeyEvent* e)
{
    auto cursor = textCursor();
    auto* table = cursor.currentTable();
    if (!table)
        return false;
    auto cell = table->cellAt(cursor);
    int row = cell.row(), column = cell.column();
    auto moveTo = [&](int r, int c) { setTextCursor(table->cellAt(r, c).lastCursorPosition()); };
    auto addRow = [&] {
        QTextCursor edit(document());
        edit.beginEditBlock();
        table->appendRows(1);
        likeTheirColumn(table, table->rows() - 1);
        styleNoteTable(table);
        edit.endEditBlock();
    };
    // the next or previous cell in reading order (a span's cell where it begins)
    auto step = [&](int direction) -> std::optional<std::pair<int, int>> {
        int columns = table->columns(), cells = table->rows() * columns;
        for (int i = row * columns + column + direction; i >= 0 && i < cells; i += direction) {
            int r = i / columns, c = i % columns;
            auto at = table->cellAt(r, c);
            if (at.row() == r && at.column() == c && !(r == row && c == column))
                return std::pair(r, c);
        }
        return std::nullopt;
    };
    bool enter = (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && e->modifiers() == Qt::NoModifier;
    if (e->key() == Qt::Key_Tab && e->modifiers() == Qt::NoModifier) {
        if (auto next = step(1)) {
            moveTo(next->first, next->second);
        } else {
            addRow();
            moveTo(table->rows() - 1, 0);
        }
        return true;
    }
    if (e->key() == Qt::Key_Backtab) {
        if (auto previous = step(-1))
            moveTo(previous->first, previous->second);
        return true;
    }
    if (!enter)
        return false;
    if (row + cell.rowSpan() < table->rows()) {
        moveTo(row + cell.rowSpan(), column);
    } else if (row >= table->format().headerRowCount() && rowEmpty(table, row)) {
        // out of the table, onto a line of its own after it
        QTextCursor edit(document());
        edit.beginEditBlock();
        int after = table->lastPosition() + 1;
        if (table->rows() > 1) {
            table->removeRows(row, 1);
            after = table->lastPosition() + 1;
        }
        edit.setPosition(after);
        if (edit.block().length() > 1) {
            edit.insertBlock();
            edit.movePosition(QTextCursor::PreviousBlock);
        }
        edit.setBlockFormat(QTextBlockFormat());
        edit.endEditBlock();
        setTextCursor(edit);
    } else {
        addRow();
        moveTo(table->rows() - 1, column);
    }
    return true;
}

void NoteTextEdit::editTable(const QTextCursor& at, TableEdit edit)
{
    auto* table = at.currentTable();
    if (!table || isReadOnly())
        return;
    auto cell = table->cellAt(at);
    int row = cell.row(), column = cell.column();
    int header = table->format().headerRowCount();
    auto here = textCursor();  // (undone, the cursor is there again)
    here.beginEditBlock();
    QTextCursor c(document());
    c.beginEditBlock();
    switch (edit) {
    case TableEdit::RowAbove:
        table->insertRows(std::max(row, header), 1);  // not above the header row
        likeTheirColumn(table, std::max(row, header));
        break;
    case TableEdit::RowBelow:
        table->insertRows(row + 1, 1);
        likeTheirColumn(table, row + 1);
        break;
    case TableEdit::ColumnLeft:
        table->insertColumns(column, 1);
        likeTheirRow(table, column);
        break;
    case TableEdit::ColumnRight:
        table->insertColumns(column + cell.columnSpan(), 1);  // after the whole cell, not into its span
        likeTheirRow(table, column + cell.columnSpan());
        break;
    case TableEdit::DeleteRow:
        if (table->rows() - header > 1 && row >= header)
            table->removeRows(row, 1);
        else
            removeTable(table);  // the last row: the table goes
        break;
    case TableEdit::DeleteColumn:
        if (table->columns() > 1)
            table->removeColumns(column, 1);
        else
            removeTable(table);
        break;
    case TableEdit::DeleteTable:
        removeTable(table);
        break;
    }
    if (edit != TableEdit::DeleteTable && edit != TableEdit::DeleteRow && edit != TableEdit::DeleteColumn)
        styleNoteTable(table);  // the new cells
    c.endEditBlock();
    here.endEditBlock();
}

// Backspace at the start of a heading shows its "## " before the text, as typed: the level
// can be changed there (a # more or less), or the heading taken back to text (the space
// after the #s deleted). Leaving the line makes it a heading again (finishHeading).
void NoteTextEdit::revealHeading(QTextCursor cursor, int level)
{
    cursor = committed(cursor);
    cursor.beginEditBlock();
    applyHeading(cursor, 0);
    auto bf = cursor.blockFormat();
    bf.setProperty(kHeadingMarkersProperty, level);
    cursor.setBlockFormat(bf);
    cursor.movePosition(QTextCursor::StartOfBlock);
    auto f = cursor.charFormat();  // the first character's
    if (f.isImageFormat() || f.hasProperty(kMathSourceProperty))
        f = cursor.block().charFormat();
    cursor.insertText(QString(level, '#') + ' ', f);
    cursor.endEditBlock();
    setTextCursor(cursor);  // after the "## "
}

// The line shown as "## …" left: a heading of as many levels as #s before a space, or
// text as it is.
void NoteTextEdit::finishHeading()
{
    auto block = revealed_.block();
    revealed_ = QTextCursor();
    if (!block.isValid() || !block.blockFormat().hasProperty(kHeadingMarkersProperty) || isReadOnly())
        return;
    static const QRegularExpression markers(R"(^(#{1,6}) )");
    auto m = markers.match(block.text());
    QTextCursor c(block);
    committing_ = true;  // the cursor is moving elsewhere: no more of this on the way
    c.beginEditBlock();
    auto bf = block.blockFormat();
    bf.clearProperty(kHeadingMarkersProperty);
    c.setBlockFormat(bf);
    if (m.hasMatch()) {
        c.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor, int(m.capturedLength()));
        c.removeSelectedText();
        applyHeading(c, int(m.captured(1).size()));
    }
    c.endEditBlock();
    committing_ = false;
}

void NoteTextEdit::insertTextWithFormulas(const QString& text)
{
    auto cursor = textCursor();
    auto format = textFormatOf(cursor.charFormat());
    cursor.beginEditBlock();
    cursor.removeSelectedText();
    int at = cursor.position();
    std::vector<int> display;  // where display formulas went: centred when alone on their lines
    qsizetype last = 0;
    for (auto it = latexInText().globalMatch(text); it.hasNext();) {
        auto m = it.next();
        bool isDisplay = m.capturedLength(1) > 0;
        cursor.insertText(text.mid(last, m.capturedStart() - last), format);
        if (isDisplay)
            display.push_back(cursor.position());
        cursor.insertImage(mathFormat((isDisplay ? m.captured(1) : m.captured(2)).trimmed(), isDisplay, format));
        last = m.capturedEnd();
    }
    cursor.insertText(text.mid(last), format);
    for (int p : display)
        if (auto block = document()->findBlock(p); !block.blockFormat().hasProperty(kCaptionProperty) &&
                                                   block.text().trimmed() == QString(QChar::ObjectReplacementCharacter)) {
            auto bf = block.blockFormat();
            bf.setAlignment(Qt::AlignHCenter);
            QTextCursor(block).setBlockFormat(bf);
        }
    // a caption it went into stays one, what went into it a caption's text
    if (auto block = document()->findBlock(at); block.blockFormat().hasProperty(kCaptionProperty))
        setCaption(block, true);
    cursor.endEditBlock();
    setTextCursor(cursor);
}

void NoteTextEdit::commitAs(QTextCursor selection, const QString& latex, bool display, bool ownLine)
{
    QTextCharFormat colour = selection.charFormat();
    QTextCharFormat textFormat = selection.charFormat();
    if (textFormat.isImageFormat() || textFormat.hasProperty(kMathSourceProperty))
        textFormat = QTextCharFormat();
    selection.beginEditBlock();
    selection.removeSelectedText();
    if (display && ownLine) {
        QTextBlockFormat centred = selection.blockFormat();
        centred.setAlignment(Qt::AlignHCenter);
        selection.setBlockFormat(centred);
    }
    selection.insertImage(mathFormat(asNewFormula(latex, display), display, colour));
    if (!display) {
        written_ = selection;
        written_.setPosition(selection.position() - 1);
    }
    if (display && ownLine) {
        selection.insertBlock();
        QTextBlockFormat normal = selection.blockFormat();
        normal.setAlignment(Qt::AlignLeft);
        selection.setBlockFormat(normal);
    }
    selection.setCharFormat(textFormat);
    selection.endEditBlock();
    setTextCursor(selection);
}

int NoteTextEdit::zoomKey(const QKeyEvent* e) const
{
    if (!zoomBy || !(e->modifiers() & Qt::ControlModifier) || (e->modifiers() & Qt::AltModifier))
        return -2;
    if (e->matches(QKeySequence::ZoomIn) || e->key() == Qt::Key_Equal || e->key() == Qt::Key_Plus)
        return 1;
    if (e->matches(QKeySequence::ZoomOut) || e->key() == Qt::Key_Minus)
        return -1;
    if (e->key() == Qt::Key_0 && !(e->modifiers() & Qt::ShiftModifier))
        return 0;
    return -2;
}

void NoteTextEdit::wheelEvent(QWheelEvent* e)
{
    if (!zoomBy || !(e->modifiers() & Qt::ControlModifier)) {
        QTextEdit::wheelEvent(e);  // (its own Ctrl+wheel zoom would bypass zoomBy)
        return;
    }
    wheelZoom_ += e->angleDelta().y();
    zoomPoint_ = e->position().toPoint();
    for (; wheelZoom_ >= 120; wheelZoom_ -= 120)
        zoomBy(1);
    for (; wheelZoom_ <= -120; wheelZoom_ += 120)
        zoomBy(-1);
    zoomPoint_.reset();
    e->accept();
}

NoteTextEdit::Staying::Staying(NoteTextEdit* edit, int height) : edit_(edit)
{
    if (edit_->staying_++)
        return;
    auto& s = edit_->stay_;
    const auto caret = edit_->textCursor();
    const auto& point = edit_->zoomPoint_;
    if (!point && s.at >= 0 && s.revision == edit_->document()->revision() && s.cursor == caret.position() &&
        s.scroll == edit_->verticalScrollBar()->value())
        return;
    if (height < 0)
        height = edit_->viewport()->height();
    auto at = caret;
    auto r = edit_->cursorRect(at);
    s.caret = !point && r.top() >= 0 && r.bottom() <= height;
    if (!s.caret) {
        at = edit_->cursorForPosition(point ? *point : QPoint(int(edit_->document()->documentMargin()) + 1, 1));
        r = edit_->cursorRect(at);
    }
    s.at = at.position();
    s.y = r.top();
}

NoteTextEdit::Staying::~Staying()
{
    if (--edit_->staying_)
        return;
    auto& s = edit_->stay_;
    auto* doc = edit_->document();
    auto* bar = edit_->verticalScrollBar();
    // (laid out to its end, which Qt puts off in a long note: how far it scrolls is known then)
    doc->documentLayout()->blockBoundingRect(doc->lastBlock());
    const int height = edit_->viewport()->height();
    bar->setRange(0, std::max(0, qRound(doc->size().height()) - height));
    QTextCursor at(doc);
    at.setPosition(std::clamp(s.at, 0, std::max(0, doc->characterCount() - 1)));
    const auto r = edit_->cursorRect(at);
    const qreal y = s.caret ? std::max<qreal>(0, std::min<qreal>(s.y, height - r.height() - 4)) : s.y;
    bar->setValue(bar->value() + qRound(r.top() - y));
    s.revision = doc->revision();
    s.cursor = edit_->textCursor().position();
    s.scroll = bar->value();
}

int NoteTextEdit::place() const
{
    if (verticalScrollBar()->value() <= verticalScrollBar()->minimum())
        return 0;
    return cursorForPosition(QPoint(int(document()->documentMargin()) + 1, 1)).position();
}

void NoteTextEdit::goTo(int place)
{
    if (place > 0)
        showAt(place, 0);
}

void NoteTextEdit::showAt(int position, int y)
{
    QTextCursor at(document());
    at.setPosition(std::clamp(position, 0, document()->characterCount() - 1));
    setTextCursor(at);
    // (as if it had been there: also once the note gets its size, with a new tab)
    stay_ = {at.position(), qreal(y), false, document()->revision(), at.position(), verticalScrollBar()->value()};
    Staying there(this);
}

bool NoteTextEdit::followHere(const QString& url)
{
    if (!isPlaceHere(document(), url))
        return false;
    commitMathEdits(true);
    const int at = placeOfLink(document(), url);
    if (at < 0) {
        QToolTip::showText(QCursor::pos(), tr("That is not in the note any more"), this);
        return true;
    }
    back_.push_back({place(), textCursor().position()});
    forward_.clear();
    showAt(at, std::min(viewport()->height() / 4, 160));
    if (wentTo)
        wentTo();
    followed_ = true;
    marked_ = at;
    markedTimer_.start(1600);
    viewport()->update();
    return true;
}

void NoteTextEdit::goBack(bool forward)
{
    auto &from = forward ? forward_ : back_, &to = forward ? back_ : forward_;
    if (from.empty())
        return;
    to.push_back({place(), textCursor().position()});
    const auto where = from.back();
    from.pop_back();
    showAt(where.top, where.top > 0 ? 0 : int(document()->documentMargin()));
    // (the text cursor where it was, if that is seen)
    QTextCursor caret(document());
    caret.setPosition(std::min(where.caret, document()->characterCount() - 1));
    if (const auto r = cursorRect(caret); r.top() >= 0 && r.bottom() <= viewport()->height())
        setTextCursor(caret);
    if (wentTo)
        wentTo();
    followed_ = true;
}

void NoteTextEdit::openLink(const QString& url)
{
    if (!followHere(url))
        QDesktopServices::openUrl(QUrl(url));
}

QTextCursor NoteTextEdit::seenCursor() const
{
    const auto r = cursorRect();
    return r.bottom() > 0 && r.top() < viewport()->height() ? textCursor() : cursorForPosition(QPoint(int(document()->documentMargin()) + 1, viewport()->height() / 3));
}

void NoteTextEdit::referToFormula(int at)
{
    if (isReadOnly())
        return;
    QTextCursor formula(document());
    formula.setPosition(at);
    at = committed(formula).position();
    UndoStep step(this);
    if (const auto url = linkToFormula(step.cursor, at); !url.isEmpty())
        insertLink(wordsOfPlace(document(), url), url);
}

void NoteTextEdit::referToHeading(const QString& words)
{
    if (const auto url = linkToHeading(document(), words); !isReadOnly() && !url.isEmpty()) {
        UndoStep step(this);
        insertLink(words, url);
    }
}

void NoteTextEdit::copyReference(int at)
{
    QTextCursor step(document());
    step.setPosition(at);
    const auto formulas = formulasOf(document());
    const bool numbered = std::any_of(formulas.begin(), formulas.end(), [&](auto& f) { return f.at == at && !f.number.isEmpty(); });
    // (a name alone is not seen: no step to undo of its own)
    if (numbered && document()->isUndoAvailable() && !document()->isRedoAvailable())
        step.joinPreviousEditBlock();
    else
        step.beginEditBlock();
    const auto url = linkToFormula(step, at);
    step.endEditBlock();
    const auto words = wordsOfPlace(document(), url);
    if (words.isEmpty())
        return;
    auto* mime = new QMimeData;
    mime->setHtml(qs(referenceHtml({ss(url), ss(words)})));
    mime->setText(words);
    QApplication::clipboard()->setMimeData(mime);
}

namespace {

void closeMenus(QWidget* menu)  // it, and those it is in
{
    for (auto* w = menu; w; w = w->parentWidget())
        if (auto* m = qobject_cast<QMenu*>(w))
            m->close();
}

// The note's formulas in a menu, each as it looks, its number before it
class FormulaChoice : public QListWidget {
public:
    std::function<void(int)> chosen;  // where it is
    FormulaChoice(const std::vector<NoteFormula>& formulas, QWidget* parent) : QListWidget(parent)
    {
        setObjectName("formulaChoice");
        setFrameShape(QFrame::NoFrame);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollMode(ScrollPerPixel);
        setMouseTracking(true);
        setCursor(Qt::PointingHandCursor);
        setItemDelegate(new Row(this));
        for (auto& f : formulas) {
            auto* item = new QListWidgetItem(f.latex, this);
            item->setData(kAt, f.at);
            item->setData(kNumber, f.number);
        }
        const int row = fontMetrics().height() * 2 + 6;
        setFixedSize(fontMetrics().averageCharWidth() * 62, std::min(int(formulas.size()), 9) * row + 4);
        connect(this, &QListWidget::itemEntered, this, [this](QListWidgetItem* i) { setCurrentItem(i); });
        for (auto signal : {&QListWidget::itemClicked, &QListWidget::itemActivated})
            connect(this, signal, this, [this](QListWidgetItem* i) {
                if (auto done = std::exchange(chosen, {}))
                    done(i->data(kAt).toInt());
            });
    }

private:
    static constexpr int kAt = Qt::UserRole + 1, kNumber = Qt::UserRole + 2;
    struct Row : QStyledItemDelegate {
        using QStyledItemDelegate::QStyledItemDelegate;
        QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override { return {10, option.fontMetrics.height() * 2 + 6}; }
        void paint(QPainter* p, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            const auto& c = colors();
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setRenderHint(QPainter::SmoothPixmapTransform);
            if (option.state & (QStyle::State_Selected | QStyle::State_MouseOver)) {
                p->setPen(Qt::NoPen);
                p->setBrush(c.tint);
                p->drawRoundedRect(QRectF(option.rect).adjusted(3, 1, -3, -1), 6, 6);
            }
            const auto number = index.data(kNumber).toString();
            const int side = option.fontMetrics.averageCharWidth() * 8;
            p->setPen(number.isEmpty() ? c.faint : c.ink);
            p->drawText(QRect(option.rect.left(), option.rect.top(), side, option.rect.height()), Qt::AlignCenter, number.isEmpty() ? QStringLiteral("\u2013") : number);
            const auto m = renderMath(index.data().toString(), true, QFontInfo(option.font).pixelSize() * 1.15, c.ink, option.widget ? option.widget->devicePixelRatioF() : 1);
            const QRectF room = QRectF(option.rect).adjusted(side + 4, 3, -10, -3);
            const qreal high = m.ascent + m.descent, fit = std::min({1.0, room.width() / std::max<qreal>(1, m.width), room.height() / std::max<qreal>(1, high)});
            p->drawImage(QRectF(room.left(), room.center().y() - high * fit / 2, m.width * fit, high * fit), m.image);
            p->restore();
        }
    };
};

} // namespace

void NoteTextEdit::fillFormulas(QMenu* menu, const std::function<void()>& first)
{
    menu->clear();
    const auto formulas = formulasOf(document());
    if (formulas.empty()) {
        menu->addAction(tr("No formulas on lines of their own yet"))->setEnabled(false);
        return;
    }
    auto* list = new FormulaChoice(formulas, menu);
    list->chosen = [this, menu, first](int at) {
        closeMenus(menu);  // (then it is written)
        QTimer::singleShot(0, this, [this, at, first] {
            if (first)
                first();
            referToFormula(at);
            setFocus();
        });
    };
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(list);
    menu->addAction(action);
}

void NoteTextEdit::fillHeadings(QMenu* menu, const std::function<void()>& first)
{
    menu->clear();
    const auto headings = noteHeadings(document());
    if (headings.empty()) {
        menu->addAction(tr("No headings yet: # and a space makes one"))->setEnabled(false);
        return;
    }
    auto* list = new QListWidget(menu);
    list->setObjectName("headingChoice");
    showHeadings(list, headings);
    list->setFixedSize(fontMetrics().averageCharWidth() * 56, std::min(int(headings.size()), 16) * list->sizeHintForRow(0) + 4);
    connect(list, &QListWidget::itemEntered, list, [list](QListWidgetItem* i) { list->setCurrentItem(i); });
    for (auto signal : {&QListWidget::itemClicked, &QListWidget::itemActivated})
        connect(list, signal, this, [this, menu, list, first](QListWidgetItem* i) {
            list->blockSignals(true);  // (once: a click is both where one click opens things)
            closeMenus(menu);
            QTimer::singleShot(0, this, [this, words = i->text(), first] {
                if (first)
                    first();
                referToHeading(words);
                setFocus();
            });
        });
    auto* action = new QWidgetAction(menu);
    action->setDefaultWidget(list);
    menu->addAction(action);
}

void NoteTextEdit::keyPressEvent(QKeyEvent* e)
{
    struct EndStep {  // (text typed at pictures: see pictureKey, rowKey)
        NoteTextEdit* edit;
        ~EndStep()
        {
            if (edit->typingStep_.isNull())
                return;
            std::exchange(edit->typingStep_, QTextCursor()).endEditBlock();
            edit->ensureCursorVisible();  // (laid out only now)
        }
    } endStep{this};
    undoing_ = false;  // (of one before, that left the cursor where it was)
    // back to where a link was followed from, and there again
    if (followed_ && (e->modifiers() & ~Qt::KeypadModifier) == Qt::ControlModifier && (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right)) {
        if (const bool forward = e->key() == Qt::Key_Right; !(forward ? forward_ : back_).empty()) {
            goBack(forward);
            return;
        }
    }
    if (e->key() != Qt::Key_Control && e->key() != Qt::Key_Shift && e->key() != Qt::Key_Meta && e->key() != Qt::Key_Alt)
        followed_ = false;
    if (bool undo = e->matches(QKeySequence::Undo); undo || e->matches(QKeySequence::Redo)) {
        if (!isReadOnly() && !(undo ? document()->isUndoAvailable() : document()->isRedoAvailable()) && stepBeyond &&
            stepBeyond(undo))
            return;
        if (!isReadOnly() && textCursor().hasSelection() && !runAtCursor()) {
            undoSelected(undo);
            return;
        }
    }
    if (int zoom = zoomKey(e); zoom != -2) {
        zoomBy(zoom);
        return;
    }
    bool swallow = std::exchange(swallowDollar_, false);
    if (swallow && e->text() == "$")
        return;  // the second $ of a $$ that one $ already closed
    if (resizeKey(e) || partsKey(e) || pictureKey(e) || rowKey(e) || captionKey(e))
        return;
    if (markdown_ && !isReadOnly() && e->key() == Qt::Key_Backspace && e->modifiers() == Qt::NoModifier) {
        auto cursor = textCursor();
        int level = cursor.blockFormat().headingLevel();
        if (level > 0 && !cursor.hasSelection() && cursor.atBlockStart() && !runAtCursor()) {
            revealHeading(cursor, level);
            return;
        }
    }
    if (e->key() == Qt::Key_Y && e->modifiers() == Qt::ControlModifier) {
        commitMathEdits(true);
        if (textCursor().hasSelection())
            undoSelected(false);
        else
            redo();
        return;
    }
    if (int display = formulaKey(e); display >= 0) {
        insertMath(display == 1);
        return;
    }
    if (findRequested && e->matches(QKeySequence::Find)) {
        findRequested();
        return;
    }
    if (!isReadOnly()) {
        if (auto run = runAtCursor()) {
            if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && (e->modifiers() & Qt::ControlModifier) &&
                nextAlignedLine())
                return;
            auto cursor = textCursor();
            int closing = run->end - (run->display ? 2 : 1);
            bool leave = e->key() == Qt::Key_Escape ||
                         ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !(e->modifiers() & Qt::ShiftModifier));
            if (e->text() == "$" && cursor.position() >= closing) {
                // type over the closing delimiter; leaving the formula renders it
                if (cursor.position() + 1 >= run->end) {
                    // opened with $$ in a line (an inline formula, $…$): "$$" typed to close
                    // it is not one $ too many
                    swallowDollar_ = std::exchange(pairTyped_, false) && !run->display;
                    leaveMath(*run, run->display);
                } else {
                    cursor.movePosition(QTextCursor::NextCharacter);
                    setTextCursor(cursor);
                }
                return;
            }
            if (leave) {
                leaveMath(*run, run->display && e->key() != Qt::Key_Escape);
                return;
            }
        }
    }
    if (e->key() == Qt::Key_V && e->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier) && !isReadOnly()) {
        auto text = QApplication::clipboard()->text();
        if (text.isEmpty())
            return;
        bool made = caretForText();  // (at pictures: on a line of its own, a step it joins)
        UndoStep step(this, made);
        CaptionKept caption(this);
        if (auto c = textCursor(); !c.hasSelection() && c.charFormat().objectType() != QTextFormat::NoObject) {
            c.setCharFormat(textFormatOf(c.charFormat()));  // (after a picture: text, not more of it)
            setTextCursor(c);
        }
        insertPlainText(text);  // as it is, Markdown or not
        return;
    }
    if (!isReadOnly() && !runAtCursor()) {
        if (auto c = textCursor(); deleteAtTable(c, e) || deleteFormula(c, e)) {
            setTextCursor(c);
            return;
        }
        if (tableKey(e))
            return;
        if (markdown_ && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && e->modifiers() == Qt::NoModifier &&
            convertTypedTable())
            return;
        if ((e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter) && !(e->modifiers() & ~Qt::KeypadModifier))
            if (auto c = textCursor(); enterOnEmptyLine(c)) {
                setTextCursor(c);
                ensureCursorVisible();
                return;
            }
    }
    QTextEdit::keyPressEvent(e);
    // (Qt gives the line begun after a heading the room that is around it)
    if (!isReadOnly() && (e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter)) {
        auto here = textCursor().block();
        for (auto block : {here.previous(), here}) {
            auto bf = block.blockFormat();
            const bool heading = bf.headingLevel() > 0;
            // (nor is a line in the middle because the formula before it is)
            const bool middle = block == here && here.length() <= 1 && (bf.alignment() & Qt::AlignHCenter) && isDisplayFormula(here.previous());
            if (!block.isValid() || (!middle && bf.topMargin() == (heading ? kHeadingRoom : 0) && bf.bottomMargin() == (heading ? 2 : 0)))
                continue;
            if (middle)
                bf.setAlignment(Qt::AlignLeft);
            bf.setTopMargin(heading ? kHeadingRoom : 0);
            bf.setBottomMargin(heading ? 2 : 0);
            QTextCursor c(block);
            c.joinPreviousEditBlock();
            c.setBlockFormat(bf);
            c.endEditBlock();
        }
    }
    switch (e->key()) {  // the cursor moved between the signs of an empty formula
    case Qt::Key_Left:
    case Qt::Key_Right:
    case Qt::Key_Up:
    case Qt::Key_Down:
    case Qt::Key_Home:
    case Qt::Key_End:
    case Qt::Key_PageUp:
    case Qt::Key_PageDown:
        reopenEmptyMath();
        return;
    default:
        break;
    }
    if (e->text() == "$" && !isReadOnly() && !runAtCursor())
        convertTypedMath();
    else if (markdown_ && !e->text().isEmpty() && e->text()[0].isPrint() &&
             !(e->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)) && !isReadOnly() && !runAtCursor())
        convertTypedMarkdown(e->text());  // typed text only: after Ctrl+Z the markup stays
}

// A colour taken back (or any format) that what is selected had got: it is selected still, to be given
// another.
void NoteTextEdit::undoSelected(bool undo)
{
    // (by numbers: a formula is another then, and a cursor at it closes)
    const bool cells = textCursor().hasComplexSelection();
    const int anchor = textCursor().anchor(), position = textCursor().position();
    const auto text = document()->toRawText();
    const int steps = document()->availableUndoSteps();
    undo ? QTextEdit::undo() : QTextEdit::redo();
    const int at = textCursor().position();
    if (cells || at < std::min(anchor, position) || at > std::max(anchor, position) || document()->toRawText() != text)
        return;
    auto same = textCursor();
    same.setPosition(anchor);
    same.setPosition(position, QTextCursor::KeepAnchor);
    setTextCursor(same);
    const int now = document()->availableUndoSteps();
    for (auto& colored : colored_)
        if (undo ? colored.after == steps && colored.before == now : colored.before == steps && colored.after == now)
            if (auto& parts = undo ? colored.were : colored.are; !parts.empty() && parts.front().at >= same.selectionStart() && parts.back().at < same.selectionEnd())
                setFormulaParts(parts);
}

// Moves the cursor past a formula being edited, which renders it; after a display
// formula, nextLine continues on the following line (a new one at the end).
void NoteTextEdit::leaveMath(const MathRun& run, bool nextLine)
{
    auto cursor = textCursor();
    cursor.setPosition(run.end);
    setTextCursor(cursor);
    if (!nextLine)
        return;
    cursor = textCursor();
    if (!cursor.atBlockEnd())
        return;
    if (cursor.block().next().isValid()) {
        cursor.movePosition(QTextCursor::NextBlock);
    } else {
        auto textFormat = cursor.charFormat();
        cursor.joinPreviousEditBlock();  // part of the formula's step
        cursor.insertBlock();
        QTextBlockFormat normal = cursor.blockFormat();
        normal.setAlignment(Qt::AlignLeft);
        cursor.setBlockFormat(normal);
        cursor.setCharFormat(textFormat);
        cursor.endEditBlock();
    }
    setTextCursor(cursor);
}

// Ctrl+M (inline) and Ctrl+Shift+M (displayed) start a formula here, before any shortcut of
// the window's (File > Import has Ctrl+Shift+M: neither ran). 0, 1, or -1 for other keys.
int NoteTextEdit::formulaKey(const QKeyEvent* e) const
{
    if (isReadOnly() || e->key() != Qt::Key_M)
        return -1;
    if (e->modifiers() == Qt::ControlModifier)
        return 0;
    if (e->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier))
        return 1;
    return -1;
}

// Ctrl+Y redoes (only Ctrl+Shift+Z is standard on Linux); claimed here so a
// surrounding shortcut does not take it.
bool NoteTextEdit::event(QEvent* e)
{
    if (e->type() == QEvent::Resize)
        centre();  // (the margins first: the text is laid out once, not with the old ones as well)
    // A tooltip of the note's text (a title= in a synced note's HTML, a formula's source),
    // which comes here when the note itself has none to show: as it is. Qt showed it as rich
    // text, which reads the files its <img> tags name, not through this note's loadResource.
    if (e->type() == QEvent::ToolTip) {
        auto* help = static_cast<QHelpEvent*>(e);
        auto tip = cursorForPosition(viewport()->mapFrom(this, help->pos())).charFormat().toolTip();
        if (tip.isEmpty())
            QToolTip::hideText();
        else
            QToolTip::showText(help->globalPos(), asPlainText(tip), this);
        return true;
    }
    // beside the lines of a wide window: as at the line's end, or its start
    if (e->type() == QEvent::MouseButtonPress || e->type() == QEvent::MouseMove || e->type() == QEvent::MouseButtonRelease ||
        e->type() == QEvent::MouseButtonDblClick) {
        auto* m = static_cast<QMouseEvent*>(e);
        QPointF at = viewport()->mapFrom(this, m->position());
        at.setX(std::clamp<qreal>(at.x(), 0, viewport()->width() - 1));
        QMouseEvent there(e->type(), at, m->globalPosition(), m->button(), m->buttons(), m->modifiers(), m->pointingDevice());
        const bool done = viewportEvent(&there);
        e->setAccepted(there.isAccepted());
        return done;
    }
    if (e->type() == QEvent::ShortcutOverride) {
        auto* k = static_cast<QKeyEvent*>(e);
        // the note's, not the window's (zoom applies to the PDF there)
        if ((k->key() == Qt::Key_Y && k->modifiers() == Qt::ControlModifier) || zoomKey(k) != -2 ||
            (findRequested && k->matches(QKeySequence::Find)) || formulaKey(k) >= 0) {
            e->accept();
            return true;
        }
        // a picture picked: copied, cut, deleted here (there is no selection the window knows of)
        if (pickedPicture() >= 0 && (k->matches(QKeySequence::Copy) || k->matches(QKeySequence::Cut) ||
                                     k->matches(QKeySequence::Paste) || k->key() == Qt::Key_Delete ||
                                     k->key() == Qt::Key_Backspace)) {
            e->accept();
            return true;
        }
    }
    return QTextEdit::event(e);
}

void NoteTextEdit::focusOutEvent(QFocusEvent* e)
{
    QTextEdit::focusOutEvent(e);
    viewport()->update();  // (no picture shown picked)
    pictureBarTimer_.start();
    if (e->reason() != Qt::PopupFocusReason) {
        mathPress_ = MathPress::None;
        commitMathEdits(true);
    }
}

void NoteTextEdit::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::BackButton || e->button() == Qt::ForwardButton) {
        goBack(e->button() == Qt::ForwardButton);
        return;
    }
    followed_ = false;
    pressPos_ = e->position().toPoint();
    selecting_ = false;
    if (pictureMousePress(e))
        return;
    pressAtFormula(e);
    pressAtMath(e, [&] { QTextEdit::mousePressEvent(e); });
    pressedAtFormula(e);
}

// --- the mouse while a formula's source is open ----------------------------------------------
//
// Nothing moves under the pointer while the button is down: the formula is drawn again when it is
// let go. Drawn at the press, it moved what is under it, and the same click then ended on
// something else: on the formula, which opened again, or at words up to which all was selected.
// And a selection begun in the source ends in it, wherever the pointer is taken.

// Its lines as they are seen, and what is beside those shorter than others: a click there puts
// the cursor at the line's end. Beside its last line is after the formula.
bool NoteTextEdit::onMathSource(const MathRun& run, const QPoint& pos) const
{
    const auto place = document()->documentLayout()->blockBoundingRect(document()->findBlock(run.start));
    const QPointF at = QPointF(pos) + QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
    QRectF all;
    for (auto& mark : noteMarks(document(), place.top(), place.bottom())) {
        if (mark.kind != NoteMark::FormulaSource)
            continue;
        if (mark.rect.adjusted(0, -2, 0, 2).contains(at))
            return true;
        all |= mark.rect;
    }
    const int hit = cursorForPosition(pos).position();
    return hit > run.start && hit < run.end && all.adjusted(-6, -2, 6, 2).contains(at);
}

void NoteTextEdit::pressAtMath(QMouseEvent* e, const std::function<void()>& press)
{
    releaseAtMath();  // (one not let go here: what was selected was dragged away)
    undoing_ = false;
    const auto run = e->button() == Qt::LeftButton && !isReadOnly() ? runAtCursor() : std::nullopt;
    if (!run) {
        press();
        return;
    }
    const auto pos = e->position().toPoint();
    pressedRun_ = *run;
    if (preview_->isVisible() && preview_->geometry().contains(pos)) {
        mathPress_ = MathPress::Preview;  // (not on what it hides)
        return;
    }
    mathPress_ = MathPress::Beside;
    press();
    for (auto& r : mathRuns(document()->findBlock(run->start)))
        if (r.start == run->start)
            pressedRun_ = r;  // (an input method's text was written at the press)
    const int anchor = textCursor().anchor();
    const bool extended = e->modifiers() & Qt::ShiftModifier && anchor > pressedRun_.start && anchor < pressedRun_.end;
    if (extended || onMathSource(pressedRun_, pos)) {
        mathPress_ = MathPress::Source;
        keepInSource();
    }
}

// The cursor, and what is selected, between the signs of the source pressed on
void NoteTextEdit::keepInSource()
{
    const auto run = pressedRun_;
    QTextCursor source(document());
    source.setPosition(run.start);
    source.setPosition(run.end, QTextCursor::KeepAnchor);
    const QString text = source.selectedText();
    const int signs = run.display ? 2 : 1;
    int before = 0, after = 0;
    while (before < signs && before < text.size() && text[before] == '$')
        ++before;
    while (after < signs && after < text.size() - before && text[text.size() - 1 - after] == '$')
        ++after;
    const int from = run.start + std::max(1, before), to = std::max(from, run.end - std::max(1, after));
    auto cursor = textCursor();
    const int anchor = std::clamp(cursor.anchor(), from, to), at = std::clamp(cursor.position(), from, to);
    if (anchor == cursor.anchor() && at == cursor.position())
        return;
    cursor.setPosition(anchor);
    cursor.setPosition(at, QTextCursor::KeepAnchor);
    setTextCursor(cursor);
}

void NoteTextEdit::releaseAtMath()
{
    if (mathPress_ == MathPress::None)
        return;
    if (mathPress_ == MathPress::Source) {
        mathPress_ = MathPress::None;
        if (runAtCursor())
            updateMathPreview();
        else
            cursorMoved();
        return;
    }
    // Done with the formula: what is selected goes from where it was pressed to where it was let
    // go; ending in the source, with all of the formula
    const int start = pressedRun_.start, end = pressedRun_.end;
    auto cursor = textCursor();
    int anchor = cursor.anchor(), at = cursor.position();
    if (mathPress_ == MathPress::Preview)
        anchor = at = end;
    auto within = [&](int p) { return p > start && p < end; };
    if (within(at))
        at = anchor >= end ? start : end;
    if (within(anchor))
        anchor = at <= start ? start : end;
    cursor.setPosition(at);
    setTextCursor(cursor);
    mathPress_ = MathPress::None;
    const bool one = mathRuns().size() == 1;
    const int length = document()->characterCount();
    commitMathEdits(true);
    if (anchor != at && one) {
        const int now = document()->characterCount();
        auto moved = [&](int p) { return std::clamp(p <= start ? p : p + now - length, 0, now - 1); };
        cursor = textCursor();
        cursor.setPosition(moved(anchor));
        cursor.setPosition(moved(at), QTextCursor::KeepAnchor);
        setTextCursor(cursor);
    }
    cursorMoved();
}

void NoteTextEdit::contextMenuEvent(QContextMenuEvent* e)
{
    std::unique_ptr<QMenu> menu(createStandardContextMenu(e->pos()));
    for (auto* a : menu->actions()) {  // Undo and Redo: a change made elsewhere too
        bool undo = a->objectName() == "edit-undo";
        if ((undo || a->objectName() == "edit-redo") && !isReadOnly() && a->isEnabled() && textCursor().hasSelection() && !runAtCursor()) {
            a->disconnect(SIGNAL(triggered(bool)));
            connect(a, &QAction::triggered, this, [this, undo] { undoSelected(undo); });
        }
        if ((undo || a->objectName() == "edit-redo") && !isReadOnly() && !a->isEnabled() && canStepBeyond &&
            canStepBeyond(undo)) {
            a->setEnabled(true);
            connect(a, &QAction::triggered, this, [this, undo] {
                if (stepBeyond)
                    stepBeyond(undo);
            });
        }
    }
    const auto parts = formulaParts();
    if (!parts.empty() && !isReadOnly())
        for (auto* a : menu->actions())  // (Qt's would take the whole formulas)
            if (const bool cut = a->objectName() == "edit-cut"; cut || a->objectName() == "edit-delete") {
                a->disconnect(SIGNAL(triggered(bool)));
                connect(a, &QAction::triggered, this, [this, cut] {
                    if (cut)
                        copy();
                    removeFormulaParts();
                });
            }
    auto math = mathAt(e->pos());
    auto* first = menu->actions().isEmpty() ? nullptr : menu->actions().first();
    if (canGoBack()) {
        auto* back = new QAction(tr("Back to Where the Link Was") + "\t" + QKeySequence(Qt::CTRL | Qt::Key_Left).toString(QKeySequence::NativeText), menu.get());
        connect(back, &QAction::triggered, this, [this] { goBack(); });
        menu->insertAction(first, back);
        menu->insertSeparator(first);
    }
    if (!math.isNull()) {
        QString latex;
        parseMathResourceName(math.charFormat().toImageFormat().name(), &latex, nullptr);
        for (auto& one : parts)
            if (one.at == math.selectionStart())
                latex = MathParts(latex).copied(one.part);  // (what is selected of it)
        auto* editAct = new QAction(tr("Edit Formula"), menu.get());
        connect(editAct, &QAction::triggered, this, [this, math] { editMathInPlace(math); });
        auto* dialogAct = new QAction(tr("Formula Editor…"), menu.get());
        connect(dialogAct, &QAction::triggered, this, [this, math] { editMathInDialog(math); });
        auto* copyAct = new QAction(tr("Copy LaTeX"), menu.get());
        connect(copyAct, &QAction::triggered, this, [latex] { QApplication::clipboard()->setText(latex); });
        for (auto* a : {editAct, dialogAct, copyAct})
            menu->insertAction(first, a);
        QString whole;
        bool display = false;
        if (parseMathResourceName(math.charFormat().toImageFormat().name(), &whole, &display) && canHaveNumber(math.block()) && !isReadOnly()) {
            auto* number = new QAction(tr("Number"), menu.get());
            number->setCheckable(true);
            number->setChecked(readFormulaTag(ss(whole)).tagged);
            connect(number, &QAction::triggered, this, [this, at = math.selectionStart()](bool on) { numberFormula(at, on); });
            menu->insertAction(first, number);
            auto* reference = new QAction(tr("Copy Reference"), menu.get());
            connect(reference, &QAction::triggered, this, [this, math] { copyReference(committed(math).selectionStart()); });
            menu->insertAction(first, reference);
        }
        menu->insertSeparator(first);
    }
    if (!isReadOnly()) {
        menu->addSeparator();
        menu->addAction(tr("Insert Inline Formula"), this, [this] { insertMath(false); });
        menu->addAction(tr("Insert Display Formula"), this, [this] { insertMath(true); });
        // (where the click was, unless it was on what is selected: the text cursor may be far away)
        auto here = [this, clicked = cursorForPosition(e->pos())] {
            if (const auto c = textCursor(); !(c.hasSelection() && clicked.position() >= c.selectionStart() && clicked.position() <= c.selectionEnd()) && !runAtCursor())
                setTextCursor(clicked);
        };
        auto* refer = menu->addMenu(tr("Refer to a Formula"));
        connect(refer, &QMenu::aboutToShow, this, [this, refer, here] { fillFormulas(refer, here); });
        auto* headings = menu->addMenu(tr("Link to a Heading"));
        connect(headings, &QMenu::aboutToShow, this, [this, headings, here] { fillHeadings(headings, here); });
        auto at = cursorForPosition(e->pos());
        if (auto* table = at.currentTable()) {
            auto* t = menu->addMenu(tr("Table"));
            bool header = table->cellAt(at).row() < table->format().headerRowCount();
            auto add = [&](const QString& text, TableEdit edit, bool enabled = true) {
                t->addAction(text, this, [this, at, edit] { editTable(at, edit); })->setEnabled(enabled);
            };
            add(tr("Insert Row Above"), TableEdit::RowAbove, !header);
            add(tr("Insert Row Below"), TableEdit::RowBelow);
            add(tr("Insert Column Left"), TableEdit::ColumnLeft);
            add(tr("Insert Column Right"), TableEdit::ColumnRight);
            t->addSeparator();
            add(tr("Delete Row"), TableEdit::DeleteRow, !header);
            add(tr("Delete Column"), TableEdit::DeleteColumn);
            add(tr("Delete Table"), TableEdit::DeleteTable);
        } else if (!textCursor().currentTable()) {
            menu->addAction(tr("Insert Table"), this, [this, at] { insertTable(at); });
        }
    }
    menu->exec(e->globalPos());
}

// A picture the note has not got (its own are added as resources) is not read from a file:
// QTextDocument reads any local path an <img> names, and notes come from others in a group
// (one naming /dev/zero took the app down). Other names, web addresses, it does not read.
QVariant NoteTextEdit::loadResource(int type, const QUrl& name)
{
    if (name.isLocalFile() || name.isRelative())
        return QByteArray();  // (not nothing: given nothing, QTextDocument reads the file)
    return QTextEdit::loadResource(type, name);
}

// Copied or dragged out of a note. Another note gets the selection as it was; other
// programs get formulas as their LaTeX ($…$, $$…$$ on a line of its own) and pictures as
// "[image]", in text and in Zotero's HTML; a picture selected alone is copied as a picture.
QMimeData* NoteTextEdit::createMimeDataFromSelection() const
{
    auto cursor = textCursor();
    std::unique_ptr<QMimeData> qt(QTextEdit::createMimeDataFromSelection());
    if (!cursor.hasSelection())
        return qt.release();
    auto* data = new QMimeData;
    data->setData(kNoteFragmentMime, qt->html().toUtf8());
    QTextCursor one(document());
    one.setPosition(cursor.selectionEnd());
    auto f = one.charFormat();
    if (cursor.selectionEnd() - cursor.selectionStart() == 1 && f.isImageFormat() &&
        !parseMathResourceName(f.toImageFormat().name(), nullptr, nullptr)) {
        auto image = document()->resource(QTextDocument::ImageResource, QUrl(f.toImageFormat().name())).value<QImage>();
        if (!image.isNull()) {
            data->setImageData(image);
            return data;
        }
    }
    QTextDocument copy;
    QTextCursor(&copy).insertFragment(cursor.selection());
    // Out of a list, Qt puts an empty line before it. What is of one line is words, not an item of a
    // list: pasted, it stays in the line.
    QTextCursor from(document()), to(document());
    from.setPosition(cursor.selectionStart());
    to.setPosition(cursor.selectionEnd());
    const bool emptyFirst = !cursor.hasComplexSelection() && copy.blockCount() > 1 && copy.begin().length() <= 1 && !from.atBlockEnd() &&
                            from.block().textList();
    if (emptyFirst && from.block() == to.block()) {
        QTextCursor c(&copy);
        c.movePosition(QTextCursor::NextBlock, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        if (auto* list = c.currentList())
            list->remove(c.block());
        c.setBlockFormat(QTextBlockFormat());
    }
    // of a formula selected in part, that part: in the line, unless it is lines itself
    const auto parts = formulaParts();
    const bool alone = cursor.selectionEnd() - cursor.selectionStart() == 1;
    // (the first thing there or the last, wherever that is: out of a list, an empty line is before it)
    std::vector<int> things;
    if (!parts.empty())
        for (int i = 0; i < copy.characterCount(); ++i)
            if (copy.characterAt(i) == QChar::ObjectReplacementCharacter)
                things.push_back(i);
    for (auto& part : parts) {
        if (things.empty())
            break;
        QTextCursor sign(&copy);
        sign.setPosition(part.at == cursor.selectionStart() ? things.front() : things.back());
        sign.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        QString latex;
        bool display = false;
        QTextCursor there(document());
        there.setPosition(part.at + 1);
        if (sign.charFormat().toImageFormat().name() != there.charFormat().toImageFormat().name() ||
            !parseMathResourceName(sign.charFormat().toImageFormat().name(), &latex, &display))
            continue;
        bool lines = false;
        const auto copied = MathParts(latex).copied(part.part, &lines);
        sign.insertImage(mathFormat(copied, lines || (display && !alone), sign.charFormat()));
    }
    if (alone && !parts.empty() && !things.empty())  // (not in the middle of a line, as a formula by itself is)
        if (const auto block = copy.findBlock(things.front()); block.blockFormat().alignment() & Qt::AlignHCenter) {
            auto f = block.blockFormat();
            f.setAlignment(Qt::AlignLeft);
            QTextCursor(block).setBlockFormat(f);
        }
    markForCopy(&copy);
    data->setData(kNoteFragmentMime, QTextDocumentFragment(&copy).toHtml().toUtf8());
    if (cursor.hasComplexSelection() && cursor.currentTable()) {
        // cells of a table: a header row only if the header row is among them
        int row0, rows, col0, cols;
        cursor.selectedTableCells(&row0, &rows, &col0, &cols);
        int header = std::clamp(cursor.currentTable()->format().headerRowCount() - row0, 0, rows);
        for (auto* frame : copy.rootFrame()->childFrames())
            if (auto* table = qobject_cast<QTextTable*>(frame)) {
                auto tf = table->format();
                tf.setHeaderRowCount(header);
                table->setFormat(tf);
            }
        data->setData(kNoteFragmentMime, QTextDocumentFragment(&copy).toHtml().toUtf8());
    }
    auto lineOf = [](const QTextBlock& block, bool fromStart) {
        QString line;
        // a heading copied from its start is "## …" in text, by its level, as in Markdown
        if (int level = block.blockFormat().headingLevel(); level > 0 && fromStart)
            line = QString(std::min(level, 6), '#') + ' ';
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            auto fragment = it.fragment();
            auto format = fragment.charFormat();
            QString latex;
            bool display = false;
            if (!format.isImageFormat())
                line += fragment.text();
            else if (parseMathResourceName(format.toImageFormat().name(), &latex, &display))
                line += display ? "$$" + latex + "$$" : "$" + latex + "$";
            else
                line += QString("[image]").repeated(fragment.length());
        }
        line.replace(QChar::Nbsp, ' ');
        return line;
    };
    // a table as a Markdown table: its first row the header, the delimiter row as aligned
    auto tableLines = [&](QTextTable* table) {
        QStringList rows;
        for (int r = 0; r < table->rows(); ++r) {
            QStringList cells, delimiters;
            for (int c = 0; c < table->columns(); ++c) {
                auto cell = table->cellAt(r, c);
                QStringList parts;
                for (auto it = cell.begin(); !it.atEnd(); ++it)
                    if (it.currentBlock().isValid())
                        parts << lineOf(it.currentBlock(), false);
                cells << parts.join(' ').replace(QChar::LineSeparator, ' ').replace('|', "\\|");
                auto align = cell.firstCursorPosition().blockFormat().alignment();
                delimiters << ((align & Qt::AlignHCenter) ? ":-:" : (align & Qt::AlignRight) ? "--:" : "---");
            }
            rows << "| " + cells.join(" | ") + " |";
            if (r == 0)
                rows << "| " + delimiters.join(" | ") + " |";
        }
        return rows;
    };
    QStringList lines;
    bool fromStart = from.atBlockStart();
    for (auto it = copy.rootFrame()->begin(); !it.atEnd(); ++it, fromStart = true) {
        if (auto* table = qobject_cast<QTextTable*>(it.currentFrame()))
            lines << tableLines(table);
        else if (it.currentBlock().isValid())
            lines << lineOf(it.currentBlock(), fromStart).replace(QChar::LineSeparator, '\n');
    }
    if (emptyFirst && from.block() != to.block() && !lines.isEmpty() && lines.front().isEmpty())
        lines.removeFirst();
    data->setText(lines.join('\n'));
    // a whole page that says its encoding: macOS (Notes, TextEdit) reads HTML that does not
    // as Latin-1, and Chinese became "ä¸­æ–‡"
    static const QRegularExpression picture(R"(<img\b[^>]*>)");
    data->setHtml("<html><head><meta charset=\"utf-8\"></head><body>" + documentToNoteHtml(&copy).replace(picture, "[image]") +
                  "</body></html>");
    return data;
}

bool NoteTextEdit::picturesOnly(const QMimeData* source) const
{
    bool fromNote = source->hasFormat(kNoteFragmentMime);
    if (storeImage && source->hasImage() && !fromNote)
        return true;
    if (storeImage && source->hasUrls())
        for (auto& url : source->urls())
            if (url.isLocalFile() && !QImageReader::imageFormat(url.toLocalFile()).isEmpty())
                return true;
    if (!fromNote)
        return false;
    QTextDocument copied;
    copied.setHtml(QString::fromUtf8(source->data(kNoteFragmentMime)));
    return copied.blockCount() == 1 && !pictureRow(copied.begin()).empty();
}

bool NoteTextEdit::canInsertFromMimeData(const QMimeData* source) const
{
    return source->hasFormat(kNoteFragmentMime) || (storeImage && source->hasImage()) ||
           QTextEdit::canInsertFromMimeData(source);
}

void NoteTextEdit::insertFromMimeData(const QMimeData* source)
{
    if (!isReadOnly() && !formulaParts().empty()) {  // (in place of what is selected of them)
        if (insideFormula() && source->hasText())
            openFormulaPart();
        else
            removeFormulaParts();
    }
    // Into a formula being typed, text is its LaTeX (without $ signs of its own); into an
    // empty one, just opened with $$, the formula is done at once. Pictures are not: put after
    // it (placePictures), with what came with them.
    bool pictures = false;
    if (runAtCursor() && source->hasFormat(kNoteFragmentMime)) {
        QTextDocument copied;
        copied.setHtml(QString::fromUtf8(source->data(kNoteFragmentMime)));
        for (auto block = copied.begin(); block.isValid() && !pictures; block = block.next())
            for (auto it = block.begin(); !it.atEnd() && !pictures; ++it)
                pictures = isPicture(it.fragment().charFormat());
        if (auto run = runAtCursor(); pictures && run && !isReadOnly())
            leaveMath(*run, false);
    }
    if (auto run = runAtCursor(); run && source->hasText() && !isReadOnly()) {
        QTextCursor whole(document());
        whole.setPosition(run->start);
        whole.setPosition(run->end, QTextCursor::KeepAnchor);
        bool empty = stripDelimiters(whole.selectedText(), run->display).isEmpty();
        static const QRegularExpression lineBreaks(R"(\s*[\r\n]+\s*)");
        QString latex = source->text().replace(lineBreaks, " ").trimmed();
        while (latex.startsWith('$'))
            latex.remove(0, 1);
        while (latex.endsWith('$') && !latex.endsWith("\\$"))
            latex.chop(1);
        QTextCursor inside(document());
        inside.setPosition(run->start + 1);
        auto cursor = textCursor();
        cursor.insertText(latex.trimmed(), inside.charFormat());
        setTextCursor(cursor);
        if (empty && !latex.trimmed().isEmpty())
            if (auto now = runAtCursor())
                leaveMath(*now, now->display);
        return;
    }
    bool fromNote = source->hasFormat(kNoteFragmentMime);
    if (storeImage && source->hasImage() && !fromNote) {
        auto image = qvariant_cast<QImage>(source->imageData());
        if (!image.isNull()) {
            insertPictures({image});  // (shown small; in a line of pictures, or of its own)
            return;
        }
    }
    if (storeImage && source->hasUrls()) {  // pictures dropped or pasted together: one row
        QList<QImage> images;
        QStringList others;
        for (auto& url : source->urls()) {
            QImage image;
            if (url.isLocalFile() && !QImageReader::imageFormat(url.toLocalFile()).isEmpty())
                image = QImage(url.toLocalFile());
            if (!image.isNull())
                images << image;
            else
                others << url.toString();
        }
        if (!images.isEmpty()) {
            UndoStep step(this);  // (one step to undo)
            insertPictures(images);
            if (!others.isEmpty()) {  // (other files with them: their addresses, under them)
                caretForText();
                insertPlainText(others.join('\n'));
            }
            return;
        }  // (links, other files, pictures that cannot be read: as text)
    }
    // copied in a note: pictures of another note there are this note's own copies; pictures
    // alone are put as other pictures pasted
    QTextDocument copied;
    if (fromNote) {
        copied.setHtml(QString::fromUtf8(source->data(kNoteFragmentMime)));
        dropKnownNames(&copied, document());
        readCopy(&copied);  // (marked when copied: see createMimeDataFromSelection, markForCopy)
        adoptPictures(&copied, source);
        if (copied.blockCount() == 1 && !pictureRow(copied.begin()).empty()) {
            QList<QTextImageFormat> pictures;
            for (auto it = copied.begin().begin(); !it.atEnd(); ++it)
                for (int i = 0; i < it.fragment().length(); ++i)
                    pictures << it.fragment().charFormat().toImageFormat();
            placePictures(pictures);
            return;
        }
    }
    // text at pictures (one picked, or the cursor in a line of them, from the context menu
    // too): on a line of its own, as typed text; it and its line one step to undo (nothing
    // there: no line)
    bool something = !source->text().isEmpty() || (fromNote && !copied.isEmpty()) ||
                     (source->hasHtml() && !QTextDocumentFragment::fromHtml(source->html()).isEmpty());
    if (isReadOnly() || !something)
        return;
    bool made = caretForText();
    UndoStep step(this, made);
    CaptionKept caption(this);
    // a link to something in a library alone (as ournotes-cli link prints it): its words, linked
    if (auto text = source->text().trimmed();
        !fromNote && !source->hasHtml() && describeLink && text.startsWith(kItemLinkPrefix.data(), Qt::CaseInsensitive) &&
        !text.contains(QRegularExpression("\\s"))) {
        if (auto words = describeLink(text).first; !words.isEmpty()) {
            insertLink(words, text);
            return;
        }
    }
    // Markdown, or text with LaTeX in it: formulas, formatting and lines as such
    bool markdown = markdown_ && looksLikeMarkdown(source->text());
    if (!fromNote && !source->hasHtml() && source->hasText() && !markdown &&
        latexInText().match(source->text()).hasMatch()) {
        insertTextWithFormulas(source->text());
        return;
    }
    if (!fromNote && !source->hasHtml() && source->hasText() && markdown) {
        QTextDocument pasted;
        readText(source->text(), markdown, &pasted);
        noParagraphSpacing(&pasted);
        auto cursor = textCursor();
        bool emptyLine = cursor.block().length() <= 1;
        int at = cursor.position();
        cursor.beginEditBlock();
        cursor.insertFragment(QTextDocumentFragment(&pasted));
        // the first paragraph went into this one, which kept its own format (a caption stays one,
        // its text a caption's)
        if (auto block = document()->findBlock(at); block.blockFormat().hasProperty(kCaptionProperty)) {
            setCaption(block, true);
        } else if (emptyLine) {
            QTextCursor first(document());
            first.setPosition(at);
            first.setBlockFormat(pasted.begin().blockFormat());
        }
        cursor.endEditBlock();
        setTextCursor(cursor);
        return;
    }
    // keep pasted rich text but not foreign fonts and sizes; relative sizes (headings)
    // follow the note's text size. From another program, Zotero's formulas and LaTeX
    // written in the text become formulas; from a note, it is as it was.
    if (fromNote || source->hasHtml()) {
        QTextDocument other;
        QTextDocument& tmp = fromNote ? copied : other;  // (copied in a note: read already)
        if (!fromNote) {
            tmp.setHtml(tableHeadersForEditor(mathMarkupToImages(source->html())));
            formulasFromText(&tmp);
        }
        asNote(&tmp, !fromNote, palette().color(QPalette::Base), palette().link().color());
        // a copy beginning with pictures, or ending with a caption (a figure): on lines of its
        // own, the line it goes into split there (its text not in the figure's lines), its
        // first line as it was
        auto figure = [&] {
            return tmp.blockCount() > 1 &&
                   (!pictureRow(tmp.begin()).empty() || tmp.lastBlock().blockFormat().hasProperty(kCaptionProperty));
        };
        // (an empty line at its start or end, as a selection takes it: not part of it; but not
        // one beside a table, as a document has after one: a selection up to it took the whole
        // table out, and one before a table could not be taken out, again and again)
        auto besideTable = [&](const QTextBlock& block, const QTextBlock& other) {
            return tmp.frameAt(block.position()) != tmp.frameAt(other.position());
        };
        if (figure()) {
            for (QTextCursor edge(&tmp); tmp.blockCount() > 1 && tmp.lastBlock().length() <= 1 &&
                                         !besideTable(tmp.lastBlock(), tmp.lastBlock().previous());) {
                int blocks = tmp.blockCount();
                edge.setPosition(tmp.lastBlock().position() - 1);
                edge.setPosition(tmp.lastBlock().position(), QTextCursor::KeepAnchor);
                edge.removeSelectedText();
                if (tmp.blockCount() == blocks)
                    break;
            }
            for (QTextCursor edge(&tmp); tmp.blockCount() > 1 && tmp.begin().length() <= 1 &&
                                         !besideTable(tmp.begin(), tmp.begin().next());) {
                int blocks = tmp.blockCount();
                auto next = tmp.begin().next().blockFormat();
                edge.setPosition(0);
                edge.deleteChar();
                edge.setBlockFormat(next);
                if (tmp.blockCount() == blocks)
                    break;
            }
        }
        if (figure() && QTextCursor(textCursor()).currentTable()) {  // (a cell: one line saved, no captions)
            for (auto block = tmp.begin(); block.isValid(); block = block.next())
                if (block.blockFormat().hasProperty(kCaptionProperty))
                    setCaption(block, false);
        } else if (figure()) {
            caption.caption = -1;  // (its caption one)
            auto c = textCursor();
            if (c.hasSelection()) {
                c.removeSelectedText();
                setTextCursor(c);
                caretForText();  // (beside pictures: under them and their caption, or above)
                c = textCursor();
            }
            if (c.block().blockFormat().hasProperty(kCaptionProperty))  // (in a caption: under it)
                c.movePosition(QTextCursor::EndOfBlock);
            if (c.block().length() > 1) {
                if (c.atBlockStart()) {
                    c.insertBlock();
                    c.movePosition(QTextCursor::PreviousBlock);
                } else if (c.atBlockEnd()) {
                    c.insertBlock(QTextBlockFormat(), QTextCharFormat());
                } else {
                    c.insertBlock();
                    c.insertBlock();
                    c.movePosition(QTextCursor::PreviousBlock);
                }
            }
            int at = c.position();
            auto first = tmp.begin().blockFormat();
            first.clearProperty(QTextFormat::ObjectIndex);  // (a list of that document's)
            c.insertFragment(QTextDocumentFragment(&tmp));
            QTextCursor(document()->findBlock(at)).setBlockFormat(first);
            setTextCursor(c);
            return;
        }
        textCursor().insertFragment(QTextDocumentFragment(&tmp));
        return;
    }
    // after a picture or a formula, text is text: Qt's plain text takes the format of what is
    // before it (a selection taken away first: of what is before that), and was saved as more
    // of them
    auto c = textCursor();
    if (c.hasSelection()) {
        c.removeSelectedText();
        setTextCursor(c);
    }
    if (c.charFormat().objectType() != QTextFormat::NoObject) {
        c.setCharFormat(textFormatOf(c.charFormat()));
        setTextCursor(c);
    }
    QTextEdit::insertFromMimeData(source);
}

void NoteTextEdit::mouseReleaseEvent(QMouseEvent* e)
{
    struct Then {
        NoteTextEdit* edit;
        ~Then() { edit->finishLine(); }
    } then{this};
    if (pictureMouseRelease(e)) {
        releaseAtMath();
        return;
    }
    if (mathPress_ == MathPress::Preview) {
        releaseAtMath();
        return;
    }
    auto href = anchorAt(e->pos());
    if (!href.isEmpty() && (e->modifiers() & Qt::ControlModifier || isReadOnly())) {
        releaseAtMath();
        openLink(href);
        return;
    }
    // a link to something in a library: a click opens it (not one ending a selection)
    if (href.startsWith(kItemLinkPrefix.data(), Qt::CaseInsensitive) && e->button() == Qt::LeftButton &&
        !(e->modifiers() & Qt::ShiftModifier) && (e->position().toPoint() - pressPos_).manhattanLength() < 4) {
        QTextEdit::mouseReleaseEvent(e);
        releaseAtMath();
        QTimer::singleShot(0, this, [this, href] { openLink(href); });  // (once this click is done)
        return;
    }
    // a click (not a drag) on a formula opens it for editing right here: on one that was there
    // when the button went down, not on the one that this click has just closed
    selectTo(e->position().toPoint());
    const bool dragged = std::exchange(selecting_, false) && selectedFar_ && e->button() == Qt::LeftButton;
    // (in one formula, passing nothing of it: a click whose hand slipped)
    const bool slipped = dragged && partsFrom_ && partsTo_ && partsFrom_->position() == partsTo_->position();
    const bool click = e->button() == Qt::LeftButton && mathPress_ != MathPress::Source && !(dragged && textCursor().hasSelection()) &&
                       (slipped || (e->position().toPoint() - pressPos_).manhattanLength() < 4);
    auto math = click ? mathAt(e->position().toPoint()) : QTextCursor();
    QTextEdit::mouseReleaseEvent(e);
    const bool another = mathPress_ == MathPress::Beside;
    // (formulas after the one that is done now are not where they were)
    int clicked = math.isNull() ? -1 : math.selectionStart();
    const int start = pressedRun_.start, length = document()->characterCount();
    releaseAtMath();
    if (another) {
        const int longer = document()->characterCount() - length;
        for (int* at : {&clicked, partsFrom_ ? &partsFrom_->at : nullptr, partsTo_ ? &partsTo_->at : nullptr})
            if (at && *at >= start)
                *at += longer;
        if (clicked >= 0) {
            math.setPosition(std::clamp(clicked, 0, document()->characterCount() - 1));
            math.movePosition(QTextCursor::NextCharacter, QTextCursor::KeepAnchor);
        }
    }
    if (another && dragged && textCursor().hasSelection())
        selectParts();
    if (click) {
        if (!math.isNull())
            editMathInPlace(math);
        else
            reopenEmptyMath();
    }
}

void NoteTextEdit::insertLink(const QString& words, const QString& url)
{
    auto c = textCursor();
    auto plain = withoutLink(textFormatOf(c.charFormat()));  // (after a picture or a formula: text)
    auto linked = plain;
    linked.setAnchor(true);
    linked.setAnchorHref(url);
    linked.setFontUnderline(true);
    linked.setForeground(palette().link());
    c.insertText(words, linked);
    setTextCursor(c);
    setCurrentCharFormat(plain);  // (what is typed next is not linked)
}

void NoteTextEdit::mouseMoveEvent(QMouseEvent* e)
{
    if (pictureMouseMove(e))
        return;
    if (!(e->buttons() & Qt::LeftButton))
        releaseAtMath();  // (let go elsewhere)
    if (mathPress_ == MathPress::Preview)
        return;
    auto href = anchorAt(e->pos());
    bool reference = href.startsWith(kItemLinkPrefix.data(), Qt::CaseInsensitive);
    bool overLink = !href.isEmpty() && (e->modifiers() & Qt::ControlModifier || reference);
    const bool overPreview = preview_->isVisible() && preview_->geometry().contains(e->position().toPoint());
    bool overMath = !isReadOnly() && !overPreview && mathPress_ == MathPress::None && !(e->buttons() & Qt::LeftButton) &&
                    !mathAt(e->pos()).isNull();
    viewport()->setCursor(overLink || overMath ? Qt::PointingHandCursor : Qt::IBeamCursor);
    if (overMath) {
        viewport()->setToolTip(tr("Click to edit the formula, drag to select some of it"));
    } else if (reference) {
        if (isPlaceHere(document(), href)) {
            viewport()->setToolTip(placeOfLink(document(), href) < 0 ? tr("Not in the note any more") : tr("Click to go there (%1 leads back)").arg(QKeySequence(Qt::CTRL | Qt::Key_Left).toString(QKeySequence::NativeText)));
        } else {
            auto opens = describeLink ? describeLink(href).second : QString();
            viewport()->setToolTip(opens.isEmpty() ? tr("Not in your libraries") : asPlainText(tr("Click to open %1").arg(opens)));
        }
    } else {
        viewport()->setToolTip({});
    }
    QTextEdit::mouseMoveEvent(e);
    if (e->buttons() & Qt::LeftButton)
        selectTo(e->position().toPoint());
}

// --- NoteEditor ---------------------------------------------------------------------------

namespace {

class Hairline : public QWidget {
public:
    explicit Hairline(QWidget* parent) : QWidget(parent) { setFixedHeight(1); }

protected:
    void paintEvent(QPaintEvent*) override { QPainter(this).fillRect(rect(), colors().border); }
};

} // namespace

static void saveConfig()
{
    try {
        AppContext::get().config().save();
    } catch (const std::exception&) {
    }
}

NoteEditor::NoteEditor(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    toolbar_ = new WrapToolBar(this);  // wraps onto more rows when the pane is narrow
    edit_ = new NoteTextEdit(this);
    edit_->setAcceptRichText(true);
    edit_->setPlaceholderText(tr("Write a note…"));
    edit_->storeImage = [this](const QImage& img) { return storeImage(img); };
    edit_->loadPicture = [this](const QString& name) -> QImage {  // (another note's, in this library or another)
        if (!name.startsWith("attachment:"))
            return {};
        auto& lib = AppContext::get().library();
        auto key = ss(name.mid(11));
        std::vector<int64_t> ids{libraryId_};
        for (auto& info : lib.libraries())
            if (info.id != libraryId_)
                ids.push_back(info.id);
        for (auto id : ids)
            if (auto att = lib.item(id, key)) {
                auto path = lib.attachmentFile(id, *att);
                return path.empty() ? QImage() : QImage(qpath(path));
            }
        return {};
    };
    edit_->openPicture = [this](const QString& name) {  // in the program the system has for it
        if (!name.startsWith("attachment:")) {
            QUrl url(name);
            if (url.scheme() == "http" || url.scheme() == "https" || url.isLocalFile())
                QDesktopServices::openUrl(url);
            return;
        }
        auto& lib = AppContext::get().library();
        if (auto att = lib.item(libraryId_, ss(name.mid(11)))) {
            auto path = lib.attachmentFile(libraryId_, *att);
            if (!path.empty())
                QDesktopServices::openUrl(QUrl::fromLocalFile(qpath(path)));
        }
    };
    edit_->describeLink = [this](const QString& url) -> std::pair<QString, QString> {
        auto& lib = AppContext::get().library();
        auto link = parseItemLink(ss(url));
        auto target = link ? linkTarget(lib, *link) : std::nullopt;
        if (!target)
            return {};
        try {
            int64_t id = target->libraryId;
            bool annotation = !link->annotation.empty() && lib.item(id, link->annotation);
            if (const auto words = wordsOfPlace(edit_->document(), url); !words.isEmpty())  // (a formula, a heading of a note)
                return {words, tr("%1 in “%2”").arg(words, qs(noteTitle(jstr(target->item, "note"))))};
            auto ref = referenceTo(lib, id, annotation ? link->annotation : link->key, link->page, {}, link->rect);
            // what it opens: a note by its title, a PDF (an annotation in it) by its item's
            auto titled = target->item;
            for (int up = 0; up < 2 && jstr(titled, "itemType") != "note" && !jstr(titled, "parentItem").empty(); ++up)
                if (auto parent = lib.item(id, jstr(titled, "parentItem")))
                    titled = *parent;
            auto title = jstr(titled, "itemType") == "note" ? qs(noteTitle(jstr(titled, "note"))) : jqs(titled, "title");
            if (link->page > 0)
                title = tr("“%1”, page %2").arg(title).arg(link->page);
            else
                title = "“" + title + "”";
            return {qs(ref.text), title};
        } catch (const std::exception&) {
            return {};
        }
    };
    edit_->setMarkdownShortcuts(true);
    edit_->markdownBlock = [this](const QString& kind) {
        if (kind.startsWith("heading"))
            setHeading(kind.mid(7).toInt());
        else if (kind == "bullet" || kind == "numbered")
            toggleList(kind == "numbered");
        else if (kind == "quote" && edit_->textCursor().blockFormat().leftMargin() < 20)
            toggleQuote();
        updateToolbar();
    };
    edit_->document()->setDocumentMargin(14);
    edit_->document()->setDefaultStyleSheet(noteStyleSheet());
    layout->addWidget(toolbar_);
    layout->addWidget(new Hairline(this));
    // (the outline as it is with the width there is now, before the note gets the rest: set after
    // it, as the editor is resized, all of the text was laid out twice)
    struct Row : QHBoxLayout {
        std::function<bool(int)> before;  // (true: something changed)
        void setGeometry(const QRect& r) override
        {
            if (before(r.width()))
                invalidate();
            QHBoxLayout::setGeometry(r);
        }
    };
    auto* row = new Row;
    row->before = [this](int width) { return fitOutline(width); };
    row->setSpacing(0);
    outline_ = new NoteOutline(edit_, this);
    outline_->hide();
    row->addWidget(outline_);
    row->addWidget(edit_, 1);
    layout->addLayout(row, 1);
    connect(outline_, &NoteOutline::headingsChanged, this, &NoteEditor::showOutline);
    buildFindBar();
    layout->addWidget(findBar_);
    edit_->findRequested = [this] { openFind(); };

    buildToolbar();
    edit_->zoomBy = [this](int steps) { zoomBy(steps); };
    baseFont_ = edit_->font();
    defaultZoom_ = defaultZoom();
    setZoom(defaultZoom_);
    connect(&AppContext::get(), &AppContext::appearanceChanged, this, [this] {
        if (int d = defaultZoom(); d != defaultZoom_) {  // the default was changed: every note without a size of its own follows
            defaultZoom_ = d;
            if (!zoomOf(key_))
                setZoom(d);
        }
    });

    zoomTimer_.setSingleShot(true);
    zoomTimer_.setInterval(700);
    connect(&zoomTimer_, &QTimer::timeout, this, [] { saveConfig(); });
    placeTimer_.setSingleShot(true);
    placeTimer_.setInterval(1500);  // (as a PDF's page)
    connect(&placeTimer_, &QTimer::timeout, this, &NoteEditor::keepPlace);
    connect(edit_->verticalScrollBar(), &QScrollBar::valueChanged, this, [this] {
        if (!edit_->isStaying())
            moved();
    });
    edit_->wentTo = [this] { moved(); };
    saveTimer_.setSingleShot(true);
    saveTimer_.setInterval(700);
    connect(&saveTimer_, &QTimer::timeout, this, &NoteEditor::save);
    connect(edit_->document(), &QTextDocument::contentsChanged, this, [this] {
        if (!loading_ && !key_.isEmpty() && !edit_->isInternalEdit()) {
            outsideRedo_.clear();  // (typed: a change undone is not brought back over it)
            saveTimer_.start();
        }
    });
    edit_->stepBeyond = [this](bool undo) { return stepOutside(undo); };
    edit_->canStepBeyond = [this](bool undo) { return !(undo ? outsideUndo_ : outsideRedo_).empty(); };
    connect(edit_, &QTextEdit::cursorPositionChanged, this, &NoteEditor::updateToolbar);
    connect(edit_, &QTextEdit::currentCharFormatChanged, this, &NoteEditor::updateToolbar);
    connect(&AppContext::get(), &AppContext::changed, this,
            [this](qint64 lib, const QString& type, const QString& action, const QStringList& keys) {
                // (0: every library, after a sync)
                if (key_.isEmpty() || (lib != libraryId_ && lib != 0) || (type != "item" && type != "*"))
                    return;
                if (type == "*" || keys.contains(key_)) {
                    if (action == "delete") {  // (here, by the user: not to be saved again)
                        saveTimer_.stop();
                        clear();
                        return;
                    }
                    if (!saveTimer_.isActive())
                        load(false);  // changed elsewhere (sync, another editor)
                }
            });
    setEnabled(false);
}

NoteEditor::~NoteEditor()
{
    flush();
    // (closed as a window, its text loses the focus only now: a formula under edit is drawn then,
    // and what is told of it would be in parts of this that are gone)
    disconnect(edit_, nullptr, this, nullptr);
    disconnect(edit_->document(), nullptr, this, nullptr);
}

// --- the toolbar ------------------------------------------------------------------------

namespace {

// How many columns and rows a new table has: the squares from the first one to the pointer
class TableSquares : public QWidget {
public:
    std::function<void(int columns, int rows)> chosen;
    explicit TableSquares(QWidget* parent) : QWidget(parent)
    {
        setMouseTracking(true);
        setObjectName("tableSquares");
        setAccessibleName(QObject::tr("Size of the table"));
    }
    QSize sizeHint() const override { return {kSide * kColumns + 2 * kRound, kSide * kRows + 2 * kRound + fontMetrics().height() + 4}; }

protected:
    static constexpr int kColumns = 7, kRows = 6, kSide = 22, kRound = 8;
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        auto& c = colors();
        for (int r = 0; r < kRows; ++r)
            for (int k = 0; k < kColumns; ++k) {
                const bool on = k < at_.x() && r < at_.y();
                p.setPen(on ? c.accent : c.border);
                p.setBrush(on ? c.tint : QColor(Qt::transparent));
                p.drawRoundedRect(QRectF(kRound + k * kSide + 2.5, kRound + r * kSide + 2.5, kSide - 5, kSide - 5), 3, 3);
            }
        p.setPen(c.soft);
        p.drawText(QRect(0, kRound + kRows * kSide, width(), height() - kRound - kRows * kSide), Qt::AlignCenter,
                   at_.isNull() ? QObject::tr("Table") : QString::fromUtf8("%1 \u00d7 %2").arg(at_.x()).arg(at_.y()));
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        const QPoint at(std::clamp((e->pos().x() - kRound) / kSide + 1, 1, kColumns), std::clamp((e->pos().y() - kRound) / kSide + 1, 1, kRows));
        if (std::exchange(at_, at) != at)
            update();
    }
    void leaveEvent(QEvent*) override
    {
        at_ = {};
        update();
    }
    void mouseReleaseEvent(QMouseEvent* e) override
    {
        mouseMoveEvent(e);
        if (chosen)
            chosen(at_.x(), at_.y());
    }

private:
    QPoint at_;
};

} // namespace

void NoteEditor::buildToolbar()
{
    toolbar_->setObjectName("noteToolbar");
    blockStyle_ = new QComboBox(this);
    blockStyle_->addItems({tr("Paragraph"), tr("Heading 1"), tr("Heading 2"), tr("Heading 3")});
    blockStyle_->setToolTip(tr("What the paragraph is (or type #, ##, ### and a space)"));
    blockStyle_->setFocusPolicy(Qt::NoFocus);
    connect(blockStyle_, &QComboBox::activated, this, [this](int i) { setHeading(i); });
    toolbar_->addWidget(blockStyle_);

    auto shortcutTip = [](const QString& tip, const QKeySequence& key) {
        return key.isEmpty() ? tip : tip + " (" + key.toString(QKeySequence::NativeText) + ")";
    };
    // (its shortcut works in the text too, not just on the toolbar)
    auto action = [&](const char* glyph, const QString& name, const QKeySequence& key, bool checkable, auto done) {
        auto* a = new QAction(glyphIcon(glyph), name, this);
        a->setToolTip(shortcutTip(name, key));
        a->setCheckable(checkable);
        a->setShortcut(key);
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        toolbar_->addAction(a);
        addAction(a);
        connect(a, &QAction::triggered, this, done);
        return a;
    };
    auto format = [&](const char* glyph, const QString& name, const QKeySequence& key, auto apply) {
        return action(glyph, name, key, true, [this, apply](bool on) {
            if (edit_->isReadOnly())
                return;
            QTextCharFormat f;
            apply(f, on);
            edit_->mergeCurrentCharFormat(f);
        });
    };
    boldAct_ = format("bold", tr("Bold"), QKeySequence::Bold, [](QTextCharFormat& f, bool on) { f.setFontWeight(on ? QFont::Bold : QFont::Normal); });
    italicAct_ = format("italic", tr("Italic"), QKeySequence::Italic, [](QTextCharFormat& f, bool on) { f.setFontItalic(on); });
    underlineAct_ = format("underline", tr("Underline"), QKeySequence::Underline, [](QTextCharFormat& f, bool on) { f.setFontUnderline(on); });
    strikeAct_ = format("strike", tr("Strikethrough"), QKeySequence(), [](QTextCharFormat& f, bool on) { f.setFontStrikeOut(on); });
    codeAct_ = action("code", tr("Code"), QKeySequence("Ctrl+E"), true, [this] { toggleCode(); });

    auto menuButton = [this](const char* glyph, const QString& tip, QMenu* menu) {
        auto* b = new QToolButton(this);
        b->setIcon(glyphIcon(glyph));
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        b->setPopupMode(QToolButton::InstantPopup);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        b->setMenu(menu);
        toolbar_->addWidget(b);
        return b;
    };
    auto* colorMenu = new QMenu(this);
    for (auto& c : schema::kAnnotationColors)
        colorMenu->addAction(colorIcon(c.hex), tr("Text: %1").arg(c.name), this, [this, hex = QString(c.hex)] { setTextColor(QColor(hex), false); });
    colorMenu->addSeparator();
    std::vector<QAction*> marks;
    for (auto& c : schema::kAnnotationColors)
        marks.push_back(colorMenu->addAction(colorIcon(c.hex, 14, false), tr("Highlight: %1").arg(c.name), this,
                                             [this, hex = QString(c.hex)] { setTextColor(QColor(hex), true); }));
    connect(colorMenu, &QMenu::aboutToShow, this, [this, marks] {  // (some of a formula has no such)
        const bool inside = edit_->insideFormula();
        for (auto* a : marks)
            a->setEnabled(!inside);
    });
    colorMenu->addSeparator();
    colorMenu->addAction(tr("Clear formatting"), this, &NoteEditor::clearFormatting);
    menuButton("colour", tr("Text and highlight colour"), colorMenu)->setObjectName("noteColour");

    toolbar_->addSeparator();
    action("contents", tr("Bulleted list"), QKeySequence("Ctrl+Shift+8"), false, [this] { toggleList(false); });
    action("numbers", tr("Numbered list"), QKeySequence("Ctrl+Shift+7"), false, [this] { toggleList(true); });
    action("quote", tr("Block quote"), QKeySequence("Ctrl+Shift+9"), false, [this] { toggleQuote(); });

    toolbar_->addSeparator();
    action("link", tr("Insert link"), QKeySequence("Ctrl+K"), false, [this] { insertLink(); });
    auto* mathMenu = new QMenu(this);
    mathMenu->addAction(tr("Inline Formula ($…$)"), this, [this] { edit_->insertMath(false); });
    mathMenu->addAction(tr("Display Formula ($$…$$)"), this, [this] { edit_->insertMath(true); });
    auto* nextLine = mathMenu->addAction(tr("Next Line of the Formula, Aligned at = (Ctrl+Enter)"), this, [this] { edit_->nextAlignedLine(); });
    mathMenu->addSeparator();
    auto* refer = mathMenu->addMenu(tr("Refer to a Formula"));
    connect(refer, &QMenu::aboutToShow, this, [this, refer] { edit_->fillFormulas(refer); });
    auto* numberAll = mathMenu->addAction(tr("Number All Formulas on Lines of Their Own"), this, [this] { edit_->numberFormulas(true); });
    auto* numberNone = mathMenu->addAction(tr("Remove the Numbers"), this, [this] { edit_->numberFormulas(false); });
    auto* numberNew = mathMenu->addAction(tr("Number New Formulas"), this, [](bool on) { setNumbersNewFormulas(on); });
    numberNew->setCheckable(true);
    connect(mathMenu, &QMenu::aboutToShow, this, [=] {
        const auto numbers = formulaNumbers(edit_->document());
        nextLine->setEnabled(edit_->writesFormula());
        numberAll->setEnabled(numbers.without > 0);
        numberNone->setEnabled(numbers.counted > 0);
        numberNew->setChecked(numbersNewFormulas());
    });
    menuButton("formula", tr("Insert formula: Ctrl+M inline, Ctrl+Shift+M display; or type $…$ / $$…$$"), mathMenu)->setObjectName("noteFormula");
    for (auto [key, display] : {std::pair{"Ctrl+M", false}, std::pair{"Ctrl+Shift+M", true}}) {
        auto* a = new QAction(this);
        a->setShortcut(QKeySequence(key));
        a->setShortcutContext(Qt::WidgetWithChildrenShortcut);
        connect(a, &QAction::triggered, this, [this, display = display] { edit_->insertMath(display); });
        addAction(a);
    }
    action("picture", tr("Insert pictures…"), QKeySequence(), false, [this] { choosePictures(); });
    auto* tableMenu = new QMenu(this);
    auto* squares = new TableSquares(tableMenu);
    squares->chosen = [this, tableMenu](int columns, int rows) {
        tableMenu->close();
        edit_->insertTable(edit_->textCursor(), columns, rows);
        edit_->setFocus();
    };
    auto* pick = new QWidgetAction(tableMenu);
    pick->setDefaultWidget(squares);
    tableMenu->addAction(pick);
    menuButton("table", tr("Insert table (or type | a | b | and Enter, then | - | - |)"), tableMenu)->setObjectName("noteTable");

    toolbar_->addSeparator();
    auto* contents = new QMenu(this);
    contents->setObjectName("noteContentsMenu");
    connect(contents, &QMenu::aboutToShow, this, [this, contents] {
        contents->clear();
        auto* beside = contents->addAction(tr("Show Beside the Note When There Is Room"));
        beside->setCheckable(true);
        beside->setChecked(AppContext::get().config().get("/notes/outline", true).get<bool>());
        connect(beside, &QAction::toggled, this, [this](bool on) {
            AppContext::get().config().set("/notes/outline", on);
            AppContext::get().config().save();
            showOutline();
        });
        contents->addSeparator();
        auto& headings = outline_->headings();
        if (headings.empty())
            contents->addAction(tr("No headings yet: # and a space makes one"))->setEnabled(false);
        for (int i = 0; i < (int)headings.size(); ++i)
            contents->addAction(QString(4 * (headings[i].level - 1), ' ') + fontMetrics().elidedText(headings[i].text, Qt::ElideRight, 360).replace('&', "&&"), this,
                                [this, i] { outline_->go(i); });
    });
    menuButton("outline", tr("Contents: the note's headings"), contents)->setObjectName("noteContents");
    action("search", tr("Find in note"), QKeySequence(), false, [this] { openFind(); })->setToolTip(tr("Find in note (Ctrl+F)"));

    // text size of this view of the note
    auto zoomButton = [this](const QString& text, const char* glyph, const QString& tip) {
        auto* b = new QToolButton(this);
        b->setText(text);
        if (*glyph)
            b->setIcon(glyphIcon(glyph));
        b->setToolTip(tip);
        b->setAccessibleName(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        toolbar_->addWidget(b);
        return b;
    };
    connect(zoomButton({}, "minus", tr("Smaller text (Ctrl+-)")), &QToolButton::clicked, this, [this] { zoomBy(-1); });
    zoomButton_ = zoomButton("100%", "", tr("Text size; click for the default from the preferences (Ctrl+0)"));
    zoomButton_->setObjectName("noteZoom");
    connect(zoomButton_, &QToolButton::clicked, this, [this] { zoomBy(0); });
    connect(zoomButton({}, "plus", tr("Larger text (Ctrl+=)")), &QToolButton::clicked, this, [this] { zoomBy(1); });
}

void NoteEditor::toggleCode()
{
    if (edit_->isReadOnly())
        return;
    auto f = edit_->currentCharFormat();
    auto cursor = edit_->textCursor();
    if (f.hasProperty(kMathSourceProperty) && !cursor.hasSelection())
        return updateToolbar();  // (a formula is no code)
    const bool on = !isCodeFormat(f);
    QTextCharFormat change;
    if (on) {
        useCodeFont(change);
        cursor.hasSelection() ? cursor.mergeCharFormat(change) : edit_->mergeCurrentCharFormat(change);
        return;
    }
    // (a format's font is taken away from each piece: merging cannot)
    if (!cursor.hasSelection()) {
        useNoteFont(f);
        f.setFontFixedPitch(false);
        edit_->setCurrentCharFormat(f);
        return;
    }
    std::vector<std::tuple<int, int, QTextCharFormat>> pieces;
    const int from = cursor.selectionStart(), to = cursor.selectionEnd();
    for (auto block = edit_->document()->findBlock(from); block.isValid() && block.position() < to; block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto piece = it.fragment();
            const int a = std::max(from, piece.position()), b = std::min(to, piece.position() + piece.length());
            if (a < b && isCodeFormat(piece.charFormat()))
                pieces.emplace_back(a, b, piece.charFormat());
        }
    QTextCursor edit(edit_->document());
    edit.beginEditBlock();
    for (auto& [a, b, format] : pieces) {
        useNoteFont(format);
        format.setFontFixedPitch(false);
        edit.setPosition(a);
        edit.setPosition(b, QTextCursor::KeepAnchor);
        edit.setCharFormat(format);
    }
    edit.endEditBlock();
    updateToolbar();
}

void NoteEditor::choosePictures()
{
    if (edit_->isReadOnly())
        return;
    const auto files = QFileDialog::getOpenFileNames(this, tr("Insert Pictures"), {}, tr("Pictures (*.png *.jpg *.jpeg *.webp *.bmp *.gif)"));
    QList<QImage> images;
    for (auto& file : files)
        if (QImage image(file); !image.isNull())
            images << image;
    if (!images.isEmpty())
        edit_->insertPictures(images);
    edit_->setFocus();
}

namespace {
constexpr int kLeastColumn = 34;  // letters' heights: lines beside the outline are no shorter
}

bool NoteEditor::fitOutline(int width)
{
    // As wide as is free beside the longest lines. With less room these are shorter: down to what
    // still reads well, and only then it goes.
    const int letter = QFontInfo(edit_->font()).pixelSize(), ch = outline_->fontMetrics().averageCharWidth();
    const int free = (width - NoteTextEdit::kColumn * letter) / 2 - 30;
    const int wide = std::clamp(std::max(free, width / 5), 24 * ch, 48 * ch);
    const bool on = outline_->headings().size() >= 3 && width >= wide + kLeastColumn * letter + 40 &&
                    AppContext::get().config().get("/notes/outline", true).get<bool>();
    if (on == !outline_->isHidden() && (!on || outline_->minimumWidth() == wide))
        return false;
    outline_->setFixedWidth(wide);
    outline_->setVisible(on);
    return true;
}

void NoteEditor::showOutline()
{
    if (fitOutline(width()))
        layout()->activate();  // (at once: not the note first without it)
}

// Hidden (another tab shown): what was typed is saved at once, so the same note open in the
// tab shown now (a note's tab, the item pane, a PDF's notes) has it before anything is typed
// there - two editors saving their own copies lost the text of one.
void NoteEditor::hideEvent(QHideEvent* e)
{
    edit_->finishLine(true);
    flush();
    QWidget::hideEvent(e);
}

QSize NoteEditor::minimumSizeHint() const
{
    QSize size = QWidget::minimumSizeHint();
    if (findBar_->isHidden()) {  // as with the find bar
        auto bar = findBar_->minimumSizeHint();
        size.rheight() += bar.height();
        size.setWidth(std::max(size.width(), bar.width()));
    }
    return size;
}

void NoteEditor::buildFindBar()
{
    findBar_ = new QWidget(this);
    findBar_->setObjectName("noteFindBar");
    auto* h = new QHBoxLayout(findBar_);
    h->setContentsMargins(6, 3, 6, 3);
    h->setSpacing(2);
    find_ = new SearchField(findBar_, "/notes/findHistory");
    find_->setObjectName("findInNote");
    find_->setPlaceholderText(tr("Find in note"));
    find_->setClearButtonEnabled(true);
    find_->addAction(icon("search"), QLineEdit::LeadingPosition);
    find_->addCaseToggle("/notes/findCaseSensitive");
    // As wide at least as with the clear button, which shows only with text (Qt gives each
    // icon at the end iconSize + 6, and a margin): each key changed the bar's minimum width,
    // the window's with it, and the window moved its edge.
    auto* style = find_->style();
    find_->setMinimumWidth(find_->minimumSizeHint().width() +
                           style->pixelMetric(QStyle::PM_LineEditIconSize, nullptr, find_) + 6 +
                           style->pixelMetric(QStyle::PM_LineEditIconMargin, nullptr, find_));
    h->addWidget(find_, 1);
    auto button = [&](const char* ic, const QString& tip) {
        auto* b = new QToolButton(findBar_);
        b->setIcon(icon(ic));
        b->setToolTip(tip);
        b->setAutoRaise(true);
        b->setFocusPolicy(Qt::NoFocus);
        h->addWidget(b);
        return b;
    };
    connect(button("up", tr("Previous (Shift+Enter)")), &QToolButton::clicked, this, [this] { findAgain(true); });
    connect(button("down", tr("Next (Enter)")), &QToolButton::clicked, this, [this] { findAgain(false); });
    findStatus_ = new QLabel(findBar_);
    findStatus_->setObjectName("noteFindStatus");
    auto fm = findStatus_->fontMetrics();  // room for the longest it says, also when empty
    findStatus_->setMinimumWidth(std::max(fm.horizontalAdvance(tr("No results")), fm.horizontalAdvance(tr("%1 of %2").arg(999).arg(999))));
    h->addWidget(findStatus_);
    connect(button("close", tr("Close (Esc)")), &QToolButton::clicked, this, [this] { closeFind(true); });
    findBar_->hide();

    connect(find_, &QLineEdit::textChanged, this, [this] { updateHits(true); });
    connect(find_, &QLineEdit::returnPressed, this, [this] { findAgain(false); });
    connect(find_, &SearchField::shiftReturnPressed, this, [this] { findAgain(true); });
    connect(find_, &SearchField::caseSensitivityChanged, this, [this] { updateHits(true); });
    connect(find_, &SearchField::escapePressed, this, [this] { closeFind(true); });
    // the note changed under the hits (typed in, or loaded)
    connect(edit_->document(), &QTextDocument::contentsChanged, this, [this] {
        if (!findBar_->isHidden())
            updateHits(false);
    });
}

void NoteEditor::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape && findBar_->isVisible()) {
        closeFind(true);
        return;
    }
    QWidget::keyPressEvent(e);  // (Esc on to the page or the item list)
}

void NoteEditor::openFind()
{
    findBar_->show();
    find_->setFocus();
    find_->selectAll();
    updateHits(true);
}

void NoteEditor::closeFind(bool focusNote)
{
    if (!findBar_->isVisible())
        return;
    find_->clear();
    hits_.clear();
    hit_ = -1;
    markHits();
    findBar_->hide();
    if (focusNote)
        edit_->setFocus();
}

void NoteEditor::updateHits(bool fromCursor)
{
    hits_.clear();
    auto text = find_->text();
    if (!text.isEmpty()) {
        QTextDocument::FindFlags flags;
        if (find_->caseSensitive())
            flags |= QTextDocument::FindCaseSensitively;
        for (auto c = edit_->document()->find(text, 0, flags); !c.isNull(); c = edit_->document()->find(text, c, flags))
            hits_.push_back(c);
    }
    if (hits_.empty()) {
        hit_ = -1;
    } else if (fromCursor) {  // the first at the cursor or after it, as typing goes on
        int at = edit_->textCursor().selectionStart();
        hit_ = 0;
        for (int i = 0; i < (int)hits_.size(); ++i)
            if (hits_[i].selectionStart() >= at) {
                hit_ = i;
                break;
            }
        edit_->setTextCursor(hits_[hit_]);
    } else {
        hit_ = std::clamp(hit_, 0, int(hits_.size()) - 1);
    }
    markHits();
}

void NoteEditor::findAgain(bool backwards)
{
    if (hits_.empty())
        updateHits(true);
    if (hits_.empty())
        return;
    int n = int(hits_.size());
    hit_ = ((hit_ + (backwards ? -1 : 1)) % n + n) % n;
    edit_->setTextCursor(hits_[hit_]);
    find_->remember(find_->text());
    markHits();
}

// all hits marked as a PDF's are, the current one more
void NoteEditor::markHits()
{
    QList<QTextEdit::ExtraSelection> marks;
    for (int i = 0; i < (int)hits_.size(); ++i) {
        QTextEdit::ExtraSelection m;
        m.cursor = hits_[i];
        m.format.setBackground(i == hit_ ? QColor(255, 140, 0, 150) : QColor(255, 220, 0, 110));
        marks << m;
    }
    edit_->setExtraSelections(marks);
    findStatus_->setText(find_->text().isEmpty() ? QString()
                         : hits_.empty()         ? tr("No results")
                                                 : tr("%1 of %2").arg(hit_ + 1).arg(hits_.size()));
}

void NoteEditor::setNote(int64_t libraryId, const QString& key)
{
    if (libraryId == libraryId_ && key == key_)
        return;
    closeFind(false);
    edit_->finishLine(true);
    edit_->forgetPlaces();
    flush();
    libraryId_ = libraryId;
    key_ = key;
    const int zoom = zoomOf(key).value_or(defaultZoom_);
    if (!evenLines_ || zoom != zoom_) {
        if (!evenLines_) {  // (with the first note: it takes a while, which the program's start has not)
            evenLines_ = true;
            baseFont_ = evenLines(baseFont_);
        }
        loading_ = true;
        edit_->clear();  // (the note before need not be laid out in this one's size)
        loading_ = false;
        setZoom(zoom);
    }
    load();
    loading_ = true;
    edit_->goTo(keptNotePlace(libraryId_, key_, edit_->document()));
    loading_ = false;
}

void NoteEditor::clear()
{
    closeFind(false);
    flush();
    key_.clear();
    libraryId_ = 0;
    outsideUndo_.clear();
    outsideRedo_.clear();
    loading_ = true;
    edit_->clear();
    loading_ = false;
    setEnabled(false);
}

void NoteEditor::load(bool force)
{
    auto data = AppContext::get().library().item(libraryId_, ss(key_));
    if (!data) {
        clear();
        return;
    }
    auto html = jqs(*data, "note");
    if (!force && (html == lastSaved_ || html == lastSerialized_))
        return;
    bool editable = AppContext::get().editable(libraryId_);
    if (force) {
        outsideUndo_.clear();
        outsideRedo_.clear();
    } else if (editable) {  // changed elsewhere: a step to undo
        outsideUndo_.push_back({lastSaved_, html});
        if (outsideUndo_.size() > kOutsideSteps)
            outsideUndo_.erase(outsideUndo_.begin());
        outsideRedo_.clear();
    }
    display(html, !force);
    lastSaved_ = html;
    shown_ = *data;
    edit_->setReadOnly(!editable);
    toolbar_->setEnabled(editable);
    for (auto* a : actions())  // the shortcuts too (bold, a formula, a link): none for a note that can't change
        a->setEnabled(editable);
    setEnabled(true);
}

void NoteEditor::display(const QString& html, bool keepPlace)
{
    loading_ = true;
    int pos = edit_->textCursor().position();
    int scroll = edit_->verticalScrollBar()->value();
    edit_->document()->clear();
    setNoteLink(edit_->document(), libraryId_, key_);
    edit_->setHtml(noteHtmlForEditor(html, libraryId_, edit_->document()));
    edit_->prepareDocument();
    edit_->document()->clearUndoRedoStacks();
    edit_->document()->setModified(false);
    lastSerialized_ = documentToNoteHtml(edit_->document());
    outline_->look();  // (with the note, not a moment after it)
    auto cursor = edit_->textCursor();
    cursor.setPosition(keepPlace ? std::min(pos, edit_->document()->characterCount() - 1) : 0);
    edit_->setTextCursor(cursor);
    edit_->verticalScrollBar()->setValue(0);  // (from its very top: the cursor alone needs no more than its line)
    if (keepPlace) {  // changed elsewhere, while being read here: it stays where it was
        edit_->verticalScrollBar()->setValue(scroll);
        if (findBar_->isVisible())
            updateHits(false);
    }
    loading_ = false;
}

bool NoteEditor::stepOutside(bool undo)
{
    auto& from = undo ? outsideUndo_ : outsideRedo_;
    if (from.empty() || key_.isEmpty() || edit_->isReadOnly())
        return false;
    auto change = from.back();
    from.pop_back();
    (undo ? outsideRedo_ : outsideUndo_).push_back(change);
    const QString& html = undo ? change.before : change.after;  // (as it was stored, not as shown)
    saveTimer_.stop();
    display(html, true);
    lastSaved_ = html;
    AppContext::get().library().saveNote(libraryId_, shown_, ss(html));
    shown_["note"] = ss(html);
    emit saved(key_);
    return true;
}

void NoteEditor::save()
{
    saveTimer_.stop();
    if (key_.isEmpty() || !edit_->document()->isModified() || edit_->isReadOnly())
        return;
    auto html = documentToNoteHtml(edit_->document());
    if (html == lastSaved_ || html == lastSerialized_)
        return;
    lastSaved_ = lastSerialized_ = html;
    edit_->document()->setModified(false);
    const Json shown = shown_;
    shown_["note"] = ss(html);
    AppContext::get().library().saveNote(libraryId_, shown, ss(html));
    emit saved(key_);
}

void NoteEditor::flush()
{
    if (saveTimer_.isActive())
        save();
    if (zoomTimer_.isActive()) {
        zoomTimer_.stop();
        saveConfig();
    }
    if (placeTimer_.isActive())
        keepPlace();
}

void NoteEditor::moved()
{
    if (!loading_ && !key_.isEmpty())
        placeTimer_.start();
}

void NoteEditor::keepPlace()
{
    placeTimer_.stop();
    keepNotePlace(libraryId_, key_, edit_->document(), edit_->place());
}

void NoteEditor::appendHtml(const QString& html)
{
    if (edit_->isReadOnly())
        return;
    edit_->commitMathEdits(true);  // (a formula being typed: done, not undone with this)
    QTextDocument added;
    added.setHtml(html);
    noParagraphSpacing(&added);  // (the note's spacing, as pasted text has)
    auto first = added.begin().blockFormat();
    first.clearProperty(QTextFormat::ObjectIndex);  // (a list of that document's)
    auto cursor = edit_->textCursor();
    cursor.movePosition(QTextCursor::End);
    cursor.beginEditBlock();  // (one step to undo)
    cursor.insertBlock(QTextBlockFormat(), QTextCharFormat());  // (not the heading, list or caption before)
    int at = cursor.position();
    cursor.insertHtml(html);
    QTextCursor(edit_->document()->findBlock(at)).setBlockFormat(first);  // (a quote, say: as it was)
    cursor.endEditBlock();
    edit_->setTextCursor(cursor);
    edit_->document()->setModified(true);
    saveTimer_.start();
}

void NoteEditor::focusEditor() { edit_->setFocus(); }

namespace {
constexpr int kZoomSteps[] = {50, 67, 75, 80, 90, 100, 110, 125, 150, 175, 200, 250, 300};
}

int NoteEditor::defaultZoom()
{
    auto v = AppContext::get().config().get("/notes/zoom", 100);
    return std::clamp(v.is_number() ? v.get<int>() : 100, kZoomSteps[0], std::end(kZoomSteps)[-1]);
}

void NoteEditor::setZoom(int percent)
{
    NoteTextEdit::Staying stays(edit_);
    zoom_ = std::clamp(percent, kZoomSteps[0], std::end(kZoomSteps)[-1]);
    // the document's default font: every size in a note is relative to it
    QFont f = baseFont_;
    if (f.pointSizeF() > 0)
        f.setPointSizeF(baseFont_.pointSizeF() * zoom_ / 100.0);
    else
        f.setPixelSize(std::max(1, int(std::lround(baseFont_.pixelSize() * zoom_ / 100.0))));
    edit_->setFont(f);
    edit_->setTabStopDistance(4 * QFontMetricsF(f).horizontalAdvance(' '));  // a tab is four spaces wide
    zoomButton_->setText(QString("%1%").arg(zoom_));
    showOutline();  // (its room is what larger letters leave)
}

// Of each note that was made larger or smaller on this computer, the last one first: as a PDF's zoom
// it is the screen's as well, and not synced.
static constexpr const char* kZooms = "/notes/zooms";
static constexpr size_t kMostZooms = 500;

std::optional<int> NoteEditor::zoomOf(const QString& key)
{
    const auto all = AppContext::get().config().get(kZooms, Json::array());
    if (!key.isEmpty() && all.is_array())
        for (auto& one : all)
            if (jstr(one, "key") == ss(key) && one.contains("zoom") && one["zoom"].is_number())
                return std::clamp(one["zoom"].get<int>(), kZoomSteps[0], std::end(kZoomSteps)[-1]);
    return std::nullopt;
}

void NoteEditor::keepZoom(std::optional<int> percent)
{
    if (key_.isEmpty())
        return;
    auto& config = AppContext::get().config();
    auto now = Json::array();
    if (percent)
        now.push_back(Json{{"key", ss(key_)}, {"zoom", *percent}});
    if (const auto before = config.get(kZooms, Json::array()); before.is_array())
        for (auto& one : before)
            if (jstr(one, "key") != ss(key_) && now.size() < kMostZooms)
                now.push_back(one);
    config.set(kZooms, now);
    zoomTimer_.start();  // (written once the wheel stands still)
    moved();
}

void NoteEditor::zoomBy(int steps)
{
    if (steps == 0) {
        setZoom(defaultZoom_);
        keepZoom(std::nullopt);
        return;
    }
    int next = zoom_;
    if (steps > 0) {
        for (int s : kZoomSteps)
            if (s > zoom_) {
                next = s;
                break;
            }
    } else {
        for (int s : kZoomSteps)
            if (s < zoom_)
                next = s;
    }
    setZoom(next);
    keepZoom(next);
}

void NoteEditor::setHeading(int level)
{
    applyHeading(edit_->textCursor(), level);
    // (what is typed next; with something selected Qt gives it to all of that, and formulas and
    // pictures were gone)
    if (!edit_->textCursor().hasSelection())
        edit_->setCurrentCharFormat(headingCharFormat(edit_->currentCharFormat(), level));
}

void NoteEditor::toggleList(bool ordered)
{
    UndoStep step(edit_);
    auto cursor = edit_->textCursor();
    auto style = ordered ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc;
    if (auto* list = cursor.currentList(); list && list->format().style() == style) {
        // remove from list
        for (int i = list->count() - 1; i >= 0; --i)
            if (list->item(i) == cursor.block())
                list->remove(cursor.block());
        QTextBlockFormat bf = cursor.blockFormat();
        bf.setIndent(0);
        cursor.setBlockFormat(bf);
        return;
    }
    QTextListFormat lf;
    lf.setStyle(style);
    cursor.createList(lf);
}

void NoteEditor::toggleQuote()
{
    UndoStep step(edit_);
    auto cursor = edit_->textCursor();
    QTextBlockFormat bf = cursor.blockFormat();
    bool quoted = bf.leftMargin() >= 20;
    bf.setLeftMargin(quoted ? 0 : 24);
    bf.setRightMargin(0);
    cursor.setBlockFormat(bf);
}

void NoteEditor::insertLink()
{
    if (edit_->isReadOnly())
        return;
    auto cursor = edit_->textCursor();
    bool ok = false;
    auto current = cursor.charFormat().anchorHref();
    auto url = QInputDialog::getText(this, tr("Insert Link"), tr("URL (a web address, or a link copied in OurNotes):"),
                                     QLineEdit::Normal, current.isEmpty() ? "https://" : current, &ok);
    if (!ok)
        return;
    if (auto words = edit_->describeLink(url.trimmed()).first; !words.isEmpty() && !cursor.hasSelection()) {
        edit_->insertLink(words, url.trimmed());  // (one to an item: its words, as when pasted)
        return;
    }
    QTextCharFormat f;
    if (url.trimmed().isEmpty() || url == "https://") {
        f.setAnchor(false);
        f.setAnchorHref({});
        f.setFontUnderline(false);
        f.clearForeground();
    } else {
        f.setAnchor(true);
        f.setAnchorHref(url.trimmed());
        f.setFontUnderline(true);
        f.setForeground(palette().link());
    }
    if (!cursor.hasSelection()) {
        if (url.trimmed().isEmpty())
            return;
        cursor.insertText(url.trimmed(), f);
    } else {
        cursor.mergeCharFormat(f);
    }
}

void NoteEditor::setTextColor(const QColor& c, bool background)
{
    if (edit_->isReadOnly())
        return;
    // some of a formula, or of its source: in LaTeX's own colours
    const int steps = edit_->document()->availableUndoSteps();
    if (!background)
        edit_->colorFormula(latexNameOf(c).isEmpty() ? c.name() : latexNameOf(c));
    if (edit_->insideFormula())
        return;
    const auto parts = edit_->formulaParts();
    const auto base = edit_->palette().color(QPalette::Base);
    auto coloured = [&](QTextCharFormat f) {
        if (background) {
            QColor mark = c;
            mark.setAlphaF(0.5);
            f.setBackground(mark);
        } else {
            f.clearProperty(kOriginalForegroundProperty);
            f.setForeground(c);
        }
        if (!f.isAnchor())
            showReadable(f, base);
        return f;
    };
    auto cursor = edit_->textCursor();
    if (!cursor.hasSelection()) {
        edit_->setCurrentCharFormat(coloured(edit_->currentCharFormat()));
        return;
    }
    // each piece with what it is otherwise (formulas selected in part are done, or left as they are)
    std::vector<std::tuple<int, int, QTextCharFormat>> pieces;
    const int first = cursor.selectionStart(), end = cursor.selectionEnd();
    const int from = first + (!parts.empty() && parts.front().at == first ? 1 : 0), to = end - (!parts.empty() && parts.back().at == end - 1 ? 1 : 0);
    for (auto block = edit_->document()->findBlock(from); block.isValid() && block.position() < to; block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto piece = it.fragment();
            const int a = std::max(from, piece.position()), b = std::min(to, piece.position() + piece.length());
            if (a < b)
                pieces.emplace_back(a, b, coloured(piece.charFormat()));
        }
    format(pieces, parts, edit_->document()->availableUndoSteps() != steps);
}

void NoteEditor::format(const std::vector<std::tuple<int, int, QTextCharFormat>>& pieces, const std::vector<NoteTextEdit::FormulaPart>& parts, bool join)
{
    auto edit = edit_->textCursor();
    if (join)
        edit.joinPreviousEditBlock();  // (one step with them)
    else
        edit.beginEditBlock();
    for (auto& [a, b, format] : pieces) {
        edit.setPosition(a);
        edit.setPosition(b, QTextCursor::KeepAnchor);
        edit.setCharFormat(format);
    }
    edit.endEditBlock();
    edit_->setFormulaParts(parts);  // (selected still)
}

// (a formula is one still, and a picture)
void NoteEditor::clearFormatting()
{
    if (edit_->isReadOnly())
        return;
    const int steps = edit_->document()->availableUndoSteps();
    edit_->colorFormula({});
    if (edit_->insideFormula())
        return;
    const auto parts = edit_->formulaParts();
    auto cursor = edit_->textCursor();
    if (!cursor.hasSelection()) {
        edit_->setCurrentCharFormat(QTextCharFormat());
        return;
    }
    std::vector<std::tuple<int, int, QTextCharFormat>> pieces;
    const int from = cursor.selectionStart(), to = cursor.selectionEnd();
    for (auto block = edit_->document()->findBlock(from); block.isValid() && block.position() < to; block = block.next())
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const auto piece = it.fragment();
            const int a = std::max(from, piece.position()), b = std::min(to, piece.position() + piece.length());
            if (a >= b || std::any_of(parts.begin(), parts.end(), [&](auto& part) { return part.at >= a && part.at < b; }))
                continue;
            QTextCharFormat plain;
            QString latex;
            bool display = false;
            if (const auto f = piece.charFormat(); f.isImageFormat())  // (a formula: also without the colours in it)
                plain = parseMathResourceName(f.toImageFormat().name(), &latex, &display) ? mathFormat(withoutColors(latex), display, {}) : f;
            pieces.emplace_back(a, b, plain);
        }
    format(pieces, parts, edit_->document()->availableUndoSteps() != steps);
}

void NoteEditor::updateToolbar()
{
    auto f = edit_->currentCharFormat();
    auto bf = edit_->textCursor().blockFormat();
    QSignalBlocker b1(boldAct_), b2(italicAct_), b3(underlineAct_), b4(strikeAct_), b5(blockStyle_);
    boldAct_->setChecked(f.fontWeight() >= QFont::Bold);
    italicAct_->setChecked(f.fontItalic());
    underlineAct_->setChecked(f.fontUnderline());
    strikeAct_->setChecked(f.fontStrikeOut());
    codeAct_->setChecked(isCodeFormat(f));
    blockStyle_->setCurrentIndex(std::min(3, std::max(0, bf.headingLevel())));
}

QString NoteEditor::storeImage(const QImage& image)
{
    if (key_.isEmpty())
        return {};
    auto& lib = AppContext::get().library();
    auto key = newKey();
    auto dir = lib.storageDir() / key;
    fs::create_directories(dir);
    auto file = dir / "image.png";
    if (!image.save(qpath(file), "PNG"))
        return {};
    Json att{{"key", key},
             {"itemType", "attachment"},
             {"linkMode", "embedded_image"},
             {"parentItem", ss(key_)},
             {"contentType", "image/png"},
             {"filename", "image.png"},
             {"md5", md5File(file)},
             {"mtime", QFileInfo(qpath(file)).lastModified().toMSecsSinceEpoch()}};
    lib.createItem(libraryId_, att);
    return "attachment:" + qs(key);
}

namespace {

std::vector<QPointer<QSplitter>>& notesSplits()
{
    static std::vector<QPointer<QSplitter>> splits;
    return splits;
}

void setListHeight(QSplitter* split, int list)
{
    int total = std::max(split->height(), list + 200);  // not laid out yet: in proportion
    QSignalBlocker block(split);
    split->setSizes({list, std::max(1, total - list)});
}

} // namespace

void shareNotesSplit(QSplitter* split)
{
    split->setStretchFactor(0, 0);  // more room goes to the note
    split->setStretchFactor(1, 1);
    split->setCollapsible(1, false);
    setListHeight(split, AppContext::get().config().get("/ui/notesListHeight", 120).get<int>());
    auto& splits = notesSplits();
    splits.erase(std::remove_if(splits.begin(), splits.end(), [](auto& s) { return s.isNull(); }), splits.end());
    splits.push_back(split);
    QObject::connect(split, &QSplitter::splitterMoved, split, [split] {
        auto sizes = split->sizes();
        if (sizes.size() < 2 || sizes[0] <= 0)
            return;  // the list hidden (a single note): nothing to share
        AppContext::get().config().set("/ui/notesListHeight", sizes[0]);
        for (auto& other : notesSplits())
            if (other && other != split)
                setListHeight(other, sizes[0]);
    });
}

namespace {

// A row as wide as the list, not as its title: no scrolling sideways
class NoteRows : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        return {40, QStyledItemDelegate::sizeHint(option, index).height()};
    }
};

} // namespace

QListWidget* newNotesList(QWidget* parent)
{
    auto* list = new QListWidget(parent);
    list->setObjectName("notesList");
    list->setItemDelegate(new NoteRows(list));
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideRight);
    return list;
}

void fillNotesList(QListWidget* list, int64_t libraryId, const QString& parentKey, const QString& current)
{
    list->clear();
    if (parentKey.isEmpty())
        return;
    std::vector<Json> notes;
    for (auto& n : AppContext::get().library().children(libraryId, ss(parentKey), "note"))
        if (!jbool(n, "deleted"))
            notes.push_back(n);
    std::stable_sort(notes.begin(), notes.end(), [](const Json& a, const Json& b) {
        return jstr(a, "dateModified") > jstr(b, "dateModified");
    });
    for (auto& n : notes) {
        auto title = qs(noteTitle(jstr(n, "note")));
        auto* item = new QListWidgetItem(icon("type-note"), title.isEmpty() ? QObject::tr("(empty note)") : title, list);
        item->setData(Qt::UserRole, jqs(n, "key"));
        // (an unparseable date is shown as it is)
        auto when = QObject::tr("Modified %1").arg(qs(isoToLocalDisplay(jstr(n, "dateModified"))));
        item->setToolTip(asPlainText(title.isEmpty() ? when : title + '\n' + when));
        if (jqs(n, "key") == current)
            list->setCurrentItem(item);
    }
}

void enableNoteTrash(QListWidget* list, std::function<int64_t()> libraryId)
{
    auto trash = [list, libraryId](const QString& key, const QString& title) {
        int64_t lib = libraryId();
        if (key.isEmpty() || !AppContext::get().editable(lib))
            return;
        QMessageBox box(QMessageBox::Question, QObject::tr("Move to Trash"),
                        asPlainText(QObject::tr("Move the note \"%1\" to the trash?").arg(title)), QMessageBox::NoButton, list);
        box.setObjectName("confirmTrashNote");
        auto* move = box.addButton(QObject::tr("Move to Trash"), QMessageBox::DestructiveRole);
        box.addButton(QMessageBox::Cancel);
        box.setDefaultButton(move);
        box.exec();
        if (box.clickedButton() == static_cast<QAbstractButton*>(move))
            AppContext::get().library().trashItems(lib, {ss(key)});
    };
    list->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(list, &QWidget::customContextMenuRequested, list, [list, libraryId, trash](const QPoint& pos) {
        auto* item = list->itemAt(pos);
        if (!item || !AppContext::get().editable(libraryId()))
            return;
        QMenu menu(list);
        menu.addAction(icon("trash"), QObject::tr("Move Note to Trash…"), list,
                       [trash, key = item->data(Qt::UserRole).toString(), title = item->text()] { trash(key, title); });
        menu.exec(list->viewport()->mapToGlobal(pos));
    });
    // Delete (or Backspace) on the selected note
    struct Keys : QObject {
        std::function<void()> onDelete;
        using QObject::QObject;
        bool eventFilter(QObject*, QEvent* e) override
        {
            if (e->type() != QEvent::KeyPress)
                return false;
            auto* k = static_cast<QKeyEvent*>(e);
            if (k->matches(QKeySequence::Delete) || k->key() == Qt::Key_Backspace) {
                onDelete();
                return true;
            }
            return false;
        }
    };
    auto* keys = new Keys(list);
    keys->onDelete = [list, trash] {
        if (auto* item = list->currentItem())
            trash(item->data(Qt::UserRole).toString(), item->text());
    };
    list->installEventFilter(keys);
}

} // namespace on::gui
