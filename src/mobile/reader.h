#pragma once

#include <QElapsedTimer>
#include <QAbstractListModel>
#include <QColor>
#include <QImage>
#include <QObject>
#include <QPolygonF>
#include <QRectF>
#include <QTimer>
#include <QUrl>
#include <QVariantList>
#include <QtQmlIntegration/qqmlintegration.h>

#include <map>
#include <memory>
#include <optional>
#include <set>
#include <vector>

#include "gui/page_colors.h"
#include "core/json.h"
#include "gui/reader/ink_shapes.h"
#include "gui/reader/picture_source.h"
#include "mobile/page_images.h"
#include "mobile/page_renderer.h"
#include "pdf/document.h"

namespace on::gui {
class ReadAloud;
}

namespace on::mobile {

// The pages near what is shown, for a Repeater: a page's place in the document (points, all
// pages under each other). Pages come and go at its ends as the view moves.
class PageModel : public QAbstractListModel {
    Q_OBJECT
public:
    enum Role { PageRole = Qt::UserRole + 1, XRole, YRole, WidthRole, HeightRole };
    using QAbstractListModel::QAbstractListModel;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    void reset(std::vector<QRectF> places);
    void setRange(int first, int last);  // inclusive; last < first: none
    int first() const { return first_; }
    int last() const { return last_; }

private:
    std::vector<QRectF> places_;
    int first_ = 0, last_ = -1;
};

// A PDF open on a phone or tablet: its pages, its annotations and what is done to them with
// a finger or a pen. Points come and go in the document's coordinates (points of all pages
// under each other, see PageModel); the QML around it scrolls and zooms. Annotations are
// kept in the library as the desktop's reader keeps them.
class Reader : public QObject {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QString title READ title NOTIFY opened)
    Q_PROPERTY(QString item READ item NOTIFY opened)  // it is a file of; empty: of none
    Q_PROPERTY(bool ready READ ready NOTIFY opened)
    Q_PROPERTY(QString error READ error NOTIFY opened)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY opened)
    Q_PROPERTY(qreal contentWidth READ contentWidth NOTIFY opened)
    Q_PROPERTY(qreal contentHeight READ contentHeight NOTIFY opened)
    Q_PROPERTY(QAbstractItemModel* pages READ pages CONSTANT)
    Q_PROPERTY(QAbstractItemModel* glancePages READ glancePages CONSTANT)  // as showGlance() has them
    Q_PROPERTY(bool inSight READ inSight WRITE setInSight NOTIFY inSightChanged)  // false: under another page of the app
    Q_PROPERTY(bool editable READ editable NOTIFY opened)
    Q_PROPERTY(bool dark READ dark WRITE setDark NOTIFY darkChanged)
    Q_PROPERTY(Tool tool READ tool WRITE setTool NOTIFY toolChanged)
    Q_PROPERTY(QString color READ color WRITE setColor NOTIFY colorChanged)
    Q_PROPERTY(QStringList colors READ colors CONSTANT)
    Q_PROPERTY(qreal strokeWidth READ strokeWidth WRITE setStrokeWidth NOTIFY colorChanged)  // of a new line, drawn or under words
    Q_PROPERTY(QString inkMode READ inkMode WRITE setInkMode NOTIFY inkModeChanged)  // of Draw: freehand, line, arrow
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoChanged)
    Q_PROPERTY(QString selectedKey READ selectedKey NOTIFY selectedChanged)
    Q_PROPERTY(QVariantMap selected READ selected NOTIFY selectedChanged)
    Q_PROPERTY(QRectF selectedFrame READ selectedFrame NOTIFY selectedChanged)
    Q_PROPERTY(QVariantList marks READ marks NOTIFY selectionChanged)
    Q_PROPERTY(bool hasSelection READ hasSelection NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionChanged)
    Q_PROPERTY(QVariantList annotations READ annotationList NOTIFY annotationsChanged)
    Q_PROPERTY(QRectF dragFrame READ dragFrame NOTIFY dragChanged)
    Q_PROPERTY(QRectF foundPlace READ foundPlace NOTIFY findChanged)
    Q_PROPERTY(QString findStatus READ findStatus NOTIFY findChanged)
    // Read aloud (gui/read_aloud.h): the boxes of the word that is said, and of its sentence
    Q_PROPERTY(Voice voice READ voice NOTIFY voiceChanged)
    Q_PROPERTY(QVariantList spokenWord READ spokenWord NOTIFY spokenChanged)
    Q_PROPERTY(QRectF spokenColumn READ spokenColumn NOTIFY spokenChanged)  // the column of text it is in
    Q_PROPERTY(QVariantList spokenSentence READ spokenSentence NOTIFY spokenSentenceChanged)
    Q_PROPERTY(qreal speed READ speed WRITE setSpeed NOTIFY speedChanged)  // for every PDF, or this one's own
    Q_PROPERTY(bool ownSpeed READ ownSpeed WRITE setOwnSpeed NOTIFY speedChanged)

