#include "mobile/note_editing.h"

#include <algorithm>
#include <tuple>
#include <utility>

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QClipboard>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QInputMethod>
#include <QKeyEvent>
#include <QMimeData>
#include <QQuickItem>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextDocument>
#include <QTextDocumentFragment>
#include <QTextList>
#include <QTextTable>

#include "core/formula_tag.h"
#include "core/hash.h"
#include "core/schema.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/even_lines.h"
#include "gui/math_render.h"
#include "gui/note_html.h"
#include "gui/note_layout.h"
#include "gui/note_marks.h"
#include "gui/note_numbers.h"
#include "gui/note_place.h"
#include "gui/note_text.h"
#include "gui/reader/picture_source.h"
#include "gui/rich_text_images.h"
#include "gui/sync_controller.h"
#include "gui/theme.h"
#ifdef Q_OS_IOS
#include "mobile/photo_picker.h"
#endif

namespace on::mobile {

using gui::AppContext;
using gui::jqs;
using gui::qs;
using gui::ss;

namespace {
constexpr int kSaveAfter = 700;         // ms without a change
constexpr int kTryAgain = 4000;         // ... after one that failed
constexpr size_t kUndone = 50;
constexpr int kLargestPicture = 2000;   // pixels: a photo is put in no larger
constexpr qreal kBelow = 7, kAboveHeading = 16;
constexpr qreal kColumn = 112;  // the least of a table's column that has as much to say
constexpr qreal kIndent = 28;  // of a list (Qt's own, 40, is much of a phone's line)

// The room around paragraphs on a phone (not part of the note: it is not saved)
QString styleSheet()
{
    return QString("p, ul, ol, li, pre, blockquote { margin-top: 0px; margin-bottom: %1px; }"
                   "blockquote { margin-left: 24px; margin-right: 0px; }"
                   "h1, h2, h3, h4, h5, h6 { margin-top: %2px; margin-bottom: %1px; }")
        .arg(kBelow).arg(kAboveHeading);
}
} // namespace

NoteEditing::NoteEditing(QObject* parent) : QObject(parent)
{
    saving_.setSingleShot(true);
    saving_.setInterval(kSaveAfter);
    connect(&saving_, &QTimer::timeout, this, &NoteEditing::save);
    tables_.setSingleShot(true);
    tables_.setInterval(0);
    connect(&tables_, &QTimer::timeout, this, &NoteEditing::lookAtTables);
    // Qt draws a table's words twice while some are selected, and once in a hundred thousand changes
    // leaves what was there under what is: all drawn anew once one stops
    redraw_.setSingleShot(true);
    connect(&redraw_, &QTimer::timeout, this, &NoteEditing::drawAll);
    drawing_.setSingleShot(true);
    connect(&drawing_, &QTimer::timeout, this, &NoteEditing::drawWaiting);
    if (auto* ctx = AppContext::tryGet())
        connect(ctx, &AppContext::changed, this, [this](qint64, const QString& type) {
            if (type == "item" || type == "*")
                load();
        });
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state == Qt::ApplicationActive || !active_)
                return;
            QGuiApplication::inputMethod()->commit();
            settle();
            save();  // (the system may end it while it is away)
        });
}

NoteEditing::~NoteEditing()
{
    if (saving_.isActive())
        save();
}

void NoteEditing::setTarget(QQuickItem* item)
{
    if (target_ == item)
        return;
    target_ = item;
    if (document()) {
        item->setProperty("font", gui::evenLines(item->property("font").value<QFont>()));
        // a document of its own, whose lines with formulas are as high as the others
        auto* own = new QTextDocument(this);
        auto* images = new gui::FittedImageHandler(own);
        images->setQuick(true);
        images->setColorSource([this] { return gui::formulaColor(ink_); });
        images->setLater([this](int position) { return drawnLater(position); });
        images_ = images;
        gui::useNoteLayout(own, images);
        own->setDocumentMargin(document()->documentMargin());
        own->setDefaultFont(document()->defaultFont());
        own->setDefaultTextOption(document()->defaultTextOption());
        own->setUndoRedoEnabled(document()->isUndoRedoEnabled());
        item->property("textDocument").value<QQuickTextDocument*>()->setTextDocument(own);
        // (TextEdit does so with a document of its own only)
        connect(own->documentLayout(), SIGNAL(updateBlock(QTextBlock)), item, SLOT(invalidateBlock(QTextBlock)));
        auto* doc = document();
        item->installEventFilter(this);
        connect(doc, &QTextDocument::contentsChange, this, &NoteEditing::changed);
        connect(doc, &QTextDocument::contentsChanged, this, [this] {
            if (active_)
                redraw_.start(redrawAfter());
        });
        connect(doc, &QTextDocument::undoCommandAdded, this, &NoteEditing::stepAdded);
        connect(doc, &QTextDocument::undoAvailable, this, &NoteEditing::undoable);
        connect(doc, &QTextDocument::redoAvailable, this, &NoteEditing::undoable);
        connect(item, SIGNAL(cursorPositionChanged()), this, SLOT(cursorMoved()));
        connect(item, SIGNAL(selectedTextChanged()), this, SLOT(cursorMoved()));
        connect(item, &QQuickItem::widthChanged, &tables_, qOverload<>(&QTimer::start));
        connect(doc->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, &tables_, qOverload<>(&QTimer::start));
        load(true);
    }
    emit targetChanged();
}

void NoteEditing::setLibrary(qint64 library)
{
    if (library == library_)
        return;
    save();
    library_ = library;
    load(true);
    emit keyChanged();
}

void NoteEditing::setKey(const QString& key)
{
    if (key == key_)
        return;
    save();
    key_ = key;
    fetched_ = false;
    load(true);
    emit keyChanged();
}

void NoteEditing::setInk(const QColor& ink)
{
    if (ink == ink_)
        return;
    ink_ = ink;
    // the other theme: colours that cannot be read on it, and the formulas', once the other
    // colours are set as well
    QMetaObject::invokeMethod(this, [this] {
        if (auto* doc = document()) {
            if (active_) {
                QGuiApplication::inputMethod()->commit();
                settle();
            }
            ++busy_;
            gui::adaptNoteColors(doc, ground_, link_);
            dressTables();
            doc->markContentsDirty(0, doc->characterCount());
            --busy_;
            if (!doc->isUndoAvailable()) {  // (the colours are no step to undo, and take the others with them)
                held_.reset();
                inner_.clear();
                undone_.clear();
                undoneTo_ = typedSteps_ = -1;
                emit undoable();
            }
        }
    }, Qt::QueuedConnection);
}

void NoteEditing::setActive(bool active)
{
    if (active_ == active)
        return;
    if (!active) {  // (what is still written is written as the rest is)
        QGuiApplication::inputMethod()->commit();
        settle();
        finishLine(true);
    }
    active_ = active;
    if (!active) {
        save();
        typing_.reset();
    }
    emit activeChanged();
    emit moved();
}

bool NoteEditing::editable() const { return library_ && AppContext::get().editable(library_); }

QTextDocument* NoteEditing::document() const
{
    auto* d = target_ ? target_->property("textDocument").value<QQuickTextDocument*>() : nullptr;
    return d ? d->textDocument() : nullptr;
}

QTextCursor NoteEditing::cursor() const
{
    auto* doc = document();
    if (!doc)
        return {};
    QTextCursor c(doc);
    int last = doc->characterCount() - 1;
    int at = target_->property("cursorPosition").toInt();
    int from = target_->property("selectionStart").toInt(), to = target_->property("selectionEnd").toInt();
    c.setPosition(std::clamp(at == from ? to : from, 0, last));
    c.setPosition(std::clamp(at, 0, last), QTextCursor::KeepAnchor);
    return c;
}

