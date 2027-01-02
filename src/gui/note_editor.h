#pragma once

#include <QHash>
#include <QTextEdit>
#include <QTimer>
#include <QWidget>

#include <functional>
#include <memory>
#include <optional>
#include <tuple>
#include <vector>

#include "core/json.h"
#include "gui/math_parts.h"

class QComboBox;
class QFrame;
class QListWidget;
class QLabel;
class QMenu;
class QToolBar;
class QSplitter;
class QToolButton;
class QTextDocument;

namespace on::gui {

class SearchField;
class WrapToolBar;

class FittedImageHandler;
class NoteOutline;

// QTextEdit for notes: stores pasted/dropped images as embedded note attachments,
// fits images to the width, and edits LaTeX formulas ($…$ and $$…$$).
class NoteTextEdit : public QTextEdit {
    Q_OBJECT
public:
    explicit NoteTextEdit(QWidget* parent = nullptr);
    static constexpr int kColumn = 62;  // letters' heights: the longest line
    std::function<QString(const QImage&)> storeImage;  // returns a resource name
    // Ctrl+wheel, Ctrl+= / Ctrl+- / Ctrl+0: +1 larger text, -1 smaller, 0 the default
    std::function<void(int)> zoomBy;
    // Markdown typed becomes formatting (# heading, - list, **bold**, `code`, [a](url)),
    // and so does Markdown pasted as plain text; Ctrl+Shift+V pastes text as it is.
    void setMarkdownShortcuts(bool on) { markdown_ = on; }
    // Formats the cursor's paragraph for a typed "# ", "- ", "1. " or "> ": kind is
    // "heading1".."heading3", "bullet", "numbered" or "quote".
    std::function<void(const QString& kind)> markdownBlock;
    // Ctrl+F in the note (not the window's search, or a PDF's find), when set
    std::function<void()> findRequested;
    // Undo (redo) with nothing of the document's own left to undo (redo): Ctrl+Z, Ctrl+Shift+Z
    // and the context menu's Undo and Redo then take this step instead, when there is one
    // (see NoteEditor's changes made elsewhere). canStepBeyond says whether there is.
    std::function<bool(bool undo)> stepBeyond;
    std::function<bool(bool undo)> canStepBeyond;

    // Starts an empty formula (or one made of the selected text) at the cursor, in place.
    void insertMath(bool display);
    // In a formula being written: its next line, the = under the one above (see alignedLine).
    bool nextAlignedLine();
    bool writesFormula() const { return !isReadOnly() && runAtCursor().has_value(); }
    // A $…$ just written that is all of its line is a displayed formula, $$…$$, as the line is left
    // (Enter, a click elsewhere, the note closed): a step of its own, undone it is as it was typed.
    void finishLine(bool leaving = false);
    // The numbers of displayed formulas (note_numbers.h): one of them, or all, with a number that is
    // counted, or without. Whatever is put in or taken out, they are counted again in the same step.
    void numberFormula(int at, bool on);
    void numberFormulas(bool on);
    // After loading HTML: formulas on the text baseline, readable text colours.
    void prepareDocument();
    // Renders formulas whose source is being edited (all of them, or those the
    // cursor has left).
    void commitMathEdits(bool all);
    // While there is one, the text may get another size, or longer or shorter lines: what is at
    // the text cursor stays where it is in the window, or, that one out of sight, what is at the
    // top; as the text is zoomed with the wheel, what is under the pointer. One within another
    // is the outer one's.
    class Staying {
    public:
        // `height`: the viewport's before, when it has changed already
        explicit Staying(NoteTextEdit* edit, int height = -1);
        ~Staying();
        Staying(const Staying&) = delete;
        Staying& operator=(const Staying&) = delete;