public:
    enum Tool { Select, Highlight, Underline, Ink, Eraser, Text, Note, Picture };
    Q_ENUM(Tool)
    enum Voice { Silent, GettingReady, Speaking, Paused };
    Q_ENUM(Voice)

    explicit Reader(QObject* parent = nullptr);
    ~Reader() override;

    Q_INVOKABLE void open(qint64 libraryId, const QString& key);
    // Where it was left: {page, y (of the document), zoomed (its width over the view's)}
    Q_INVOKABLE QVariantMap lastPlace() const;
    Q_INVOKABLE void savePlace(qreal y, int page);  // page: the one read, which may begin below y

    QString title() const { return title_; }
    QString item() const { return item_; }
    bool ready() const { return doc_ != nullptr; }
    QString error() const { return error_; }
    int pageCount() const { return (int)places_.size(); }
    qreal contentWidth() const { return size_.width(); }
    qreal contentHeight() const { return size_.height(); }
    QAbstractItemModel* pages() { return &model_; }
    QAbstractItemModel* glancePages() { return &glanceModel_; }
    bool inSight() const { return inSight_; }
    void setInSight(bool on);
    bool away() const { return away_; }  // out of sight for a while: no textures are needed
    bool editable() const { return editable_; }
    bool dark() const { return dark_; }
    void setDark(bool dark);
    Tool tool() const { return tool_; }
    void setTool(Tool tool);
    QString color() const;  // of the tool in use: each keeps its own
    void setColor(const QString& color);
    // The PDF, with what was marked in it, for another app: written, then the system's sheet
    Q_INVOKABLE void share();
    Q_INVOKABLE QString colorOf(Tool tool) const;
    QStringList colors() const;

    // What is shown now (the document's points), at `scale` device pixels per point: the pages
    // there and next to it are rendered. settled: not moving; what needs more than a page's
    // whole image can give is drawn sharp.
    Q_INVOKABLE void show(const QRectF& view, qreal scale, bool settled);
    Q_INVOKABLE int pageAt(qreal y) const;
    Q_INVOKABLE qreal pageTop(int page) const;
    Q_INVOKABLE QRectF pagePlace(int page) const { return page >= 0 && page < pageCount() ? places_[page] : QRectF(); }
    // The words around a place, from side to side: a column, or the page's text. Null: none there.
    Q_INVOKABLE QRectF columnAt(qreal x, qreal y) const;
    // As far as a selection goes: its page, down and up, and its column (or the page's text) across
    Q_INVOKABLE QRectF selectable() const;
    // And those of the whole document (some of its pages looked at)
    Q_INVOKABLE QRectF textSpan() const;
    Q_INVOKABLE QString pageLabel(int page) const;
    Q_INVOKABLE int pageOf(const QString& label) const;  // or number; -1: none
    bool isRendered(int page) const { return main_.has(page); }
    QImage pageImage(int page);     // with its annotations; null: not rendered yet
    QImage detailImage(int page, QRectF* place, bool glance = false);  // a part of it, sharper; place in page points
    const std::vector<QRectF>& places() const { return places_; }
    // Pages small, for an overview: those shown there, `width` device pixels wide.
    Q_INVOKABLE void showSmall(int first, int last, int width);
    Q_INVOKABLE void hideSmall();  // they are let go after a while
    QImage smallImage(int page);  // with its annotations; null: not rendered yet
    std::vector<QRectF> photosOf(int page) const;  // where its photos are, as far as is known (page points)
    int toneOf(int page, bool small, bool detail) const;  // the page colour its image was rendered for

    // A glance at where a link leads: a second view of the document, small (see show). hideGlance():
    // no more, what was drawn for it is let go.
    Q_INVOKABLE void showGlance(const QRectF& view, qreal scale, bool settled);
    Q_INVOKABLE void hideGlance();
    QImage glanceImage(int page);  // with its annotations; null: not rendered yet

    // --- a finger or pen on the document -----------------------------------------------------
    // Down with a drawing tool, or on the selected annotation (to move it, or by its lower
    // right corner to resize it): true, and then move() and end(), or cancel().
    Q_INVOKABLE bool begin(qreal x, qreal y, qreal reach);
    Q_INVOKABLE void move(qreal x, qreal y);
    Q_INVOKABLE void end();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool tap(qreal x, qreal y, qreal reach);  // false: there was nothing there
    // The link there, or the nearest within reach: {box} and {url}, or {page, x, y, left, width}: the
    // place it leads to and the text there, from side to side. Empty: none.
    Q_INVOKABLE QVariantMap linkAt(qreal x, qreal y, qreal reach) const;
    Q_INVOKABLE void selectWord(qreal x, qreal y);  // held
    Q_INVOKABLE void extendSelection(qreal x, qreal y);  // from that word on, either way, as far as there
    Q_INVOKABLE void moveSelectionEnd(bool first, qreal x, qreal y);
    const QPolygonF& stroke() const { return stroke_; }
    std::vector<QPolygonF> previewStrokes() const;  // of the line being drawn, in document points
    qreal strokeWidth() const;  // of a new line (schema::kLineWidths)
    void setStrokeWidth(qreal width);
    QString inkMode() const;
    void setInkMode(const QString& mode);

    // --- the selected text, the selected annotation -------------------------------------------
    bool hasSelection() const { return selection_.from >= 0; }
    QString selectedText() const;
    QVariantList marks() const;  // rectangles of the selected text
    Q_INVOKABLE void markSelection(bool underline, const QString& color = {});  // empty: the tool's colour
    Q_INVOKABLE void copySelection();
    Q_INVOKABLE void clearSelection();
    QString selectedKey() const { return selected_; }
    QVariantMap selected() const;
    QRectF selectedFrame() const;
    Q_INVOKABLE void select(const QString& key);
    Q_INVOKABLE void setSelectedColor(const QString& color);
    Q_INVOKABLE void setSelectedLineWidth(qreal width);
    Q_INVOKABLE void setComment(const QString& key, const QString& text);
    Q_INVOKABLE void removeAnnotation(const QString& key);
    // Text on the page: fontSize 0, as large as the last one in this PDF or as the page's own text
    Q_INVOKABLE void addText(qreal x, qreal y, const QString& text, qreal fontSize = 0);
    Q_INVOKABLE void resizeText(bool larger);  // the selected text box, with its text: the next size
    Q_INVOKABLE void addNote(qreal x, qreal y, const QString& text);
    Q_INVOKABLE bool clipboardHasPicture() const;
    Q_INVOKABLE void pastePicture(qreal x, qreal y);
    Q_INVOKABLE void addPicture(qreal x, qreal y, const QUrl& file);
    // From the system's photo picker, where it is not one with the files' (iOS)
    Q_INVOKABLE bool hasPhotoLibrary() const;
    Q_INVOKABLE void choosePhoto(qreal x, qreal y);
    void placePicture(qreal x, qreal y, const gui::PictureFile& picture);
    QRectF dragFrame() const { return dragFrame_; }

    bool canUndo() const { return undone_ < edits_.size(); }
    bool canRedo() const { return undone_ > 0; }
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();

    QVariantList annotationList() const;
    Q_INVOKABLE QVariantList outline() const;
    Q_INVOKABLE void find(const QString& text, bool backwards, int from = -1);  // from a page; -1: the one in sight
    Q_INVOKABLE void clearFind();
    QRectF foundPlace() const { return foundPlace_; }
    QString findStatus() const { return findStatus_; }

    // --- reading aloud -----------------------------------------------------------------------
    Voice voice() const;
    QVariantList spokenWord() const { return spokenWord_; }
    QRectF spokenColumn() const { return spokenColumn_; }
    QVariantList spokenSentence() const { return spokenSentence_; }
    qreal speed() const;
    void setSpeed(qreal speed);
    bool ownSpeed() const;
    void setOwnSpeed(bool own);
    // From where it was ended, or the first sentence, in what is seen of a page
    Q_INVOKABLE void readAloud(const QRectF& seen);
    Q_INVOKABLE bool readAloudAt(qreal x, qreal y);  // the word there; false: none
    Q_INVOKABLE void readSelectionAloud();           // from its first word on
    Q_INVOKABLE void pauseReading();                 // or go on
    Q_INVOKABLE void stepReading(int by);            // sentences
    Q_INVOKABLE void endReading();
    gui::ReadAloud* reading() const { return readAloud_; }
    qint64 imageBytes() const;  // held for the pages, not counting the textures (PageItem::textureBytes)
    // The page's text, to be read out or tested
    pdf::Document* document() const { return doc_.get(); }