void NoteEditing::setCursor(const QTextCursor& c)
{
    if (c.hasSelection())
        QMetaObject::invokeMethod(target_, "select", Q_ARG(int, c.anchor()), Q_ARG(int, c.position()));
    else
        target_->setProperty("cursorPosition", c.position());
}

// A change made with the bar: one step to undo; what the keyboard still holds comes first.
void NoteEditing::edit(const std::function<void(QTextCursor&)>& change, bool join)
{
    if (!document() || !active_)
        return;
    if (!join) {
        QGuiApplication::inputMethod()->commit();
        settle();
    }
    auto c = cursor();
    ++busy_;
    join ? c.joinPreviousEditBlock() : c.beginEditBlock();
    change(c);
    gui::countFormulas(document(), [&] { return c; });
    c.endEditBlock();
    --busy_;
    count();
    setCursor(c);
    saving_.start();
    emit moved();
}

QTextCharFormat NoteEditing::format() const
{
    auto c = cursor();
    if (c.isNull())
        return {};
    if (c.hasSelection())  // (the first letter's)
        c.setPosition(std::min(c.selectionStart() + 1, c.selectionEnd()));
    auto f = c.charFormat();
    if (held_ && !held_->formats.empty() && !c.hasSelection() && document()->availableUndoSteps() == held_->after)
        f = held_->formats.back();  // (the word is in the keyboard)
    if (typing_)
        f.merge(*typing_);
    return f;
}

int NoteEditing::list() const
{
    auto* l = cursor().currentList();
    return !l ? 0 : l->format().style() <= QTextListFormat::ListDecimal ? 2 : 1;  // (the styles count down: -1 is a disc)
}

// --- there and back ---------------------------------------------------------------------------------

void NoteEditing::load(bool force)
{
    auto* doc = document();
    if (!doc || !library_)
        return;
    QString html;
    Json item;
    if (!key_.isEmpty()) {
        auto note = AppContext::get().library().item(library_, ss(key_));
        if (!note && !force && saving_.isActive() && doc->isModified())
            return;  // (deleted elsewhere: with what is written here it is there again)
        if (!note || jbool(*note, "deleted") || jint(*note, "deleted")) {
            if (!force)
                emit gone();
            return;
        }
        html = jqs(*note, "note");
        item = *note;
        fetchPictures();
    }
    if (!force && (html == saved_ || html == shown_))
        return;
    if (!force && active_) {
        // a word in the keyboard belongs into the text first: it would come into the new one again
        if (held_ || !target_->property("preeditText").toString().isEmpty()) {
            QGuiApplication::inputMethod()->commit();
            settle();
        }
        behind_ = held_ || !target_->property("preeditText").toString().isEmpty();
        if (behind_)
            return;
    }
    if (!force && saving_.isActive() && doc->isModified())
        return;  // (being written here: that is saved over it, as on the desktop)
    behind_ = false;
    written_ = {};
    waiting_.clear();
    drawn_.clear();
    ++busy_;
    int at = target_->property("cursorPosition").toInt();
    const QString before = doc->toRawText();
    doc->setDefaultStyleSheet(styleSheet());
    doc->setIndentWidth(kIndent);
    doc->setProperty(gui::kTableLineProperty, line_);  // (its tables dressed by prepareNote, laid out once for all it does)
    // (the TextEdit is told of it once: it has the whole note laid out each time it hears of a change)
    const int length = doc->characterCount();
    doc->blockSignals(true);
    gui::setNoteLink(doc, library_, key_);
    doc->setHtml(gui::noteHtmlForEditor(html, library_, doc));
    // (pictures not here: Qt Quick would go to fetch them, and show the sign of a missing file)
    static const QRegularExpression picture("data-attachment-key=\"([A-Za-z0-9]+)\"");
    auto& lib = AppContext::get().library();
    for (auto m : picture.globalMatch(html))
        if (auto a = lib.item(library_, ss(m.captured(1))); !a || !lib.attachmentFileExists(library_, *a))
            doc->addResource(QTextDocument::ImageResource, QUrl("attachment:" + m.captured(1)), QImage());
    gui::prepareNote(doc);
    dressTables();
    gui::adaptNoteColors(doc, ground_, link_);
    doc->blockSignals(false);
    emit doc->contentsChange(0, length, doc->characterCount());
    emit doc->contentsChanged();
    doc->clearUndoRedoStacks();
    doc->setModified(false);
    --busy_;
    fittedTo_ = 0;
    tables_.start();
    held_.reset();
    inner_.clear();
    undone_.clear();
    undoneTo_ = typedSteps_ = -1;
    saved_ = html;
    item_ = item;
    shown_ = gui::documentToNoteHtml(doc);
    count();
    typing_.reset();
    if (!force) {  // changed elsewhere: at the same words, not as many letters from the top
        const QString now = doc->toRawText();
        const auto least = std::min(before.size(), now.size());
        const auto same = std::mismatch(before.begin(), before.begin() + least, now.begin()).first - before.begin();
        if (at > same) {
            const auto left = std::mismatch(before.rbegin(), before.rbegin() + (least - same), now.rbegin()).first - before.rbegin();
            at = before.size() - at <= left ? int(now.size() - (before.size() - at)) : int(same);
        }
    }
    target_->setProperty("cursorPosition", std::min(at, doc->characterCount() - 1));
    emit moved();
}

// Once the text is laid out: which tables are wider than its lines. Their columns are fitted to
// the width first, while nothing has been written that could be undone.
void NoteEditing::lookAtTables()
{
    auto* doc = document();
    if (!doc || target_->width() <= 0)
        return;
    QVariantList wide;
    qreal widest = 0;
    const qreal width = target_->width();
    const auto frames = doc->rootFrame()->childFrames();
    if (!frames.isEmpty()) {
        if (fittedTo_ != width && !active_ && !doc->isUndoAvailable() && !doc->isRedoAvailable()) {
            ++busy_;
            const bool modified = doc->isModified();
            if (gui::fitNoteTables(doc, width, kColumn)) {
                doc->clearUndoRedoStacks();
                QMetaObject::invokeMethod(target_, "updateSize");  // (it hears of changed text alone)
            }
            doc->setModified(modified);
            --busy_;
            fittedTo_ = width;
        }
        for (auto* frame : frames) {
            auto* table = qobject_cast<QTextTable*>(frame);
            if (!table)
                continue;
            // (where Qt has it is where its first cell's words begin; its size has the room around it)
            const auto f = table->format();
            const auto first = doc->documentLayout()->blockBoundingRect(table->cellAt(0, 0).firstCursorPosition().block());
            const auto size = doc->documentLayout()->frameBoundingRect(table).size();
            const qreal in = f.cellPadding() + f.border() + 0.5;
            const QRectF r(first.left() - in, first.top() - in, size.width(), size.height() - f.topMargin() - f.bottomMargin());
            if (r.right() <= width + 1)
                continue;
            qreal header = 0;
            if (f.headerRowCount() > 0 && table->rows() > 1)
                header = doc->documentLayout()->blockBoundingRect(table->cellAt(1, 0).firstCursorPosition().block()).top() - in - r.top();
            wide << QVariantMap{{"y", r.top()}, {"height", r.height()}, {"left", r.left()}, {"right", r.right()}, {"code", false}, {"header", header}};
            widest = std::max(widest, r.right());
        }
    }
    QVariantList marks, headings;
    for (auto& m : gui::noteMarks(doc)) {
        marks << QVariantMap{{"kind", int(m.kind)}, {"x", m.rect.x()}, {"y", m.rect.y()}, {"width", m.rect.width()}, {"height", m.rect.height()}};
        if (m.kind != gui::NoteMark::Code)
            continue;
        qreal right = 0;  // its longest line
        for (auto b = doc->begin(); b.isValid(); b = b.next()) {
            const auto r = doc->documentLayout()->blockBoundingRect(b);
            if (!b.blockFormat().nonBreakableLines() || r.top() < m.rect.top() || r.bottom() > m.rect.bottom())
                continue;
            for (int i = 0; i < b.layout()->lineCount(); ++i)
                right = std::max(right, r.left() + b.layout()->lineAt(i).x() + b.layout()->lineAt(i).naturalTextWidth());
        }
        if (right <= width + 1)
            continue;
        wide << QVariantMap{{"y", m.rect.top()}, {"height", m.rect.height()}, {"left", 0}, {"right", right}, {"code", true}, {"header", 0}};
        widest = std::max(widest, right);
    }
    for (auto& h : gui::noteHeadings(doc))
        headings << QVariantMap{{"level", h.level}, {"text", h.text}, {"drawn", h.drawn}, {"at", h.position}, {"y", h.y}};
    if (wide == wideTables_ && marks == marks_ && headings == headings_)
        return;
    marks_ = marks;
    headings_ = headings;
    wideTables_ = wide;
    widest_ = widest;
    emit tablesChanged();
}