    private:
        NoteTextEdit* edit_;
    };
    int place() const;     // (see NoteEditor)
    void goTo(int place);
    bool isStaying() const { return staying_ > 0; }  // what scrolls now is not the reader
    std::function<void()> wentTo;  // a link was followed, or one went back
    // Links in the note to its own formulas and headings (note_numbers.h). Followed, the place is marked
    // for a moment, and Ctrl+Left leads back to where one was (Ctrl+Right there again), as in a PDF:
    // until something is typed or the text cursor is moved, when they go by words again.
    bool followHere(const QString& url);  // false: it leads elsewhere
    bool canGoBack() const { return !back_.empty(); }
    void forgetPlaces() { back_.clear(), forward_.clear(), followed_ = false, marked_ = -1; }  // (another note)
    void goBack(bool forward = false);
    void referToFormula(int at);  // a link to it where the text cursor is: its number
    void referToHeading(const QString& words);
    void copyReference(int at);  // to the formula there, to be pasted. Nothing scrolls, nor the cursor moves
    // The formulas there are to refer to, as they look, in a menu; `first`: done before one is
    void fillFormulas(QMenu* menu, const std::function<void()>& first = {});
    void fillHeadings(QMenu* menu, const std::function<void()>& first = {});
    // True while the editor adjusts the document itself (not a user edit).
    bool isInternalEdit() const { return internal_ > 0; }

    // Tables: one with a header row and an empty row, `columns` wide, at `at` (after its
    // line, or in it when it is empty); and what the context menu does to the table at `at`.
    void insertTable(const QTextCursor& at, int columns = 2, int rows = 2);
    enum class TableEdit { RowAbove, RowBelow, ColumnLeft, ColumnRight, DeleteRow, DeleteColumn, DeleteTable };
    void editTable(const QTextCursor& at, TableEdit edit);

