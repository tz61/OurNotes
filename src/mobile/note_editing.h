#pragma once

#include <QColor>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QTextCursor>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "core/json.h"
#include "gui/reader/picture_source.h"

class QKeyEvent;
class QInputMethodEvent;
class QQuickItem;
class QTextBlock;
class QTextDocument;

namespace on::gui {
class FittedImageHandler;
}

namespace on::mobile {

// A note in a TextEdit: shown as the desktop shows it (formulas, pictures, tables, captions),
// and written in. TextEdit takes the keys, this makes them a note's: headings, lists, formulas
// ($…$), what is pasted in the note's fonts. Saved while one writes; a new note comes to be
// with its first words.
class NoteEditing : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QQuickItem* target READ target WRITE setTarget NOTIFY targetChanged)
    Q_PROPERTY(qint64 library MEMBER library_ WRITE setLibrary NOTIFY keyChanged)
    Q_PROPERTY(QString key READ key WRITE setKey NOTIFY keyChanged)  // empty: a note not there yet
    Q_PROPERTY(QString parentKey MEMBER parentKey_)                  // of a new one: the item it is about
    Q_PROPERTY(QString collection MEMBER collection_)                // or the collection it goes into
    Q_PROPERTY(QColor ink MEMBER ink_ WRITE setInk)
    Q_PROPERTY(QColor ground MEMBER ground_)
    Q_PROPERTY(QColor linkColor MEMBER link_)
    Q_PROPERTY(QColor lineColor MEMBER line_)  // of a table
    Q_PROPERTY(bool editable READ editable NOTIFY keyChanged)  // (a group's library may be read only)
    Q_PROPERTY(bool active MEMBER active_ WRITE setActive NOTIFY activeChanged)  // being written in
    // Where the cursor is
    Q_PROPERTY(bool bold READ bold NOTIFY moved)
    Q_PROPERTY(bool italic READ italic NOTIFY moved)
    Q_PROPERTY(bool underline READ underline NOTIFY moved)
    Q_PROPERTY(bool strike READ strike NOTIFY moved)
    Q_PROPERTY(int heading READ heading NOTIFY moved)  // 0: a paragraph
    Q_PROPERTY(int list READ list NOTIFY moved)        // 0: none, 1: bullets, 2: numbers
    Q_PROPERTY(bool quote READ quote NOTIFY moved)
    Q_PROPERTY(QString link READ link NOTIFY moved)  // that the cursor is in; empty: none
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoable)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoable)
    // Tables, and code, wider than the lines, each {y, height, left, right, code, header: how high a
    // table's first row is} in the text; and how far the text goes
    Q_PROPERTY(QVariantList wideTables READ wideTables NOTIFY tablesChanged)
    // What the text stands on or beside (gui/note_marks.h): {kind, x, y, width, height}
    Q_PROPERTY(QVariantList marks READ marks NOTIFY tablesChanged)
    Q_PROPERTY(QVariantList headings READ headings NOTIFY tablesChanged)  // {level, text, drawn (FormulaText's, where it has formulas), at, y}
    Q_PROPERTY(qreal widest READ widest NOTIFY tablesChanged)
    // What is seen of the text, from where and how high: its formulas are drawn first
    Q_PROPERTY(qreal seenFrom READ seenFrom WRITE setSeenFrom)
    Q_PROPERTY(qreal seenHeight MEMBER seenHeight_)
    Q_PROPERTY(int waiting READ waiting)  // is something not drawn yet
public:
    explicit NoteEditing(QObject* parent = nullptr);
    ~NoteEditing() override;

    QQuickItem* target() const { return target_; }
    void setTarget(QQuickItem* item);
    QString key() const { return key_; }
    void setLibrary(qint64 library);
    void setKey(const QString& key);
    void setInk(const QColor& ink);
    void setActive(bool active);
    bool editable() const;
    bool bold() const { return format().fontWeight() >= QFont::DemiBold; }
    bool italic() const { return format().fontItalic(); }
    bool underline() const { return format().fontUnderline() && !format().isAnchor(); }
    bool strike() const { return format().fontStrikeOut(); }
    int heading() const { return cursor().blockFormat().headingLevel(); }
    int list() const;
    bool quote() const { return cursor().blockFormat().leftMargin() >= 20 && !cursor().currentList(); }

    QVariantList wideTables() const { return wideTables_; }
    qreal widest() const { return widest_; }
    qreal seenFrom() const { return seenFrom_; }
    void setSeenFrom(qreal y);
    int waiting() const { return int(waiting_.size() + drawn_.size()) + redraw_.isActive(); }
    QVariantList marks() const { return marks_; }
    QVariantList headings() const { return headings_; }
    // Where these words stand: {from, to}, and y in the text
    Q_INVOKABLE QVariantList find(const QString& words) const;
    bool canUndo() const;
    bool canRedo() const;
    Q_INVOKABLE void undo();  // (not the TextEdit's own: a word typed is one step)
    Q_INVOKABLE void redo();
    Q_INVOKABLE void toggle(const QString& what);  // "bold", "italic", "underline", "strike"
    Q_INVOKABLE void setHeading(int level);
    Q_INVOKABLE void toggleList(int kind);  // 1: bullets, 2: numbers
    Q_INVOKABLE void toggleQuote();
    // The formula drawn at a place of the text: {at, latex, display}, or nothing
    Q_INVOKABLE QVariantMap formulaAt(qreal x, qreal y) const;
    // In place of the one at `at` (empty: it goes), or with at -1 where the cursor is
    Q_INVOKABLE void putFormula(const QString& latex, bool display, int at = -1);
    // The same, a displayed one with a number (counted, if it has none in its LaTeX) or without
    Q_INVOKABLE void putFormulaAs(const QString& latex, bool display, bool numbered, int at = -1);
    // The numbers of the note's displayed formulas (gui/note_numbers.h): {without, counted, written}
    Q_INVOKABLE QVariantMap formulaNumbers() const;
    Q_INVOKABLE void numberFormulas(bool on);  // all of them; also while it is only read
    // Links to formulas and headings of the note (gui/note_numbers.h)
    Q_INVOKABLE QVariantList formulas() const;  // {at, latex, number}: those that can be referred to
    Q_INVOKABLE void referToFormula(int at);    // a link to it where the cursor is: its number
    Q_INVOKABLE void referToHeading(const QString& words);
    // Where a link leads in the note: y in the text; -1: it is not there any more; -2: it leads elsewhere
    Q_INVOKABLE qreal placeOf(const QString& url) const;
    // Where it was left, here or on another device (gui/note_place.h): a place in its text, 0 its beginning
    Q_INVOKABLE int lastPlace() const;
    Q_INVOKABLE void keepPlace(int position);
    QString link() const;
    Q_INVOKABLE void setLink(const QString& address);
    Q_INVOKABLE void addPicture(const QUrl& file);
    Q_INVOKABLE bool hasPhotoLibrary() const;  // one of the system's own to choose from (iOS)
    Q_INVOKABLE void choosePhoto();
    Q_INVOKABLE void paste();
    Q_INVOKABLE void save();

    bool eventFilter(QObject* o, QEvent* e) override;