QVariantList NoteEditing::find(const QString& words) const
{
    QVariantList out;
    auto* doc = document();
    if (!doc || words.isEmpty())
        return out;
    for (auto c = doc->find(words, 0); !c.isNull(); c = doc->find(words, c)) {
        const auto block = doc->findBlock(c.selectionStart());
        const auto line = block.layout()->lineForTextPosition(c.selectionStart() - block.position());
        out << QVariantMap{{"from", c.selectionStart()}, {"to", c.selectionEnd()},
                           {"y", doc->documentLayout()->blockBoundingRect(block).top() + (line.isValid() ? line.y() : 0)}};
    }
    return out;
}

void NoteEditing::dressTables()
{
    auto* doc = document();
    doc->setProperty(gui::kTableLineProperty, line_);
    gui::styleNoteTables(doc);
}

// Pictures not on this device yet, asked for once (what the server lacks stays missing)
void NoteEditing::fetchPictures()
{
    auto& ctx = AppContext::get();
    if (fetched_ || !ctx.config().activeTarget())
        return;
    std::vector<std::string> missing;
    for (auto& c : ctx.library().children(library_, ss(key_), "attachment"))
        if (jstr(c, "linkMode") == "embedded_image" && !ctx.library().attachmentFileExists(library_, c))
            missing.push_back(jstr(c, "key"));
    if (missing.empty())
        return;
    fetched_ = true;
    gui::SyncController::downloadFiles(library_, missing, this, [this](const std::map<std::string, std::string>&) {
        if (!document() || saving_.isActive() || active_)
            return;  // (being written in: when it is opened again)
        load(true);
    });
}

void NoteEditing::create()
{
    Json note{{"itemType", "note"}, {"note", ""}};
    if (!parentKey_.isEmpty())
        note["parentItem"] = ss(parentKey_);
    else if (!collection_.isEmpty())
        note["collections"] = Json::array({ss(collection_)});
    item_ = AppContext::get().library().createItem(library_, note);
    key_ = jqs(item_, "key");
    gui::setNoteLink(document(), library_, key_);
    emit keyChanged();
}

void NoteEditing::save()
{
    saving_.stop();
    saving_.setInterval(kSaveAfter);
    auto* doc = document();
    if (!doc || !library_ || !doc->isModified() || !editable())
        return;
    auto html = this->html();
    if (html == saved_ || html == shown_)
        return;
    if (key_.isEmpty() && doc->isEmpty())
        return;  // (nothing written: no note)
    const auto was = std::pair(saved_, shown_);
    try {
        if (key_.isEmpty())
            create();
        saved_ = shown_ = html;  // (it is heard of at once)
        AppContext::get().library().saveNote(library_, item_, ss(html));
        item_["note"] = ss(html);
        doc->setModified(false);
        unsaved_ = false;
    } catch (const std::exception& e) {  // (no room left, say)
        std::tie(saved_, shown_) = was;
        saving_.start(kTryAgain);
        if (!std::exchange(unsaved_, true))
            emit failed(tr("The note cannot be saved: %1. It is tried again as long as it is open.").arg(qs(e.what())));
    }
}

// As it is to be saved. A word the keyboard has taken to work on it is still the note's.
QString NoteEditing::html() const
{
    auto* doc = document();
    if (!held_ || doc->availableUndoSteps() != held_->after)
        return gui::documentToNoteHtml(doc);
    auto* self = const_cast<NoteEditing*>(this);
    ++self->busy_;
    doc->undo();
    auto html = gui::documentToNoteHtml(doc);
    doc->redo();
    --self->busy_;
    return html;
}

// --- what is typed -----------------------------------------------------------------------------------

void NoteEditing::count()
{
    characters_ = document()->characterCount();
    blocks_ = document()->blockCount();
}

void NoteEditing::changed()
{
    if (busy_ || !active_)
        return;
    saving_.start();
    if (settling_)
        return;
    settling_ = true;  // (once the document is done with it)
    QMetaObject::invokeMethod(this, &NoteEditing::settle, Qt::QueuedConnection);
}

void NoteEditing::cursorMoved()
{
    const bool selected = target_->property("selectionStart") != target_->property("selectionEnd");
    if ((selected || selected_) && document() && !document()->rootFrame()->childFrames().isEmpty())
        redraw_.start(redrawAfter());
    selected_ = selected;
    if (busy_)
        return;
    if (!written_.isNull() && !settling_ && cursor().block() != written_.block())
        QMetaObject::invokeMethod(this, [this] { finishLine(); }, Qt::QueuedConnection);
    if (typing_ && !settling_ && cursor().position() != typingAt_)
        typing_.reset();  // (chosen for another place)
    emit moved();
}

void NoteEditing::settle()
{
    if (!settling_)
        return;
    settling_ = false;
    if (behind_ && !held_ && target_->property("preeditText").toString().isEmpty())
        QMetaObject::invokeMethod(this, [this] { load(); }, Qt::QueuedConnection);
    auto* doc = document();
    if (!doc || !active_)
        return;
    int length = doc->characterCount() - characters_;  // (typed: what the change says is the whole line)
    bool line = doc->blockCount() == blocks_ + 1;
    count();
    if (doc->isRedoAvailable()) {  // undone: it is as it was, and no text to be made something of
        emit moved();
        return;
    }
    dressTyped(length);
    countAgain();
    auto c = cursor();
    if (length > 0 && !c.hasSelection()) {
        if (line && c.atBlockStart())
            afterEnter(c);
        else
            typedMarker(c) || typedFormula(c);
    }
    finishLine();
    emit moved();
}

// (as on the desktop: a step of its own, as the line is left)
void NoteEditing::finishLine(bool leaving)
{
    auto* doc = document();
    if (written_.isNull() || !doc || busy_ || held_ || (!leaving && cursor().block() == written_.block()))
        return;
    const auto block = std::exchange(written_, QTextCursor()).block();
    if (doc->isRedoAvailable() || !gui::isAloneInline(block))
        return;
    edit([&](QTextCursor& c) {
        QTextCursor step(c);
        gui::displayIfAlone(step, block);
    });
}

