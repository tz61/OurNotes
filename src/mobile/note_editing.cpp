#include "mobile/note_editing.h"

#include <QAbstractTextDocumentLayout>
#include <QBuffer>
#include <QClipboard>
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

#include "core/hash.h"
#include "core/schema.h"
#include "gui/app_context.h"
#include "gui/common.h"
#include "gui/math_render.h"
#include "gui/note_html.h"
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
constexpr int kLargestPicture = 2000;   // pixels: a photo is put in no larger
constexpr qreal kBelow = 6, kAboveHeading = 12;

// The room around paragraphs on a phone (not part of the note: it is not saved)
QString styleSheet()
{
    return QString("p, ul, ol, li, pre, blockquote { margin-top: 0px; margin-bottom: %1px; }"
                   "h1, h2, h3, h4, h5, h6 { margin-top: %2px; margin-bottom: %1px; }")
        .arg(kBelow).arg(kAboveHeading);
}
} // namespace

NoteEditing::NoteEditing(QObject* parent) : QObject(parent)
{
    saving_.setSingleShot(true);
    saving_.setInterval(kSaveAfter);
    connect(&saving_, &QTimer::timeout, this, &NoteEditing::save);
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
    if (auto* doc = document()) {
        item->installEventFilter(this);
        connect(doc, &QTextDocument::contentsChange, this, &NoteEditing::changed);
        connect(item, SIGNAL(cursorPositionChanged()), this, SLOT(cursorMoved()));
        connect(item, SIGNAL(selectedTextChanged()), this, SLOT(cursorMoved()));
        auto* images = gui::FittedImageHandler::install(doc, doc);
        images->setQuick(true);
        images->setColorSource([this] { return gui::formulaColor(ink_); });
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
            ++busy_;
            gui::adaptNoteColors(doc, ground_, link_);
            doc->markContentsDirty(0, doc->characterCount());
            --busy_;
        }
    }, Qt::QueuedConnection);
}