signals:
    void targetChanged();
    void keyChanged();
    void activeChanged();
    void moved();
    void undoable();
    void tablesChanged();
    void failed(const QString& message);
    void gone();  // it is deleted, or in the trash

private slots:
    void cursorMoved();

private:
    QTextDocument* document() const;
    void drawAll();
    int redrawAfter() const;  // ms
    qreal away(qreal y) const;
    bool drawnLater(int position);
    void drawWaiting();
    bool deletedAtTable(const QKeyEvent* key);  // (see gui::deleteAtTable)
    QTextCursor cursor() const;  // the TextEdit's, with its selection
    void setCursor(const QTextCursor& c);
    void edit(const std::function<void(QTextCursor&)>& change, bool join = false);
    QTextCharFormat format() const;
    void load(bool force = false);
    void changed();
    void count();
    void settle();  // after what was typed
    void countAgain();  // the formulas' numbers, with the step before
    void finishLine(bool leaving = false);
    QTextCursor written_;  // at a $…$ just written: its line left with nothing else in it, it is $$…$$
    void lookAtTables();
    void dressTyped(int length);  // in what was chosen for it
    std::vector<QTextCharFormat> formatsOf(int from, int to) const;
    std::vector<QTextCharFormat> formatsFor(const QString& text, const QString& was, const std::vector<QTextCharFormat>& formats,
                                            int at) const;
    void input(QInputMethodEvent* e);
    void stepAdded();
    QString html() const;  // with the word the keyboard holds
    bool afterEnter(QTextCursor c);
    bool typedMarker(QTextCursor c);
    bool typedFormula(QTextCursor c);
    void insertFormula(QTextCursor& c, const QString& latex, bool display);
    void evenOut(QTextBlock block);
    void evenOut(int from, int to);
    void create();
    void fetchPictures();
    void dressTables();
    void placePicture(const gui::PictureFile& picture);

    QPointer<QQuickItem> target_;
    qint64 library_ = 0;
    gui::FittedImageHandler* images_ = nullptr;
    struct Waiting {
        QTextCursor at;
        qreal y = 0;  // where it stood
    };
    QElapsedTimer moved_;  // since the page was
    std::vector<Waiting> waiting_, drawn_;  // formulas to be drawn; drawn, and not shown yet
    QTimer drawing_, redraw_;
    bool selected_ = false;
    qreal seenFrom_ = 0, seenHeight_ = 0;
    QString key_, parentKey_, collection_;
    QColor ink_, ground_{Qt::white}, link_, line_;
    bool active_ = false;
    int busy_ = 0;  // (changing it here)
    QString saved_, shown_;  // the note as stored, and as this document writes it
    Json item_;              // it, as it is known here
    std::optional<QTextCharFormat> typing_;  // chosen with nothing selected: for what is typed next
    int typingAt_ = 0;
    int characters_ = 1, blocks_ = 1;  // before what is typed
    bool settling_ = false, fetched_ = false;
    // A phone's keyboard takes the word at the cursor out of the document to work on it, and
    // puts it back
    struct Held {
        int steps, after;  // to undo, before it was taken and since
        int at;
        QString text;
        bool modified;  // (before)
        bool on;        // it was typed just before
        std::vector<QTextCharFormat> formats;  // of each letter
    };
    std::optional<Held> held_;
    bool sending_ = false, taking_ = false;
    // What was undone, the last one last: a word taken makes the document forget it
    struct Undone {
        std::shared_ptr<QTextDocument> document;
        int cursor;
    };
    std::vector<Undone> undone_;
    std::set<int> inner_;       // steps to undo at which undoing does not stop: within a word typed
    int undoneTo_ = -1;         // (what is above is redone, or replaced by the next change)
    int typedSteps_ = -1, typedTo_ = -1;  // after what was typed last
    bool typedAway_ = false;    // (that was a deletion)
    QTimer tables_;
    QVariantList wideTables_, marks_, headings_;
    qreal widest_ = 0, fittedTo_ = 0;
    QTimer saving_;
    bool unsaved_ = false;  // (saving failed: said once)
    bool behind_ = false;   // changed elsewhere while the keyboard held a word: loaded once it is back
};

} // namespace on::mobile