// One taken out with the keyboard: those after it have another number, in the same step
void NoteEditing::countAgain()
{
    auto* doc = document();
    if (held_ || doc->isRedoAvailable())
        return;
    const bool on = doc->availableUndoSteps() == typedSteps_;
    QTextCursor step;
    ++busy_;
    if (gui::countFormulas(doc, [&] {
            step = QTextCursor(doc);
            step.joinPreviousEditBlock();
            return step;
        })) {
        step.endEditBlock();
        if (on)
            typedSteps_ = doc->availableUndoSteps();
    }
    --busy_;
}

// The last letters typed: bold or the like as chosen with nothing selected; and after a link no
// part of it.
void NoteEditing::dressTyped(int length)
{
    auto* doc = document();
    auto c = cursor();
    if (length <= 0 || c.hasSelection() || c.atBlockStart())
        return;
    auto typed = c;
    typed.setPosition(std::max(c.position() - length, c.block().position()));  // (not the line's end before it)
    bool linked = !typed.atBlockStart() && typed.charFormat().isAnchor();
    auto before = typed.charFormat().anchorHref();
    typed.setPosition(c.position(), QTextCursor::KeepAnchor);
    auto after = c;
    bool inside = after.movePosition(QTextCursor::NextCharacter) && !c.atBlockEnd() && after.charFormat().isAnchor() &&
                  after.charFormat().anchorHref() == before;
    bool unlink = linked && !inside && c.charFormat().anchorHref() == before;  // (written after a link: no part of it)
    if (!typing_ && !unlink)
        return;
    const bool on = doc->availableUndoSteps() == typedSteps_;
    ++busy_;
    typed.joinPreviousEditBlock();
    if (unlink)
        typed.setCharFormat(gui::withoutLink(c.charFormat()));
    if (typing_)
        typed.mergeCharFormat(*typing_);
    typed.endEditBlock();
    --busy_;
    if (on)
        typedSteps_ = doc->availableUndoSteps();
    typing_.reset();  // (what follows is as what is before it)
}

std::vector<QTextCharFormat> NoteEditing::formatsOf(int from, int to) const
{
    std::vector<QTextCharFormat> out;
    QTextCursor c(document());
    for (int i = from; i < to; ++i) {
        c.setPosition(i + 1);  // (the letter before the cursor's)
        out.push_back(c.charFormat());
    }
    return out;
}

// What the letters of `text` are to look like that take the place of `was` at `at`: those that
// stay as they were, and new ones as the letter before them, or as what was chosen.
std::vector<QTextCharFormat> NoteEditing::formatsFor(const QString& text, const QString& was,
                                                     const std::vector<QTextCharFormat>& formats, int at) const
{
    if (formats.empty() || qsizetype(formats.size()) != was.size())
        return {};
    const auto least = std::min(text.size(), was.size());
    qsizetype head = 0, tail = 0;
    while (head < least && text[head] == was[head])
        ++head;
    while (tail < least - head && text[text.size() - 1 - tail] == was[was.size() - 1 - tail])
        ++tail;
    auto fresh = gui::textFormatOf(formats[size_t(head ? head - 1 : 0)]);
    if (fresh.isAnchor() && head > 0) {  // (within a link; not after one)
        auto next = head < was.size() ? formats[size_t(head)] : QTextCharFormat();
        if (head == was.size() && at < document()->characterCount() - 1) {
            QTextCursor c(document());
            c.setPosition(at);
            if (!c.atBlockEnd()) {
                c.setPosition(at + 1);
                next = c.charFormat();
            }
        }
        if (next.anchorHref() != fresh.anchorHref())
            fresh = gui::withoutLink(fresh);
    }
    if (typing_)
        fresh.merge(*typing_);
    std::vector<QTextCharFormat> out;
    for (qsizetype i = 0; i < text.size(); ++i)
        out.push_back(i < head ? formats[size_t(i)] : i >= text.size() - tail ? formats[size_t(was.size() - (text.size() - i))] : fresh);
    return out;
}

// Enter: after a heading or a caption a paragraph; in a list item left empty, the list's end.
bool NoteEditing::afterEnter(QTextCursor c)
{
    auto block = c.block(), before = block.previous();
    if (!before.isValid())
        return false;
    bool empty = block.length() <= 1;
    if (before.textList() && before.length() <= 1 && block.textList() && empty) {
        edit([&](QTextCursor& c) {
            c.deletePreviousChar();
            auto bf = c.blockFormat();
            if (auto* l = c.currentList())
                l->remove(c.block());
            bf.setObjectIndex(-1);
            bf.setIndent(0);
            c.setBlockFormat(bf);
        }, true);
        return true;
    }
    bool caption = block.blockFormat().hasProperty(gui::kCaptionProperty);
    bool centred = empty && (block.blockFormat().alignment() & Qt::AlignHCenter);
    if (!(empty && block.blockFormat().headingLevel() > 0) && !caption && !centred)
        return false;
    edit([&](QTextCursor& c) {
        if (caption)
            gui::setCaption(c.block(), false);
        gui::applyHeading(c, 0);
        if (centred) {
            auto bf = c.blockFormat();
            bf.setAlignment(Qt::AlignLeft);
            c.setBlockFormat(bf);
        }
        evenOut(c.block());
    }, true);
    return true;
}

// "# ", "- ", "1. ", "> " at the start of a line, as on the desktop
bool NoteEditing::typedMarker(QTextCursor c)
{
    auto before = c.block().text().left(c.positionInBlock());
    static const QRegularExpression re(R"(^(#{1,3}|[-*+]|\d{1,3}[.)]|>) $)");
    auto m = re.match(before);
    if (!m.hasMatch())
        return false;
    auto marker = m.captured(1);
    bool item = marker[0] != '#' && marker[0] != '>';
    if (item && c.currentList())
        return false;
    edit([&](QTextCursor& c) {
        c.setPosition(c.block().position(), QTextCursor::KeepAnchor);
        c.removeSelectedText();
    });
    if (marker[0] == '#')
        setHeading(int(marker.size()));
    else if (marker[0] == '>')
        toggleQuote();
    else
        toggleList(marker[0].isDigit() ? 2 : 1);
    return true;
}

// A $ that closes a formula makes it one
bool NoteEditing::typedFormula(QTextCursor c)
{
    auto before = c.block().text().left(c.positionInBlock());
    if (!before.endsWith('$'))
        return false;
    static const QRegularExpression display(R"((?:^|[^\\$])(\$\$([^$]*\S[^$]*)\$\$)$)");
    static const QRegularExpression inline_(R"((?:^|[^\\$])(\$([^\s$](?:[^$]*[^\s$\\])?)\$)$)");
    auto m = display.match(before);
    bool big = m.hasMatch();
    if (!big)
        m = inline_.match(before);
    if (!m.hasMatch())
        return false;
    edit([&](QTextCursor& c) {
        c.setPosition(c.block().position() + int(m.capturedStart(1)));
        c.setPosition(c.block().position() + int(m.capturedEnd(1)), QTextCursor::KeepAnchor);
        insertFormula(c, gui::asNewFormula(m.captured(2).trimmed(), big), big);
        if (!big) {
            written_ = c;
            written_.setPosition(c.position() - 1);
        }
    });
    return true;
}

void NoteEditing::insertFormula(QTextCursor& c, const QString& latex, bool display)
{
    auto text = gui::textFormatOf(c.charFormat());
    c.removeSelectedText();
    c.insertImage(gui::mathFormat(latex, display, text));
    // alone on its line: in the middle, and a line after it to write on
    if (display && c.block().length() == 2 && !c.currentList() && !c.currentTable()) {
        auto bf = c.blockFormat();
        bf.setAlignment(Qt::AlignHCenter);
        c.setBlockFormat(bf);
        if (!c.block().next().isValid()) {
            c.insertBlock();
            bf.setAlignment(Qt::AlignLeft);
            c.setBlockFormat(bf);
        } else {
            c.movePosition(QTextCursor::NextBlock);
        }
        c.setCharFormat(text);
    }
}

