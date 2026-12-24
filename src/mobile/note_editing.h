#pragma once

#include <QColor>
#include <QObject>
#include <QPointer>
#include <QTextCursor>
#include <QTimer>
#include <QUrl>
#include <QVariantMap>
#include <QtQmlIntegration/qqmlintegration.h>

#include <functional>
#include <optional>

#include "gui/reader/picture_source.h"

class QQuickItem;
class QTextBlock;
class QTextDocument;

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

    Q_INVOKABLE void toggle(const QString& what);  // "bold", "italic", "underline", "strike"
    Q_INVOKABLE void setHeading(int level);
    Q_INVOKABLE void toggleList(int kind);  // 1: bullets, 2: numbers
    Q_INVOKABLE void toggleQuote();
    // The formula drawn at a place of the text: {at, latex, display}, or nothing
    Q_INVOKABLE QVariantMap formulaAt(qreal x, qreal y) const;
    // In place of the one at `at` (empty: it goes), or with at -1 where the cursor is
    Q_INVOKABLE void putFormula(const QString& latex, bool display, int at = -1);
    Q_INVOKABLE QString link() const;  // that the cursor is in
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
    void failed(const QString& message);
    void gone();  // it is deleted, or in the trash

private slots:
    void cursorMoved();

private:
    QTextDocument* document() const;
    QTextCursor cursor() const;  // the TextEdit's, with its selection
    void setCursor(const QTextCursor& c);
    void edit(const std::function<void(QTextCursor&)>& change, bool join = false);
    QTextCharFormat format() const;
    void load(bool force = false);
    void changed();
    void count();
    void settle();  // after what was typed
    bool afterEnter(QTextCursor c);
    bool typedMarker(QTextCursor c);
    bool typedFormula(QTextCursor c);
    void insertFormula(QTextCursor& c, const QString& latex, bool display);
    void evenOut(QTextBlock block);
    void evenOut(int from, int to);
    void create();
    void fetchPictures();
    void placePicture(const gui::PictureFile& picture);

    QPointer<QQuickItem> target_;
    qint64 library_ = 0;
    QString key_, parentKey_, collection_;
    QColor ink_, ground_{Qt::white}, link_;
    bool active_ = false;
    int busy_ = 0;  // (changing it here)
    QString saved_, shown_;  // the note as stored, and as this document writes it
    std::optional<QTextCharFormat> typing_;  // chosen with nothing selected: for what is typed next
    int typingAt_ = 0;
    int characters_ = 1, blocks_ = 1;  // before what is typed
    bool settling_ = false, fetched_ = false;
    QTimer saving_;
};

} // namespace on::mobile