void NoteEditing::setActive(bool active)
{
    if (active_ == active)
        return;
    active_ = active;
    if (!active) {
        QGuiApplication::inputMethod()->commit();
        settle();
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
    if (typing_)
        f.merge(*typing_);
    return f;
}

int NoteEditing::list() const
{
    auto* l = cursor().currentList();
    return !l ? 0 : l->format().style() <= QTextListFormat::ListDecimal && l->format().style() > QTextListFormat::ListStyleUndefined &&
                        l->format().style() != QTextListFormat::ListDisc && l->format().style() != QTextListFormat::ListCircle &&
                        l->format().style() != QTextListFormat::ListSquare
                    ? 2
                    : 1;
}

// --- there and back ---------------------------------------------------------------------------------

void NoteEditing::load(bool force)
{
    auto* doc = document();
    if (!doc || !library_)
        return;
    QString html;
    if (!key_.isEmpty()) {
        auto note = AppContext::get().library().item(library_, ss(key_));
        if (!note || jbool(*note, "deleted") || jint(*note, "deleted")) {
            if (!force)
                emit gone();
            return;
        }
        html = jqs(*note, "note");
        fetchPictures();
    }
    if (!force && (html == saved_ || html == shown_))
        return;
    if (!force && saving_.isActive())
        return;  // (being written here: that is saved over it, as on the desktop)
    ++busy_;
    int at = target_->property("cursorPosition").toInt();
    doc->setDefaultStyleSheet(styleSheet());
    doc->setHtml(gui::noteHtmlForEditor(html, library_, doc));
    // (pictures not here: Qt Quick would go to fetch them, and show the sign of a missing file)
    static const QRegularExpression picture("data-attachment-key=\"([A-Za-z0-9]+)\"");
    auto& lib = AppContext::get().library();
    for (auto m : picture.globalMatch(html))
        if (auto a = lib.item(library_, ss(m.captured(1))); !a || !lib.attachmentFileExists(library_, *a))
            doc->addResource(QTextDocument::ImageResource, QUrl("attachment:" + m.captured(1)), QImage());
    gui::prepareNote(doc);
    gui::adaptNoteColors(doc, ground_, link_);
    doc->clearUndoRedoStacks();
    doc->setModified(false);
    --busy_;
    saved_ = html;
    shown_ = gui::documentToNoteHtml(doc);
    count();
    typing_.reset();
    target_->setProperty("cursorPosition", std::min(at, doc->characterCount() - 1));
    emit moved();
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
    key_ = jqs(AppContext::get().library().createItem(library_, note), "key");
    emit keyChanged();
}

void NoteEditing::save()
{
    saving_.stop();
    auto* doc = document();
    if (!doc || !library_ || !doc->isModified() || !editable())
        return;
    auto html = gui::documentToNoteHtml(doc);
    if (html == saved_ || html == shown_)
        return;
    if (key_.isEmpty()) {
        if (doc->isEmpty())
            return;  // (nothing written: no note)
        create();
    }
    saved_ = shown_ = html;
    doc->setModified(false);
    AppContext::get().library().updateItem(library_, ss(key_), [&](Json& d) { d["note"] = ss(html); });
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
    if (busy_)
        return;
    if (typing_ && !settling_ && cursor().position() != typingAt_)
        typing_.reset();  // (chosen for another place)
    emit moved();
}

void NoteEditing::settle()
{
    if (!settling_)
        return;
    settling_ = false;
    auto* doc = document();
    if (!doc || !active_)
        return;
    auto c = cursor();
    int length = doc->characterCount() - characters_;  // (typed: what the change says is the whole line)
    bool line = doc->blockCount() == blocks_ + 1;
    count();
    if (doc->isRedoAvailable()) {  // undone: it is as it was, and no text to be made something of
        emit moved();
        return;
    }
    if (length > 0 && !c.hasSelection() && !c.atBlockStart()) {
        auto typed = c;
        typed.setPosition(std::max(c.position() - length, c.block().position()));  // (not the line's end before it)
        bool linked = !typed.atBlockStart() && typed.charFormat().isAnchor();
        auto before = typed.charFormat().anchorHref();
        typed.setPosition(c.position(), QTextCursor::KeepAnchor);
        auto after = c;
        bool inside = after.movePosition(QTextCursor::NextCharacter) && !c.atBlockEnd() && after.charFormat().isAnchor() &&
                      after.charFormat().anchorHref() == before;
        bool unlink = linked && !inside && c.charFormat().anchorHref() == before;  // (written after a link: no part of it)
        if (typing_ || unlink) {
            ++busy_;
            typed.joinPreviousEditBlock();
            if (unlink)
                typed.setCharFormat(gui::withoutLink(c.charFormat()));
            if (typing_)
                typed.mergeCharFormat(*typing_);
            typed.endEditBlock();
            --busy_;
            typing_.reset();  // (what follows is as what is before it)
        }
    }
    if (length > 0 && !c.hasSelection()) {
        if (line && c.atBlockStart())
            afterEnter(c);
        else
            typedMarker(c) || typedFormula(c);
    }
    emit moved();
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
        insertFormula(c, m.captured(2).trimmed(), big);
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

bool NoteEditing::eventFilter(QObject* o, QEvent* e)
{
    if (e->type() == QEvent::KeyPress && active_ && static_cast<QKeyEvent*>(e)->matches(QKeySequence::Paste)) {
        paste();  // (the system's own menu sends it too)
        return true;
    }
    return QObject::eventFilter(o, e);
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
        text.setPlainText(mime->text());
    }
    if (text.isEmpty())
        return;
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
            bf.setRightMargin(on ? 12 : 0);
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
    if (key_.isEmpty())
        create();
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
    lib.createItem(library_,
                   Json{{"key", key}, {"itemType", "attachment"}, {"linkMode", "embedded_image"}, {"parentItem", ss(key_)},
                        {"contentType", jpeg ? "image/jpeg" : "image/png"}, {"filename", name}, {"md5", md5File(dir / name)},
                        {"mtime", QFileInfo(file).lastModified().toMSecsSinceEpoch()}});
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