bool NoteEditing::deletedAtTable(const QKeyEvent* key)
{
    auto c = cursor();
    ++busy_;
    const bool done = gui::deleteAtTable(c, key) || gui::deleteFormula(c, key);
    --busy_;
    if (!done)
        return false;
    countAgain();
    count();
    setCursor(c);
    if (document()->isModified())
        saving_.start();
    emit moved();
    emit undoable();
    return true;
}

bool NoteEditing::eventFilter(QObject* o, QEvent* e)
{
    if (e->type() == QEvent::KeyPress && active_ && static_cast<QKeyEvent*>(e)->matches(QKeySequence::Paste)) {
        paste();  // (the system's own menu sends it too)
        return true;
    }
    if (e->type() == QEvent::KeyPress && active_ && static_cast<QKeyEvent*>(e)->matches(QKeySequence::Undo)) {
        undo();
        return true;
    }
    if (e->type() == QEvent::KeyPress && active_ && static_cast<QKeyEvent*>(e)->matches(QKeySequence::Redo)) {
        redo();
        return true;
    }
    if (e->type() == QEvent::KeyPress && active_ && document() && deletedAtTable(static_cast<QKeyEvent*>(e)))
        return true;
    if (e->type() == QEvent::InputMethod && active_ && !sending_ && document()) {
        // (some keyboards take the letter before the cursor away themselves, also out of the cell before)
        auto* im = static_cast<QInputMethodEvent*>(e);
        const int at = cursor().position(), from = at + im->replacementStart();
        if (im->replacementLength() > 0 && im->commitString().isEmpty() && im->preeditString().isEmpty() && from >= 0 && from < at &&
            !gui::sameCell(document(), from, at)) {
            QKeyEvent back(QEvent::KeyPress, Qt::Key_Backspace, Qt::NoModifier);
            deletedAtTable(&back);
            return true;
        }
    }
    if (e->type() == QEvent::InputMethod && (active_ || held_) && !sending_ && document()) {
        input(static_cast<QInputMethodEvent*>(e));
        return true;
    }
    return QObject::eventFilter(o, e);
}

// The keyboard's own looks (it underlines the word) over the letters' own
static QList<QInputMethodEvent::Attribute> dressed(const QList<QInputMethodEvent::Attribute>& attributes,
                                                   const std::vector<QTextCharFormat>& formats)
{
    QList<QInputMethodEvent::Attribute> out;
    auto all = formats;
    for (auto& a : attributes) {
        if (a.type != QInputMethodEvent::TextFormat) {
            out << a;
            continue;
        }
        for (int i = std::max(0, a.start); i < std::min(int(all.size()), a.start + a.length); ++i)
            all[size_t(i)].merge(qvariant_cast<QTextFormat>(a.value).toCharFormat());
    }
    for (int i = 0, end = 0, size = int(all.size()); i < size; i = end) {
        while (++end < size && all[size_t(end)] == all[size_t(i)]) {}
        out << QInputMethodEvent::Attribute(QInputMethodEvent::TextFormat, i, end - i, all[size_t(i)]);
    }
    return out;
}

// What a keyboard on the screen writes. Every letter is a step to undo of its own there; here
// a word is. And a word taken out and put back as it was is no change at all: it would lose
// its formats, and undoing would put it there twice.
void NoteEditing::input(QInputMethodEvent* e)
{
    auto* doc = document();
    sending_ = true;
    auto send = [&](QInputMethodEvent& event) { QCoreApplication::sendEvent(target_, &event); };
    const int before = doc->availableUndoSteps();
    const int cursor = target_->property("cursorPosition").toInt();
    const auto& text = e->commitString();
    if (held_ && before != held_->after)
        held_.reset();
    if (held_ && text == held_->text && !e->replacementLength() && cursor == held_->at) {
        const int end = held_->at + int(text.size());
        const Held was = *held_;
        held_.reset();
        ++busy_;
        doc->undo();
        doc->clearUndoRedoStacks(QTextDocument::RedoStack);
        doc->setModified(was.modified);
        --busy_;
        inner_.erase(was.steps);
        typedSteps_ = was.on ? was.steps : -1;
        typedTo_ = typingAt_ = end;
        target_->setProperty("cursorPosition", end);
        QInputMethodEvent rest(e->preeditString(), e->attributes());
        send(rest);
        count();
        sending_ = false;
        if (behind_)
            QMetaObject::invokeMethod(this, [this] { load(); }, Qt::QueuedConnection);
        emit undoable();
        return;
    }
    const int from = cursor + e->replacementStart(), length = e->replacementLength();
    QString replaced;
    std::vector<QTextCharFormat> formats;  // of what is taken or replaced
    if (length > 0 && from >= 0 && from + length < doc->characterCount()) {
        if (settling_)  // (the last letters may not have theirs yet)
            dressTyped(doc->characterCount() - characters_);
        QTextCursor c(doc);
        c.setPosition(from);
        c.setPosition(from + length, QTextCursor::KeepAnchor);
        replaced = c.selectedText();
        formats = formatsOf(from, from + length);
    }
    const bool take = text.isEmpty() && !replaced.isEmpty() && e->preeditString() == replaced;
    const bool away = text.isEmpty() && length > 0 && !take;
    const bool selected = target_->property("selectionStart") != target_->property("selectionEnd");
    // Goes on with what was typed before it: the word held, a letter more of a word, one less
    bool on = before == typedSteps_ && !selected;
    if (on && !held_)
        on = away ? typedAway_ && from + length == typedTo_
                  : !typedAway_ && (take ? from + length : length ? from : cursor) == typedTo_;
    if (on && !held_ && !text.isEmpty() && cursor > 0 && doc->characterAt(cursor - 1).isSpace() && !text.at(0).isSpace())
        on = false;  // (the next word)
    const bool modified = doc->isModified();
    const bool wasHeld = held_.has_value();
    // The word comes back as it was: the text control would write it as what is before it
    const int at = length ? from : cursor;
    std::vector<QTextCharFormat> dress;
    if (!text.isEmpty() && !selected) {
        dress = held_ && at == held_->at ? formatsFor(text, held_->text, held_->formats, at)
                                         : formatsFor(text, replaced, formats, at + length);
        if (dress.empty() && typing_ && !length) {
            auto as = gui::textFormatOf(this->cursor().charFormat());
            as.merge(*typing_);
            dress.assign(size_t(text.size()), as);
        }
    }
    const auto shown = held_ && !take && text.isEmpty() ? formatsFor(e->preeditString(), held_->text, held_->formats, at)
                       : take                           ? formats
                                                        : std::vector<QTextCharFormat>();
    taking_ = take;
    if (!dress.empty()) {
        QInputMethodEvent none;
        send(none);
        ++busy_;
        QTextCursor c(doc);
        c.beginEditBlock();
        c.setPosition(at);
        c.setPosition(at + length, QTextCursor::KeepAnchor);
        c.removeSelectedText();
        for (int i = 0, end = 0, size = int(dress.size()); i < size; i = end) {
            while (++end < size && dress[size_t(end)] == dress[size_t(i)]) {}
            c.insertText(text.mid(i, end - i), dress[size_t(i)]);
        }
        c.endEditBlock();
        --busy_;
        typing_.reset();
        setCursor(c);
        changed();
        if (!e->preeditString().isEmpty()) {
            QInputMethodEvent rest(e->preeditString(), e->attributes());
            send(rest);
        }
    } else if (!shown.empty()) {
        QInputMethodEvent looks(e->preeditString(), dressed(e->attributes(), shown));
        looks.setCommitString(text, e->replacementStart(), length);
        send(looks);
    } else {
        send(*e);
    }
    if (typing_ && take)
        typingAt_ = at;
    sending_ = taking_ = false;
    const int after = doc->availableUndoSteps();
    if (after == before)
        return;  // (only what is shown while it is written)
    if (on || wasHeld)
        inner_.insert(before);
    held_.reset();
    if (take)
        held_ = Held{before, after, from, replaced, modified, on || wasHeld, formats};
    typedSteps_ = after;
    typedTo_ = target_->property("cursorPosition").toInt();
    typedAway_ = away;
    emit undoable();
}