signals:
    void shared(const QString& file);
    void opened();
    void darkChanged();
    void toolChanged();
    void colorChanged();
    void inkModeChanged();
    void undoChanged();
    void selectedChanged();
    void selectionChanged();
    void annotationsChanged();
    void dragChanged();
    void strokeChanged();
    void findChanged();
    void voiceChanged();
    void spokenChanged();
    void spokenSentenceChanged();
    void speedChanged();
    void pageChanged(int page);  // its image; -1: all
    void smallChanged(int page);  // -1: all
    void goTo(qreal y);
    void linkTapped(const QVariantMap& link);  // as linkAt() tells it
    void glanceChanged(int page);
    void inSightChanged();
    void textWanted(qreal x, qreal y);
    void noteWanted(qreal x, qreal y);
    void pictureWanted(qreal x, qreal y);
    void failed(const QString& message);

private:
    struct Ann {
        QString key;
        Json data;
        QString type;
        int page = -1;
        QColor color;
        std::vector<QRectF> rects, nextRects;  // page points; nextRects on the page after
        std::vector<QPolygonF> paths;
        QRectF bounds;
        qreal width = 2, fontSize = 12;
        QString comment;
        bool external = false, picture = false;
        bool isArea() const { return type == "image" && !picture; }
    };
    struct Edit {
        std::optional<Json> before, after;
        std::string picture, pictureName;  // of one with a picture: its file
        int group = 0;  // edits of one gesture are undone together
    };
    struct Small {
        HeldImage image;
        int width = 0;
        gui::PageLook look;
    };
    struct Selection {
        int page = -1, from = -1, to = -1;
    };
    enum class Drag { None, Marking, Ink, Erasing, Moving, Resizing };

    void close();
    void receive(std::unique_ptr<pdf::Document> doc, const std::vector<QSizeF>& sizes, const QString& error);
    void importEmbedded();
    void reload();  // the annotations, from the library
    Ann view(const Json& data) const;
    const Ann* ann(const QString& key) const;
    QRectF badge(const Ann& a) const;  // the sign of its comment, page points; null: it has none
    const Ann* annotationAt(int page, QPointF pt, qreal reach) const;
    QPointF onPage(int page, QPointF at) const;  // kept on it
    QRectF onDocument(int page, const QRectF& r) const;
    void redraw(int page);  // -1: all
    void paint(QPainter& p, int page, qreal scale);
    bool marked(int page) const;
    QImage annotated(QImage image, int page, const QRectF& part = {});
    gui::PageLook lookNow() const;
    void eraseAt(QPointF at);
    void sharePlace();
    Json newAnnotation(const char* type, int page, int offset, qreal top) const;
    Json position(int page, const std::vector<QRectF>& rects) const;
    Json moved(const Ann& a, const QRectF& to) const;
    void mark(const Selection& s, bool underline, const QString& color = {});
    void edit(std::optional<Json> before, std::optional<Json> after, const gui::PictureFile& picture = {});
    void apply(const Edit& e, bool back);
    QImage pictureOf(const Ann& a);

    qint64 libraryId_ = 0;
    QString key_, title_, error_, item_;
    int opening_ = 0;
    bool editable_ = false, dark_ = false;
    std::unique_ptr<pdf::Document> doc_;
    std::unique_ptr<PageRenderer> smallRenderer_;
    std::map<int, Small> small_;
    struct {
        int first = 0, last = 0, width = 0;
    } smallShown_;  // as last asked for
    gui::PageLook look_;  // as the pages are asked for
    QTimer toneTimer_;
    std::vector<QRectF> places_;
    QSizeF size_;
    PageModel model_;
    PageImages main_, glance_;
    PageModel glanceModel_;
    bool inSight_ = true, away_ = false;
    QTimer awayTimer_, smallTimer_, glanceTimer_;

    std::vector<Ann> anns_;
    mutable std::map<QString, QRectF> badges_;  // by key, as they are drawn
    std::map<QString, QImage> pictures_;
    std::set<QString> picturesAsked_;
    Tool tool_ = Select;
    QString selected_;
    Selection selection_, word_;  // (word_: the one held, that a selection grows from)
    Drag drag_ = Drag::None;
    int dragPage_ = -1;
    QPointF dragStart_;
    qreal reach_ = 22;  // of a finger, in points
    QRectF dragFrom_, dragFrame_;
    QPolygonF stroke_;  // the document's points
    std::map<QString, std::vector<QPolygonF>> erased_;
    std::vector<Edit> edits_;
    size_t undone_ = 0;
    int group_ = 0;
    QTimer reloadTimer_;
    QTimer placeTimer_;  // the page read, told the other computers once it stays
    int placePage_ = -1;
    bool sharing_ = false;
    bool changing_ = false;

    QTimer findTimer_;
    QString findText_, findStatus_;
    bool findBackwards_ = false;
    int findPage_ = -1, findHit_ = -1;
    int findLeft_ = -1;              // pages still to look at for the next place; -1: it is found
    std::vector<int> findCounts_;    // places on each page; -1: not counted yet
    int findCounted_ = 0;            // (all before this page are)
    QElapsedTimer findSince_;
    void sayFound();
    QRectF foundPlace_;

    void spoken();  // another word
    gui::ReadAloud* readAloud_;
    QVariantList spokenWord_, spokenSentence_;
    QRectF spokenColumn_;
    bool behind_ = false;  // the app, other apps
    int heard_ = -1;       // the page read aloud last while it is
};

} // namespace on::mobile