    // Pictures (note_pictures.cpp), as in Feishu or Slack: a click on one picks it (an
    // outline, corners to drag, no text cursor), with buttons above it: sizes, a caption, how
    // it is aligned, beside the pictures above or on its own line, open, delete; a click
    // beside one puts the cursor there. Pictures alone on a line are a row, all as high; one
    // made larger or smaller makes the row so.
    std::function<void(const QString& name)> openPicture;  // a picture's resource name
    // A link to something in a library (ournotes://item/..., see core/links.h): the words a
    // note shows for it ("(Smith, 2020, p. 3)", a note's title) and what it opens (its title,
    // the page); empty when it leads nowhere here. Such links open with a click (others with
    // Ctrl+click), and one pasted alone is put as its words, linked.
    std::function<std::pair<QString, QString>(const QString& url)> describeLink;
    void insertLink(const QString& words, const QString& url);  // linked words at the cursor
    // A picture of another note, pasted from it, by its resource name ("attachment:KEY"):
    // this note keeps a copy of its own (storeImage).
    std::function<QImage(const QString& name)> loadPicture;
    // Parts of formulas (note_formula_parts.cpp): a selection begun or ended in a formula, by the
    // mouse, takes of it the signs passed, as LaTeX is made of them (see math_parts.h): one term of
    // it, a numerator, a row. Copied, cut, deleted, coloured it is that part, in the note's text a
    // whole formula always. The formulas selected in part: at the start or the end, or one alone.
    struct FormulaPart {
        int at = 0;  // where the formula is
        MathParts::Range part;
        bool operator==(const FormulaPart& o) const { return at == o.at && part == o.part; }
    };
    std::vector<FormulaPart> formulaParts() const;
    void setFormulaParts(std::vector<FormulaPart> parts);
    // Selected: a part of one formula, or something in a formula's source, and nothing else
    bool insideFormula() const;
    QRectF formulaRect(int pos) const;  // where the formula there is drawn, in the viewport
    // What is selected of formulas in a colour LaTeX has a name for ("": in none), also in one's
    // source; there with nothing selected, what is typed next. False: nothing of a formula is selected.
    bool colorFormula(const QString& name);
    void removeFormulaParts();  // with what is selected between them
    int pickedPicture() const;  // where the picture picked is, or -1
    bool caretHidden() const { return caretHidden_; }  // (see updateCaret)
    void pickPicture(int pos);
    QRectF pictureRect(int pos) const;  // where it is drawn, in the viewport
    enum class PictureSize { Small, Medium, Large, FitWidth, Original };
    void resizePicture(PictureSize size);  // the picked picture, and its row
    void addCaption();
    void alignPictures(Qt::Alignment align);
    bool joinPreviousRow();  // the picked picture to the end of the row above
    bool pictureOwnLine();   // the picked picture out of its row (or text), on a line of its own
    // backwards: the cursor where it was, before it; keepCaption: one it had alone stays, as text
    void deletePicture(bool backwards = false, bool keepCaption = false);
    bool movePicture(int from, int to);  // as dragged: from where it is to before `to`
    // Where the cursor is: into a line of pictures there (right after one picked), else on a
    // line of their own (one row); the last one picked.
    void insertPictures(const QList<QImage>& images);

protected:
    QVariant loadResource(int type, const QUrl& name) override;
    QMimeData* createMimeDataFromSelection() const override;
    bool canInsertFromMimeData(const QMimeData* source) const override;
    void insertFromMimeData(const QMimeData* source) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    bool event(QEvent* e) override;
    void focusOutEvent(QFocusEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    void changeEvent(QEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void focusInEvent(QFocusEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void dragEnterEvent(QDragEnterEvent* e) override;
    void dragMoveEvent(QDragMoveEvent* e) override;
    void dragLeaveEvent(QDragLeaveEvent* e) override;
    void dropEvent(QDropEvent* e) override;
    void inputMethodEvent(QInputMethodEvent* e) override;  // (text at pictures: on a line of its own)

private:
    int zoomKey(const QKeyEvent* e) const;  // what zoomBy gets, or -2 for other keys
    int formulaKey(const QKeyEvent* e) const;
    bool convertTypedMarkdown(const QString& typed);
    bool convertTypedTable();       // Enter after a table's header and delimiter rows
    bool tableKey(QKeyEvent* e);    // Tab, Shift+Tab, Enter in a table
    // Plain text with formulas in it, at the cursor as plain text goes in: in the format
    // there, its lines of this one's kind (a heading's), its formulas in that colour.
    void insertTextWithFormulas(const QString& text);
    bool markdown_ = false;
    int wheelZoom_ = 0;  // Ctrl+wheel turned less than a notch
    std::optional<QPoint> zoomPoint_;  // the pointer, while the wheel zooms
    struct {
        int at = -1;  // the place in the text, and
        qreal y = 0;  // its line's top in the viewport
        bool caret = false;
        // as it was left: nothing moved since, another change (a window's edge dragged) goes on
        // from the same place, and back to it
        int revision = -1, cursor = -1, scroll = -1;
    } stay_;
    int staying_ = 0;
    struct MathRun {
        int start = 0, end = 0;
        bool display = false;
    };
    bool convertTypedMath();
    // ownLine: a display formula that is its line, centred, the cursor on the next one
    void commitAs(QTextCursor selection, const QString& latex, bool display, bool ownLine = true);
    bool reopenEmptyMath();
    void revealHeading(QTextCursor cursor, int level);
    void finishHeading();
    QTextCursor mathAt(const QPoint& viewportPos);  // selects the formula under the point
    void editMathInPlace(QTextCursor selection);
    bool editMathInDialog(QTextCursor selection);
    // `original`: the formula being changed (empty for a new one).
    void startMathEdit(QTextCursor cursor, const QString& latex, bool display, const QString& original = {});
    bool finishMathSession(const QString& latex, QTextCursor* after);
    QTextCharFormat sourceFormat(bool display, QTextCharFormat base) const;
    std::vector<MathRun> mathRuns() const;
    std::vector<MathRun> mathRuns(const QTextBlock& block) const;  // (those in one block)
    std::optional<MathRun> runAtCursor() const;
    void updateMathPreview(bool mayScroll = true);
    void cursorMoved();
    // a press, and its release, while a formula's source is open
    // a point in a formula: where it is, and the point in its image. (No cursor is kept there: the note
    // changed, one could come to be in two cells of a table, and Qt crashed as their row was removed.)
    struct FormulaPoint {
        int at = -1;
        QPointF point;
        int position() const { return at; }
    };
    QHash<int, QRectF> drawnAt_;  // where formulas were drawn last, in the note (to the pixel: images_ has it within two)
    std::shared_ptr<const MathParts> partsAt(int pos, qreal* scale = nullptr, QRectF* rect = nullptr) const;  // (rect: in the viewport)
    std::optional<FormulaPoint> formulaPoint(const QPoint& viewportPos);
    void pressAtFormula(QMouseEvent* e);  // before the press, and
    void pressedAtFormula(QMouseEvent* e);  // after it
    void selectTo(const QPoint& viewportPos);
    void selectParts();
    void openFormulaPart();
    void undoSelected(bool undo);  // undo, or redo, with something selected
    bool partsKey(QKeyEvent* e);  // a key for parts of formulas selected (true: used)
    void drawSelectedFormulas(QPainter& p, const QHash<int, QRectF>& drawn) const;  // (drawn: where each is)
    struct {
        std::vector<FormulaPart> of;
        int anchor = 0, position = 0, revision = -1;  // the selection they are of, and the text
    } parts_;
    struct Colored {  // steps to undo that changed colours of parts: these, before it and after
        int before = 0, after = 0;
        std::vector<FormulaPart> were, are;
    };
    std::vector<Colored> colored_;
    std::optional<FormulaPoint> partsFrom_, partsTo_;
    int partsAnchor_ = -1;    // (partsFrom_ is that of the selection from there)
    bool selecting_ = false;  // the button is down, and what it passes is selected
    bool selectedFar_ = false;
    int pressScroll_ = 0;
    void pressAtMath(QMouseEvent* e, const std::function<void()>& press);
    void releaseAtMath();
    // Renders the formula being edited; `c` is at the same words after it. (By itself a cursor beside
    // that formula came to hold both: opened then, the one beside it took its place.)
    QTextCursor committed(QTextCursor c);
    bool onMathSource(const MathRun& run, const QPoint& viewportPos) const;
    void keepInSource();
    enum class MathPress { None, Source, Beside, Preview } mathPress_ = MathPress::None;
    MathRun pressedRun_;
    void leaveMath(const MathRun& run, bool nextLine);
    void showAt(int position, int y);  // the text cursor put there, its line so far down
    void openLink(const QString& url);
    QTextCursor seenCursor() const;  // the text cursor, or, that one out of sight, a line that is seen
    struct Place {
        int top = 0, caret = 0;
    };
    std::vector<Place> back_, forward_;
    bool followed_ = false;  // Ctrl+Left and Right are for these
    int marked_ = -1;        // the paragraph that was gone to
    QTimer markedTimer_;
    void countAgain();  // the formulas' numbers, with the step before
    bool counting_ = false;
    QTextCursor written_;  // at a $…$ just written: its line left with nothing else in it, it is $$…$$
    QTextCharFormat outerFormat(const QTextBlock& block, int formulaPosInBlock) const;
    void adaptColors();

    void drawBullets(QPainter& p, const QRect& area) const;
    void drawMarks(QPainter& p, const QRect& area) const;  // under the text (see note_marks.h)
    // In a wide window the lines are no longer than can be read, in the middle
    void centre();
    void fitTables();  // their columns, to the width there is
    QTimer tablesTimer_;

    // pictures (note_pictures.cpp)
    void setUpPictures();
    void unpickPicture();
    // The picture at a point; edge: -1 or 1 on its left or right edge (where a click puts the
    // cursor beside it), else 0.
    int pictureAt(const QPoint& viewportPos, int* edge = nullptr) const;
    int pictureCornerAt(const QPoint& viewportPos) const;  // of the picked picture: 0..3, or -1
    bool resizeKey(QKeyEvent* e);     // a key while a corner is dragged (Esc: given up)
    bool pictureKey(QKeyEvent* e);    // a key for the picked picture (true: used)
    bool rowKey(QKeyEvent* e);        // a key with the cursor in a line of pictures
    // Where text typed (or pasted) at pictures goes: on a line of its own under them (above
    // them, from the start of their line); after one picked in a line of text. A format set
    // for what is typed next (bold, say) goes with it. True when it made a line (a step to
    // undo, which what is then written joins).
    bool caretForText();
    void typeAside();  // caretForText for a key typed: its line and it one step (typingStep_)
    bool captionKey(QKeyEvent* e);    // Enter, Backspace, Delete next to pictures and captions
    // No text cursor drawn in a line of pictures (Qt's is as high as they are), while one is
    // picked, and while something is dragged over the note (see paintEvent).
    void updateCaret();
    void finishComposing();    // an input method's text, before a click Qt does not see
    void endComposing();       // (see composeTo_)
    // Pictures of another note in what is pasted (not among this note's): this note's own
    // copies of them, else they stayed that note's, and were shown blank here.
    void adoptPictures(QTextDocument* pasted, const QMimeData* source);
    bool pictureMousePress(QMouseEvent* e);
    bool pictureMouseMove(QMouseEvent* e);
    bool pictureMouseRelease(QMouseEvent* e);
    void startPictureDrag();
    void copyPicture(bool cut);
    void setPictureHeight(int pos, qreal height);  // its own, or its row's
    QTextCursor newLineAfter(const QTextBlock& row);   // under a line of pictures (and its caption)
    QTextCursor newLineBefore(const QTextBlock& row);  // above it
    QTextCursor emptyLineAt(const QTextBlock& row, bool above);  // an empty one there, else a new one
    void placePictures(const QList<QTextImageFormat>& pictures);  // (see insertPictures)
    bool picturesOnly(const QMimeData* source) const;  // put as pictures (insertFromMimeData)
    void placePictureBar();
    QTextCursor picked_;  // the picture picked, selected
    QFrame* pictureBar_ = nullptr;
    QTimer pictureBarTimer_;
    struct {
        int corner = -1;  // 0 top left, 1 top right, 2 bottom left, 3 bottom right
        QPoint start;
        QRectF rect;
        qreal height = 0;
        int at = -1;  // the picture's place (its line laid out again at the end)
    } resizing_;
    int pressedPicture_ = -1;
    QPoint pressedAt_;
    QTextCursor dragged_;  // the picture being dragged
    int picking_ = 0;
    bool caretHidden_ = false;
    bool captionHint_ = false;  // the cursor in an empty caption (its hint drawn: paintEvent)
    QTextCursor typingStep_;  // text typed at pictures: its new line and it, one step to undo
    // an input method's text at pictures: where the cursor was moved to for it, the line
    // made for it (gone again if nothing is written, while it is the last step to undo:
    // composeSteps_), how far it was moved in its line (what it replaces is that far back)
    QTextCursor composeTo_, composeLine_;
    int composeSteps_ = -1, composeShift_ = 0;
    int dropAt_ = -1;  // where what is dragged over the note would go
    // (a line of its own made there: under the block at dropBlock_, or above it: 1, -1)
    int dropLine_ = 0, dropBlock_ = -1;
    bool dropPictures_ = false;  // (what is dragged is put as pictures)

    FittedImageHandler* images_ = nullptr;
    QLabel* preview_ = nullptr;
    bool placingPreview_ = false;  // (the note is scrolled to make room for it)
    QPoint pressPos_;
    int internal_ = 0;
    int steps_ = 0;          // to undo, after the last change
    bool undoing_ = false;   // that change was one undone
    bool committing_ = false;
    bool editingMath_ = false;  // the cursor was inside a formula's source
    bool composingMath_ = false;  // an input method writes in it: told as a change of all its paragraph
    bool pairTyped_ = false;    // the formula being typed was opened with "$$" in a line
    bool swallowDollar_ = false;  // a formula was just closed with "$": a second one is not text
    QTextCursor revealed_;      // the heading shown as "## …" (see revealHeading)
    // A formula being edited is one step in the undo history: when it is rendered, the
    // steps since it was opened are undone and the result is applied as one edit.
    struct MathSession {
        int undoSteps = -1;     // undo steps before it was opened; -1: no session
        int start = 0, length = 0;  // what it replaces, in the document of that time
        bool display = false;
        QString original;
        bool joinLine = false;  // a line made for it at pictures: its step joined to that one
    } session_;
};

// Rich-text editor for a note item. Changes are saved automatically shortly
// after typing stops; untouched notes are never rewritten.
class NoteEditor : public QWidget {
    Q_OBJECT
public:
    explicit NoteEditor(QWidget* parent = nullptr);
    ~NoteEditor() override;
    // The same with the find bar open or closed: a change of the window's minimum moved
    // the window's edge.
    QSize minimumSizeHint() const override;

    void setNote(int64_t libraryId, const QString& key);
    void clear();
    QString key() const { return key_; }
    int64_t libraryId() const { return libraryId_; }
    void flush();
    void appendHtml(const QString& html);
    void focusEditor();
    // How far down one is: a place in its text, at the top; 0 at its beginning. And there again,
    // with the text cursor. A note opens where it was left, here or on another device (note_place.h).
    int place() const { return edit_->place(); }
    void goTo(int place) { edit_->goTo(place); }
    void follow(const QString& url) { edit_->followHere(url); }  // to a formula or a heading in it
    // Text size, in percent of the interface's (the stored note is not changed); it
    // starts at the default from the preferences.
    int zoom() const { return zoom_; }
    void setZoom(int percent);
    static int defaultZoom();  // /notes/zoom
    static std::optional<int> zoomOf(const QString& key);  // a note's own, once it was made larger or smaller
    // Find in the note: a bar at the bottom of the note, opened with Ctrl+F there and
    // closed with Esc, a search field like the others (history, Tab, Aa); the hits are
    // marked, the current one more, Enter goes to the next one and Shift+Enter back.
    void openFind();

signals:
    void saved(const QString& key);

protected:
    void keyPressEvent(QKeyEvent* e) override;  // Esc in the note: the find bar closed first
    void hideEvent(QHideEvent* e) override;

private:
    // force = false: a change notification, which is skipped when it is this editor's
    // own save (reloading would lose the undo history)
    void load(bool force = true);
    void display(const QString& html, bool keepPlace);  // (load's: the note shown as html)
    void save();
    // Changes made elsewhere while the note is open (a sync, ournotes-cli, a chat through
    // MCP, the note in another editor): each, as it is loaded, one step that Ctrl+Z takes
    // back, past the editor's own history (which loading clears), and Ctrl+Shift+Z brings
    // again. A step saves the note as it was then, which syncs as any edit does. Kept while
    // the note stays open in this editor.
    struct OutsideChange {
        QString before, after;
    };
    std::vector<OutsideChange> outsideUndo_, outsideRedo_;
    static constexpr size_t kOutsideSteps = 20;
    bool stepOutside(bool undo);
    void setHeading(int level);
    void toggleList(bool ordered);
    void toggleQuote();
    void insertLink();
    void setTextColor(const QColor& c, bool background);
    void clearFormatting();
    // join: with the change to `parts`, the formulas selected in part, just made
    void format(const std::vector<std::tuple<int, int, QTextCharFormat>>& pieces, const std::vector<NoteTextEdit::FormulaPart>& parts, bool join);
    void toggleCode();
    void choosePictures();
    void buildToolbar();
    void showOutline();  // beside the note, where there is room and enough to show
    bool fitOutline(int width);  // (of the note and it together; false: as it was)
    void updateToolbar();
    void zoomBy(int steps);
    void keepZoom(std::optional<int> percent);  // for the next time the note is opened
    void moved();  // by the reader: its place is kept, once they stay there
    void keepPlace();
    QString storeImage(const QImage& image);
    void buildFindBar();  // (see openFind)
    void closeFind(bool focusNote);
    void updateHits(bool fromCursor);
    void findAgain(bool backwards);
    void markHits();

    NoteTextEdit* edit_;
    NoteOutline* outline_ = nullptr;
    QAction* codeAct_ = nullptr;
    QWidget* findBar_ = nullptr;
    SearchField* find_ = nullptr;
    QLabel* findStatus_ = nullptr;
    std::vector<QTextCursor> hits_;
    int hit_ = -1;
    WrapToolBar* toolbar_;
    QComboBox* blockStyle_;
    QAction* boldAct_;
    QAction* italicAct_;
    QAction* underlineAct_;
    QAction* strikeAct_;
    QToolButton* zoomButton_;  // shows the text size, resets it
    QFont baseFont_;
    bool evenLines_ = false;  // baseFont_ has them (see evenLines)
    int zoom_ = 100;
    int defaultZoom_ = 100;
    QTimer zoomTimer_;
    QTimer placeTimer_;
    QTimer saveTimer_;
    int64_t libraryId_ = 0;
    QString key_;
    QString lastSaved_;
    Json shown_;  // the item as it is known here
    QString lastSerialized_;  // the stored note as this editor writes it
    bool loading_ = false;
};

// Lets the notes listed in `list` (keys in Qt::UserRole) be moved to the trash, from
// the context menu or with Delete, after asking.
void enableNoteTrash(QListWidget* list, std::function<int64_t()> libraryId);

// The list of notes over the open note: one height for the list in all of them (the
// library's Notes tab and every PDF's), kept in the settings; dragging one moves all.
void shareNotesSplit(QSplitter* split);

// The list of an item's notes, beside a PDF and in the library: the last edited first, each a
// line with its title (cut short where it is too long, and whole in its tooltip).
QListWidget* newNotesList(QWidget* parent);
void fillNotesList(QListWidget* list, int64_t libraryId, const QString& parentKey, const QString& current);

} // namespace on::gui