// Another step to undo: those that were undone are gone.
void NoteEditing::stepAdded()
{
    if (!taking_)
        undone_.clear();
    if (undoneTo_ < 0)
        return;
    inner_.erase(inner_.upper_bound(undoneTo_), inner_.end());
    undoneTo_ = -1;
}

bool NoteEditing::canUndo() const
{
    auto* doc = document();
    if (!doc || !doc->isUndoAvailable())
        return false;
    // (a word only taken: nothing was changed)
    return !(held_ && held_->steps == 0 && held_->after == doc->availableUndoSteps() &&
             target_->property("preeditText").toString() == held_->text);
}

// (Qt can tell of less than an undo changed, see NoteLayout, and the TextEdit draws only that anew)
void NoteEditing::drawAll()
{
    QMetaObject::invokeMethod(target_, "updateWholeDocument");
}

// (a long note takes 0.1 s on an older phone: not while one writes)
int NoteEditing::redrawAfter() const { return document()->characterCount() < 3000 ? 120 : 800; }

// How far a place of the text is from what is seen of it
qreal NoteEditing::away(qreal y) const { return std::max({0.0, y - (seenFrom_ + seenHeight_), seenFrom_ - y}); }

// A formula is to be drawn (by the thread that draws, this one waiting for it): not now if it is
// more than a screen away. drawWaiting() draws it.
bool NoteEditing::drawnLater(int position)
{
    if (seenHeight_ <= 0)
        return false;
    const qreal y = document()->documentLayout()->blockBoundingRect(document()->findBlock(position)).center().y();
    if (away(y) < seenHeight_)
        return false;
    QTextCursor at(document());
    at.setPosition(position);
    waiting_.push_back({at, y});
    if (waiting_.size() == 1)
        QMetaObject::invokeMethod(&drawing_, [this] { drawing_.start(400); }, Qt::QueuedConnection);  // (the page is there first)
    return true;
}

void NoteEditing::setSeenFrom(qreal y)
{
    seenFrom_ = y;
    moved_.start();
    if ((!waiting_.empty() || !drawn_.empty()) && (!drawing_.isActive() || drawing_.remainingTime() > 8))
        drawing_.start(0);
}

// The nearest first, a few at a time, so that a finger on the page is not kept waiting. They are
// shown together: each time one is, the whole page is put together anew (0.1 s on an older phone).
void NoteEditing::drawWaiting()
{
    auto* doc = document();
    if (!doc) {
        waiting_.clear();
        drawn_.clear();
        return;
    }
    auto nearest = [this](const std::vector<Waiting>& from) {
        return std::min_element(from.begin(), from.end(), [this](auto& a, auto& b) { return away(a.y) < away(b.y); });
    };
    QElapsedTimer spent;
    spent.start();
    const int most = moved_.isValid() && moved_.elapsed() < 200 ? 5 : 12;  // (ms; the page moves, or not)
    while (!waiting_.empty() && spent.elapsed() < most) {
        const auto next = nearest(waiting_);
        QTextCursor c(next->at);
        if (c.movePosition(QTextCursor::NextCharacter); c.charFormat().isImageFormat())
            images_->drawAhead(doc, c.position() - 1, c.charFormat());
        drawn_.push_back(*next);
        waiting_.erase(next);
    }
    const bool more = !waiting_.empty() && away(nearest(waiting_)->y) < seenHeight_;  // (of what is seen, or soon)
    if (!drawn_.empty() && !more && (waiting_.empty() || away(nearest(drawn_)->y) < seenHeight_)) {
        int last = -1;
        for (auto& one : drawn_)
            if (const auto block = one.at.block(); block.blockNumber() != std::exchange(last, block.blockNumber()))
                emit doc->documentLayout()->updateBlock(block);
        drawn_.clear();
    }
    if (!waiting_.empty())
        drawing_.start(4);
}

void NoteEditing::undo()
{
    auto* doc = document();
    if (!doc || !active_)
        return;
    QGuiApplication::inputMethod()->commit();
    settle();
    if (!doc->isUndoAvailable())
        return;
    if (undone_.size() >= kUndone)
        undone_.erase(undone_.begin());
    undone_.push_back({std::shared_ptr<QTextDocument>(doc->clone()), target_->property("cursorPosition").toInt()});
    do
        QMetaObject::invokeMethod(target_, "undo");
    while (doc->isUndoAvailable() && inner_.count(doc->availableUndoSteps()));
    drawAll();
    undoneTo_ = doc->availableUndoSteps();
    typedSteps_ = -1;
    emit undoable();
}

bool NoteEditing::canRedo() const
{
    auto* doc = document();
    return doc && (doc->isRedoAvailable() || !undone_.empty());
}

void NoteEditing::redo()
{
    auto* doc = document();
    if (!doc || !active_)
        return;
    QGuiApplication::inputMethod()->commit();
    if (doc->isRedoAvailable()) {
        const QString before = doc->toRawText();
        do
            QMetaObject::invokeMethod(target_, "redo");
        while (doc->isRedoAvailable() && inner_.count(doc->availableUndoSteps()));
        drawAll();
        // after what came back (Qt: at the top, if its looks were set as well)
        if (const QString now = doc->toRawText(); now != before) {
            const auto least = std::min(before.size(), now.size());
            const auto same = std::mismatch(before.begin(), before.begin() + least, now.begin()).first - before.begin();
            const auto left = std::mismatch(now.rbegin(), now.rbegin() + (least - same), before.rbegin()).first - now.rbegin();
            target_->setProperty("cursorPosition", int(now.size() - left));
        }
        undoneTo_ = doc->isRedoAvailable() ? doc->availableUndoSteps() : -1;
        if (!undone_.empty())
            undone_.pop_back();
    } else if (!undone_.empty()) {
        auto all = std::exchange(undone_, {});
        auto last = all.back();
        all.pop_back();
        edit([&](QTextCursor& c) {
            c.select(QTextCursor::Document);
            c.removeSelectedText();
            c.insertFragment(QTextDocumentFragment(last.document.get()));
            auto first = last.document->begin();
            auto bf = first.blockFormat();
            QTextCursor top(doc->begin());
            // (its list is another in this document; an empty line of one is put in none, or left
            // in that of the text before)
            const auto* list = first.textList();
            auto next = doc->begin().next();
            const bool more = list && first.next().isValid() && first.next().textList() == list && next.isValid() && next.textList();
            bf.setObjectIndex(!list ? -1 : more ? next.blockFormat().objectIndex() : top.blockFormat().objectIndex());
            top.setBlockFormat(bf);
            if (list && !more && (!top.currentList() || top.currentList()->format() != list->format()))
                top.createList(list->format());
            top.setBlockCharFormat(first.charFormat());
            c.setPosition(std::min(last.cursor, doc->characterCount() - 1));
        });
        undone_ = std::move(all);
    }
    emit undoable();
}

void NoteEditing::paste()
{
    auto* mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || !active_)
        return;
    if (!mime->hasHtml() && !mime->hasText()) {
        if (auto picture = gui::pictureFromMime(mime); !picture.isNull())
            placePicture(picture);
        return;
    }
    QTextDocument text;
    if (mime->hasHtml()) {
        text.setDefaultStyleSheet(gui::noteStyleSheet());
        text.setHtml(gui::tableHeadersForEditor(gui::mathMarkupToImages(mime->html())));
    } else {
        gui::readText(mime->text(), gui::looksLikeMarkdown(mime->text()), &text);
    }
    if (text.isEmpty())
        return;
    if (mime->hasHtml())
        gui::formulasFromText(&text);
    gui::asNote(&text, true, ground_, link_);
    edit([&](QTextCursor& c) {
        bool emptyLine = c.block().length() <= 1;
        c.removeSelectedText();
        int from = c.position();
        c.insertFragment(QTextDocumentFragment(&text));
        if (emptyLine && !document()->findBlock(from).blockFormat().hasProperty(gui::kCaptionProperty)) {
            auto bf = text.begin().blockFormat();
            bf.setObjectIndex(-1);  // (a list of that document's)
            QTextCursor first(document()->findBlock(from));
            if (!first.currentList())
                first.setBlockFormat(bf);
        }
        evenOut(from, c.position());
        dressTables();
    });
}

// --- the bar ----------------------------------------------------------------------------------------

void NoteEditing::toggle(const QString& what)
{
    if (!document() || !active_)
        return;
    QTextCharFormat f;
    if (what == "bold")
        f.setFontWeight(bold() ? QFont::Normal : QFont::Bold);
    else if (what == "italic")
        f.setFontItalic(!italic());
    else if (what == "underline")
        f.setFontUnderline(!underline());
    else if (what == "strike")
        f.setFontStrikeOut(!strike());
    else
        return;
    if (cursor().hasSelection()) {
        edit([&](QTextCursor& c) { c.mergeCharFormat(f); });
        return;
    }
    QGuiApplication::inputMethod()->commit();
    settle();
    auto next = typing_.value_or(QTextCharFormat());
    next.merge(f);
    typing_ = next;
    typingAt_ = cursor().position();
    emit moved();
}

void NoteEditing::setHeading(int level)
{
    edit([&](QTextCursor& c) {
        auto* doc = document();
        int last = doc->findBlock(c.selectionEnd()).blockNumber();
        for (auto b = doc->findBlock(c.selectionStart()); b.isValid() && b.blockNumber() <= last; b = b.next()) {
            if (b.blockFormat().hasProperty(gui::kCaptionProperty))
                gui::setCaption(b, false);
            if (level > 0 && b.textList()) {
                b.textList()->remove(b);
                auto bf = b.blockFormat();
                bf.setIndent(0);
                QTextCursor(b).setBlockFormat(bf);
            }
            gui::applyHeading(QTextCursor(b), level);
            evenOut(b);
        }
    });
    typing_.reset();
    emit moved();
}

void NoteEditing::toggleList(int kind)
{
    bool same = list() == kind;
    edit([&](QTextCursor& c) {
        auto* doc = document();
        int first = doc->findBlock(c.selectionStart()).blockNumber(), last = doc->findBlock(c.selectionEnd()).blockNumber();
        if (same) {
            for (int i = first; i <= last; ++i) {
                auto b = doc->findBlockByNumber(i);
                if (auto* l = b.textList())
                    l->remove(b);
                auto bf = b.blockFormat();
                bf.setIndent(0);
                QTextCursor(b).setBlockFormat(bf);
            }
            return;
        }
        for (int i = first; i <= last; ++i)
            if (auto b = doc->findBlockByNumber(i); b.blockFormat().headingLevel() > 0)
                gui::applyHeading(QTextCursor(b), 0);
        auto style = kind == 2 ? QTextListFormat::ListDecimal : QTextListFormat::ListDisc;
        // more of the list just above it, if there is one of the kind
        auto above = doc->findBlockByNumber(first).previous();
        if (auto* l = above.isValid() ? above.textList() : nullptr; l && l->format().style() == style) {
            for (int i = first; i <= last; ++i)
                l->add(doc->findBlockByNumber(i));
            return;
        }
        QTextListFormat f;
        f.setStyle(style);
        c.createList(f);
    });
}

void NoteEditing::toggleQuote()
{
    bool on = !quote();
    edit([&](QTextCursor& c) {
        auto* doc = document();
        int last = doc->findBlock(c.selectionEnd()).blockNumber();
        for (auto b = doc->findBlock(c.selectionStart()); b.isValid() && b.blockNumber() <= last; b = b.next()) {
            auto bf = b.blockFormat();
            bf.setLeftMargin(on ? 24 : 0);
            bf.setRightMargin(0);
            QTextCursor(b).setBlockFormat(bf);
        }
    });
}

QVariantMap NoteEditing::formulaAt(qreal x, qreal y) const
{
    auto* doc = document();
    if (!doc)
        return {};
    QPointF pt(x - target_->property("leftPadding").toReal(), y - target_->property("topPadding").toReal());
    QString latex;
    bool display = false;
    if (!gui::parseMathResourceName(doc->documentLayout()->formatAt(pt).toImageFormat().name(), &latex, &display))
        return {};
    int near = doc->documentLayout()->hitTest(pt, Qt::FuzzyHit);
    for (int at : {near, near - 1, near + 1}) {
        if (at < 0 || at >= doc->characterCount() - 1)
            continue;
        QTextCursor c(doc);
        c.setPosition(at + 1);
        if (doc->characterAt(at) == QChar::ObjectReplacementCharacter &&
            gui::parseMathResourceName(c.charFormat().toImageFormat().name(), &latex, &display))
            return {{"at", at}, {"latex", latex}, {"display", display}};
    }
    return {};
}

void NoteEditing::putFormula(const QString& latex, bool display, int at)
{
    auto text = latex.trimmed();
    if (text.isEmpty() && at < 0)
        return;
    edit([&](QTextCursor& c) {
        if (at >= 0) {
            c.setPosition(at);
            c.setPosition(at + 1, QTextCursor::KeepAnchor);
        } else if (c.selectedText().contains(QChar::ObjectReplacementCharacter)) {
            c.clearSelection();
        }
        if (text.isEmpty())
            c.removeSelectedText();
        else
            insertFormula(c, text, display);
    });
}

void NoteEditing::putFormulaAs(const QString& latex, bool display, bool numbered, int at)
{
    auto tag = readFormulaTag(ss(latex.trimmed()));
    if (!display || !numbered)
        tag = {tag.body};
    else if (!tag.tagged && !tag.body.empty())
        tag.tagged = tag.counted = true;
    putFormula(qs(withFormulaTag(tag)), display, at);
}

QVariantMap NoteEditing::formulaNumbers() const
{
    if (!document())
        return {};
    const auto numbers = gui::formulaNumbers(document());
    return {{"without", numbers.without}, {"counted", numbers.counted}, {"written", numbers.written}};
}

void NoteEditing::numberFormulas(bool on)
{
    auto* doc = document();
    if (!doc || !editable())
        return;
    if (active_) {
        QGuiApplication::inputMethod()->commit();
        settle();
    }
    ++busy_;
    QTextCursor c(doc);
    c.beginEditBlock();
    gui::setFormulasNumbered(c, on);
    gui::countFormulas(doc, [&] { return c; });
    c.endEditBlock();
    --busy_;
    count();
    drawAll();
    save();
    emit moved();
}

QVariantList NoteEditing::formulas() const
{
    QVariantList out;
    if (auto* doc = document())
        for (auto& f : gui::formulasOf(doc))
            out << QVariantMap{{"at", f.at}, {"latex", f.latex}, {"number", f.number}};
    return out;
}

static void insertPlaceLink(QTextCursor& c, const QString& words, const QString& url, const QColor& colour)
{
    const auto plain = gui::withoutLink(gui::textFormatOf(c.charFormat()));
    auto f = plain;
    f.setAnchor(true);
    f.setAnchorHref(url);
    f.setFontUnderline(true);
    f.setForeground(colour);
    c.insertText(words, f);
    c.setCharFormat(plain);
}

void NoteEditing::referToFormula(int at)
{
    if (document() && document()->property(gui::kNoteLinkProperty).toString().isEmpty() && key_.isEmpty()) {
        create();  // (a new note: it has a link once it is one)
        gui::setNoteLink(document(), library_, key_);
    }
    edit([&](QTextCursor& c) {
        if (const auto url = gui::linkToFormula(c, at); !url.isEmpty())
            insertPlaceLink(c, gui::wordsOfPlace(document(), url), url, link_);
    });
}

void NoteEditing::referToHeading(const QString& words)
{
    edit([&](QTextCursor& c) {
        if (const auto url = gui::linkToHeading(document(), words); !url.isEmpty())
            insertPlaceLink(c, words, url, link_);
    });
}

qreal NoteEditing::placeOf(const QString& url) const
{
    auto* doc = document();
    if (!doc || !gui::isPlaceHere(doc, url))
        return -2;
    const int at = gui::placeOfLink(doc, url);
    return at < 0 ? -1 : doc->documentLayout()->blockBoundingRect(doc->findBlock(at)).top();
}

int NoteEditing::lastPlace() const { return library_ ? gui::keptNotePlace(library_, key_, document()) : 0; }

void NoteEditing::keepPlace(int position)
{
    if (library_)
        gui::keepNotePlace(library_, key_, document(), position);
}

QString NoteEditing::link() const
{
    auto f = format();
    return f.isAnchor() ? f.anchorHref() : QString();
}

void NoteEditing::setLink(const QString& address)
{
    auto url = address.trimmed();
    edit([&](QTextCursor& c) {
        if (!c.hasSelection() && c.charFormat().isAnchor()) {  // the link the cursor is in, all of it
            auto href = c.charFormat().anchorHref();
            for (auto it = c.block().begin(); !it.atEnd(); ++it) {
                auto f = it.fragment();
                if (f.charFormat().anchorHref() == href && f.contains(c.position() - 1)) {
                    c.setPosition(f.position());
                    c.setPosition(f.position() + f.length(), QTextCursor::KeepAnchor);
                    break;
                }
            }
        }
        if (url.isEmpty()) {
            auto f = gui::withoutLink(c.charFormat());
            if (c.hasSelection())
                c.setCharFormat(f);
            return;
        }
        QTextCharFormat f;
        f.setAnchor(true);
        f.setAnchorHref(url.contains(QRegularExpression("^[a-zA-Z][a-zA-Z0-9+.-]*:")) ? url : "https://" + url);
        f.setFontUnderline(true);
        f.setForeground(link_);
        if (c.hasSelection()) {
            c.mergeCharFormat(f);
            c.setPosition(c.selectionEnd());
        } else {
            auto plain = gui::textFormatOf(c.charFormat());  // (after a formula or a picture: text)
            c.insertText(url, f);
            c.insertText(" ", gui::withoutLink(plain));
        }
    });
}

void NoteEditing::addPicture(const QUrl& file)
{
    QString error;
    auto picture = gui::pictureFromFile(file.isLocalFile() ? file.toLocalFile() : file.toString(), &error);
    if (picture.isNull())
        emit failed(tr("This picture cannot be put in the note: %1").arg(error));
    else
        placePicture(picture);
}

bool NoteEditing::hasPhotoLibrary() const
{
#ifdef Q_OS_IOS
    return true;
#else
    return false;
#endif
}

void NoteEditing::choosePhoto()
{
#ifdef Q_OS_IOS
    pickPhoto([self = QPointer<NoteEditing>(this)](const QString& file, const QString& error) {
        if (self && !error.isEmpty())
            emit self->failed(tr("This picture cannot be put in the note: %1").arg(error));
        else if (self)
            self->addPicture(QUrl::fromLocalFile(file));
        QFile::remove(file);
    });
#endif
}

// A picture on a line of its own, stored beside the note as the desktop stores it. A camera's
// is made smaller: it is read on a screen, and synced.
void NoteEditing::placePicture(const gui::PictureFile& picture)
{
    if (!active_ || !document())
        return;
    QByteArray bytes = picture.bytes;
    bool jpeg = bytes.startsWith("\xff\xd8");
    if (std::max(picture.size.width(), picture.size.height()) > kLargestPicture) {
        auto image = QImage::fromData(bytes).scaled(kLargestPicture, kLargestPicture, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        QBuffer out(&bytes);
        out.open(QIODevice::WriteOnly | QIODevice::Truncate);
        image.save(&out, jpeg ? "JPEG" : "PNG", jpeg ? 88 : -1);
    }
    auto& lib = AppContext::get().library();
    auto key = newKey();
    auto name = jpeg ? std::string("image.jpg") : std::string("image.png");
    auto dir = lib.storageDir() / key;
    std::error_code e;
    fs::create_directories(dir, e);
    QFile file(gui::qpath(dir / name));
    if (e || !file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size()) {
        emit failed(tr("The picture cannot be saved: %1").arg(file.errorString()));
        return;
    }
    file.close();
    try {
        if (key_.isEmpty())
            create();
        lib.createItem(library_,
                       Json{{"key", key}, {"itemType", "attachment"}, {"linkMode", "embedded_image"}, {"parentItem", ss(key_)},
                            {"contentType", jpeg ? "image/jpeg" : "image/png"}, {"filename", name}, {"md5", md5File(dir / name)},
                            {"mtime", QFileInfo(file).lastModified().toMSecsSinceEpoch()}});
    } catch (const std::exception& e) {
        emit failed(tr("The picture cannot be saved: %1").arg(qs(e.what())));
        return;
    }
    QTextImageFormat f;
    f.setName("attachment:" + qs(key));
    document()->addResource(QTextDocument::ImageResource, QUrl(f.name()), QImage::fromData(bytes));
    edit([&](QTextCursor& c) {
        c.setPosition(c.selectionEnd());
        auto text = gui::textFormatOf(c.charFormat());
        if (c.block().length() > 1 && !(c.atBlockEnd() && !gui::pictureRow(c.block()).empty())) {
            c.movePosition(QTextCursor::EndOfBlock);
            c.insertBlock();
        }
        if (c.blockFormat().headingLevel() > 0)
            gui::applyHeading(c, 0);
        c.insertImage(f);
        if (c.block().next().isValid())
            c.movePosition(QTextCursor::NextBlock);
        else
            c.insertBlock(c.blockFormat(), text);
        evenOut(c.block());
    });
}

// The room around a line of what kind it is now (see styleSheet)
void NoteEditing::evenOut(QTextBlock block)
{
    auto bf = block.blockFormat();
    qreal above = bf.headingLevel() > 0 ? kAboveHeading : 0;
    if (bf.topMargin() == above && bf.bottomMargin() == kBelow)
        return;
    bf.setTopMargin(above);
    bf.setBottomMargin(kBelow);
    QTextCursor(block).setBlockFormat(bf);
}

void NoteEditing::evenOut(int from, int to)
{
    for (auto b = document()->findBlock(from); b.isValid() && b.position() <= to; b = b.next())
        if (!QTextCursor(b).currentTable())
            evenOut(b);
}

} // namespace on::mobile
