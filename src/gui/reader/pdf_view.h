#pragma once

#include <QAbstractScrollArea>
#include <QTimer>
#include <QElapsedTimer>
#include <QPointer>
#include <QImage>
#include <QMarginsF>
#include <QPolygonF>
#include <QRegion>

#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <vector>

#include "core/json.h"
#include "gui/page_colors.h"
#include "gui/reader/ink_shapes.h"
#include "gui/reader/picture_source.h"
#include "pdf/document.h"

class QLabel;
class QPlainTextEdit;
class QVariantAnimation;

namespace on::gui {

class CommentBubble;
class LinkPreview;
class ReadAloud;
class ReadAloudBar;
class RenderWorker;
class SelectionPopup;
class TranslationPopup;

enum class ReaderTool { Select, Highlight, Underline, Note, Text, Area, Ink, Eraser, Picture };

// Text selected on a page: where it is (the union of its lines, points from the page's top left).
struct PdfQuote {
    QString text;
    int page = -1;
    QRectF place;
};

// Continuous-scroll PDF view with an annotation overlay. Annotations are passed
// in as Zotero-style item data and edits are reported through signals; the
// owner (ReaderTab) persists them in the library.
class PdfView : public QAbstractScrollArea {
    Q_OBJECT
public:
    explicit PdfView(QWidget* parent = nullptr);
    ~PdfView() override;

    void open(const fs::path& path);  // throws on::Error
    pdf::Document* document() const { return doc_.get(); }
    int pageCount() const { return (int)pageSizes_.size(); }
    int currentPage() const;
    void goToPage(int page, double yPoints = -1);
    // A place on a page (points from its top left), as a link to it names: scrolled to, and
    // marked for a moment.
    void showPlace(int page, const QRectF& place);
    // Links followed in the PDF (and places shown for links in notes) keep where the view was:
    // goBack (Ctrl+Left, the mouse's back button) returns there, goForward (Ctrl+Right) to
    // where it went back from. A link followed after going back drops what was forward.
    bool canGoBack() const { return !back_.empty(); }
    bool canGoForward() const { return !forward_.empty(); }
    void goBack();
    void goForward();
    // Where a link in the PDF leads, shown small while the mouse rests on it: the preview,
    // and the part of the page in it (points); for tests.
    QWidget* linkPreview() const;
    QRectF linkPreviewArea() const;  // (on the page it shows)

    double zoom() const;  // 1.0 = 100 %
    void setZoom(double zoom, QPointF anchor = {-1, -1});
    void zoomIn();
    void zoomOut();
    void fitWidth();
    void fitPage();
    bool isFitWidth() const { return fit_ == Fit::Width; }

    // Where the view is, in the format of Zotero's .zotero-reader-state: pageIndex,
    // scale (percent, "page-width" or "page-fit"), and the viewport's top-left corner as
    // PDF coordinates of that page (top, left). Restoring needs a laid-out view.
    Json viewState() const;
    void restoreViewState(const Json& state);

    ReaderTool tool() const { return tool_; }
    void setTool(ReaderTool tool);
    QString color() const { return color_; }
    void setColor(const QString& color);
    double lineWidth() const { return lineWidth_; }  // of the lines drawn next (schema::kLineWidths)
    void setLineWidth(double width);
    InkMode inkMode() const { return inkMode_; }  // of the Draw tool: freehand, a line, an arrow
    void setInkMode(InkMode mode);
    void setEditable(bool editable);
    // Whether "Add to Note" is offered (a PDF filed under an item); on by default.
    void setNotesAvailable(bool available);

    // The picture of an annotation that has one (annotationPicture); null: not there (yet).
    std::function<QImage(const Json&)> pictureProvider;
    void setAnnotations(const std::vector<Json>& annotations);
    void selectAnnotation(const QString& key, bool scrollTo);
    QString selectedAnnotation() const { return selectedAnn_; }
    void editTextAnnotation(const QString& key);
    // An annotation's comment over the page: shown, or edited in place (edit).
    void showComment(const QString& key, bool edit);
    // Saves a comment being edited and closes it (before the view goes away).
    void finishComment();
    CommentBubble* commentBubble() const { return bubble_; }
    // Another file in the place of the one shown (replaced in the library), at the same
    // place. Throws, showing what it showed, when it cannot be opened.
    void reopen(const fs::path& path);
    QImage annotationImage(const Json& annotation, double scale);

    bool hasTextSelection() const { return selAnchorPage_ >= 0 && selFocusPage_ >= 0; }
    QString selectedText() const;
    PdfQuote selectedQuote() const;
    void clearTextSelection();
    void copySelection();
    // The selected text, or else the selected annotation's, translated by Google Translate,
    // shown under it (T, the menu, the selection's button; at once if so set).
    void translateSelection();
    void translateAnnotation(const QString& key);
    TranslationPopup* translationPopup() const { return translation_; }

    // Reads aloud from the first sentence in sight on, or from where it was ended if that is in
    // sight (R, the toolbar). The view goes with the word that is said, until it is scrolled away
    // from it; a click on a word goes on from there.
    ReadAloud* readAloud() const { return readAloud_; }
    void readAloudFromHere();

    // Viewport position of a point in page space (points).
    QPointF pageToViewport(int page, QPointF pagePoint) const { return toView(page, pagePoint); }
    // Where the badge of an annotation with a comment is drawn (viewport coordinates);
    // empty when the annotation has none.
    QRectF commentBadgeRect(const QString& key) const;

    void find(const QString& text, bool backwards);
    void clearFind();
    void setFindCaseSensitive(bool on);  // the next find searches again
    void requestThumbnails(double scale, const std::vector<bool>& have);  // (not those marked in have)

    // While hidden, the view drops its rendered pages after imagesMs and its render
    // thread and MuPDF caches after allMs (defaults 3 s and 20 s).
    void setReleaseDelays(int imagesMs, int allMs);
    int renderedPages() const { return (int)cache_.size(); }
    qint64 imageBytes() const;  // of the pages and the parts of them that are kept
    bool isSharp() const;       // all in sight is drawn at its own size, as it is to look
    bool isRendering() const { return worker_ != nullptr; }

    // Dark mode for the pages themselves (see darkPdfPages()); follows the theme.
    bool darkPages() const { return darkPages_; }
    void setDarkPages(bool dark);

signals:
    void darkPagesChanged(bool dark);
    void renderingRestarted();  // after being hidden for a while: ask for thumbnails again
    void pageChanged(int page);
    void zoomChanged(double zoom);
    void viewChanged();  // scrolled or zoomed
    void annotationCreated(const on::Json& data);
    // a picture put on a page: the annotation, without its annotationPicture, and the file
    void pictureCreated(const on::Json& data, const on::gui::PictureFile& picture);
    void annotationsCreated(const std::vector<on::Json>& data);  // one per page of a selection across pages
    void annotationChanged(const on::Json& data, const on::Json& from = {});  // (`from`: it as it was shown)
    void annotationDeleted(const QString& key);
    void annotationSelected(const QString& key);
    void findStatus(int current, int total);
    void thumbnailRendered(int page, const QImage& image);
    void quoteToNote(const on::gui::PdfQuote& quote);       // the selection, "Add to Note"
    void referenceCopied(const on::gui::PdfQuote& quote);   // "Copy Reference": the selection's
    void annotationReferenceCopied(const QString& key);      // an annotation's
    void toolChangeRequested(on::gui::ReaderTool tool);
    void libraryRequested();  // H: back to the library
    void panelToggleRequested(bool right);  // [ and ]: the panel on the left, on the right
    void contextTabRequested(int tab);      // I, N: Info (0) or Notes (1) beside the page
    void darkPagesToggleRequested();        // L: dark pages or the PDF's own colours
    void paletteColorRequested(int index);  // Q, W, E: the first, second, third colour of one's own
    void readAlong();                       // the word read aloud is another, and in sight

protected:
    void paintEvent(QPaintEvent* e) override;
    void changeEvent(QEvent* e) override;
    void showEvent(QShowEvent* e) override;
    void seenAgain();
    void minimise();
    void hideEvent(QHideEvent* e) override;
    void resizeEvent(QResizeEvent* e) override;
    void scrollContentsBy(int dx, int dy) override;
    void mousePressEvent(QMouseEvent* e) override;
    void mouseMoveEvent(QMouseEvent* e) override;
    void mouseReleaseEvent(QMouseEvent* e) override;
    void mouseDoubleClickEvent(QMouseEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void contextMenuEvent(QContextMenuEvent* e) override;
    bool viewportEvent(QEvent* e) override;
    bool eventFilter(QObject* watched, QEvent* e) override;

private:
    enum class Fit { None, Width, Page };
    enum class Drag { None, Selecting, Area, Ink, Erasing, Moving, Resizing };

    struct AnnView {
        QString key;
        Json data;
        QString type;
        int page = -1;
        QColor color;
        std::vector<QRectF> rects;     // page space (points)
        std::vector<QRectF> nextRects;  // on the page after: text across two pages (Zotero's nextPageRects)
        QRectF nextBounds;
        std::vector<QPolygonF> paths;  // ink, page space
        QRectF bounds;
        double width = 2;
        double fontSize = 12;
        QString comment;
        bool badge = false;  // has a comment to show as a badge (see hasCommentBadge)
        bool external = false;
        bool picture = false;  // a picture put on the page (an "image" without: an area of it)
        bool isArea() const { return type == "image" && !picture; }
    };

    struct Cached {
        QImage image;
        double scale = 0;
        PageLook look;
        QList<QRectF> photos;  // on it (page points)
    };
    // A page zoomed in so far that an image of all of it would be too large is drawn in parts at that
    // size, what is in sight and some way around it; under them the whole page, smaller.
    struct Part {
        int page = -1;
        double scale = 0;
        QRect box;  // of the page's image at that scale, in its pixels
        PageLook look;
        QImage image;
        QList<QRectF> photos;
    };

    // geometry
    void relayout(bool keepPosition = true);
    void updateScrollBars();
    QPointF scrollOffset() const;
    int pageAt(QPointF content, bool nearest = true) const;
    QPointF toPage(int page, QPointF content) const;
    QRectF toView(int page, const QRectF& pageRect) const;
    QPointF toView(int page, QPointF pagePoint) const;
    std::pair<int, int> visiblePages(double margin = 0) const;
    void requestRenders();
    void scrolled();
    int settling_ = 0;  // a layout or zoom is placing the view; scrolling meanwhile does not count
    QElapsedTimer fitKey_;  // since F was last pressed
    // A view not shown for a while gives back its rendered pages, render thread and
    // MuPDF caches; they come back when it is shown again.
    void releaseMemory();
    void startWorker();
    void onRendered(int page, double scale, quint64 generation, bool thumbnail, const PageLook& shown, const QImage& image,
                    const QList<QRectF>& photos);
    void onPartRendered(int page, double scale, const QRect& box, const PageLook& shown, const QImage& image, const QList<QRectF>& photos);
    double wholeScale(int page) const;       // of the image of all of it: the one shown, or smaller
    bool inParts(int page) const { return wholeScale(page) < shownScale() - 1e-3; }
    double shownScale() const { return scale_ * devicePixelRatioF(); }
    bool isExact(const Part& part) const { return std::abs(part.scale - shownScale()) < 1e-3 && part.look == look(); }
    QPointF pageCorner(int page) const;      // where its image begins in the viewport: on a pixel
    QRect partInSight(int page, const QMarginsF& around = {}) const;  // of its image at the scale shown
    QRegion partsThere(int page) const;      // those that are exact
    void trimImages();
    void dropImages();
    PageLook look() const;  // as the pages are to be shown

    // annotations
    AnnView makeView(const Json& data) const;
    // An underline is there where its line is; with `words`, all over the text above it too.
    const AnnView* annotationAt(int page, QPointF pt, bool words = false) const;
    bool hasCommentBadge(const AnnView& a) const;
    QRectF commentBadge(const AnnView& a, const QRectF& bounds) const;  // bounds in page space
    const AnnView* commentBadgeAt(QPointF viewPos) const;
    AnnView* findAnn(const QString& key);
    Json positionFromRects(int page, const std::vector<QRectF>& rects) const;
    Json baseAnnotation(const QString& type, int page, int charOffset, double top) const;
    void createFromSelection(const QString& type, const QString& color);
    void createInk();
    // Pictures put on a page, from the clipboard or a file: the menu where it was clicked;
    // the picture with its corner at (or, middle, its middle at) a point of the page.
    void showPictureMenu(int page, QPointF pt);
    void pastePicture();
    void placePicture(const PictureFile& picture, int page, QPointF pt, bool middle);
    struct ShownPicture {
        QImage image;
        QImage scaled;  // to the size it was last drawn at
    };
    const ShownPicture& pictureOf(const AnnView& a);
    void paintPicture(QPainter& p, const AnnView& a, const QRectF& onView, bool changing);
    std::map<QString, ShownPicture> pictures_;  // by annotation; dropped with the rendered pages
    void eraseAt(int page, QPointF pt);
    void commitMoved(Drag drag);
    // `resized`, when valid, is the annotation's new box (page space).
    // `textSize`, when above 0, that of its text.
    Json movedData(const AnnView& a, QPointF delta, const QRectF& resized = QRectF(), double textSize = 0) const;
    // Resizing boxes: text and pictures by any edge or corner, areas by the handles on their line
    // (by the rest of it they are moved: what is inside is the page's).
    enum Edge { EdgeLeft = 1, EdgeTop = 2, EdgeRight = 4, EdgeBottom = 8 };
    bool resizable(const AnnView& a) const;
    int edgesAt(const AnnView& a, QPointF viewPos) const;
    bool holds(const AnnView& a, QPointF viewPos) const;  // whether a box is taken hold of there
    double halfLine(const AnnView& a) const;  // of an area's line, on the screen
    double frameGap(const AnnView& a) const;  // from the selected one to the dashed line around it
    const AnnView* edgeAt(int page, QPointF viewPos, int* edges) const;
    QRectF resizedBounds(const AnnView& a) const;  // the box resized by the current drag
    // By a corner a text box is made larger or smaller with its text, as in Zotero; by an edge,
    // the text stays as large and only its lines get longer or shorter.
    double resizedTextSize(const AnnView& a) const;
    void setTextSize(const QString& key, double size);
    double newTextSize(int page) const;  // of a text box put there now
    QPointF moveBy(const AnnView& a) const;        // how far the current drag moves it
    QRectF roomFor(const AnnView& a) const;
    QRectF onPaper(int page, QRectF r) const;
    int pageUnder(QPointF pos) const;
    void deleteSelectedAnnotation();
    void setAnnotationColor(const QString& key, const QString& color);
    void setAnnotationLineWidth(const QString& key, double width);
    void closeTextEditor(bool commit);
    void paintReadAloud(QPainter& p, int page);
    void followReadAloud();  // to the word being said, if it is not well in sight
    void glideForReadAloud();
    void moveForReadAloud(QPointF to);
    bool readAloudInSight(bool well) const;
    void placeReadAloudBar();
    QString commentKeyAt(QPointF viewPos) const;  // an annotation with a comment to show there
    void placeComment();

    // painting
    void paintAnnotations(QPainter& p, int page);
    void paintTextSelection(QPainter& p, int page);
    void paintHighlight(QPainter& p, const QRectF& onView, QColor color) const;
    void paintUnderline(QPainter& p, const QRectF& onView, const QColor& color, double width) const;
    void showPopup();
    void hidePopup();
    void selectionMade();  // with the select tool: the buttons, and the translation if at once
    void translateText(const QString& text, int firstPage, const QRectF& first, int lastPage, const QRectF& last);
    void placeTranslation(bool chooseSide);
    void hideTranslation();
    void updateCursor(QPointF viewPos);

    std::unique_ptr<pdf::Document> doc_;
    std::unique_ptr<RenderWorker> worker_;
    fs::path path_;
    int files_ = 0;  // how many were opened (see reopen)
    int workers_ = 0;  // how many were started: what an earlier one still sends is not wanted
    QTimer releaseTimer_;  // hidden for a while: everything
    QTimer imagesTimer_;   // hidden for a moment: the rendered pages
    std::vector<QSizeF> pageSizes_;
    std::vector<QRectF> pageRects_;  // content coordinates (device-independent pixels)
    QSizeF contentSize_;
    double scale_ = 96.0 / 72.0;     // DIP per point
    Fit fit_ = Fit::Width;
    quint64 generation_ = 0;
    double renderDpr_ = 0;  // the devicePixelRatioF() pages were last asked for at
    bool darkPages_ = false;
    bool linksMarked_ = false, adaptColors_ = true;
    int tone_ = 0;  // the page colour (pageTone) for darkPages_
    std::map<int, Cached> cache_;
    std::vector<Part> parts_;  // the last that came at the end
    QPointF moving_;           // the way of the last scroll: parts are drawn farther ahead that way
    QPointF speed_;            // of it, pixels a second; none once it rests
    QElapsedTimer scrollClock_;
    // Zooming on and on: not each size on the way is drawn
    QElapsedTimer zoomClock_, drawnClock_;
    QTimer zoomTimer_;
    bool passing_ = false;
    bool minimised_ = false;
    int releaseAfter_ = 20000;  // ms
    QPointer<QWidget> window_;  // whose minimising is watched for
    QPointF lastOffset_;
    int lastPage_ = -1;

    ReaderTool tool_ = ReaderTool::Select;
    QString color_ = "#ffd400";
    double lineWidth_ = 2;
    InkMode inkMode_ = InkMode::Freehand;
    bool editable_ = true;
    bool notesAvailable_ = true;

    std::vector<AnnView> anns_;
    QString selectedAnn_;

    // the text selected: from where the drag began (anchor: page, character) to where the
    // mouse is (focus), on one page or across pages; no focus yet: nothing selected
    int selAnchorPage_ = -1, selAnchor_ = -1, selFocusPage_ = -1, selFocus_ = -1;
    struct SelSpan {  // its characters [from, to] on a page
        int page, from, to;
    };
    std::vector<SelSpan> selectionSpans() const;  // in reading order, page by page
    static QString joinedText(QString before, const QString& after);  // the text of two pages, read on
    Drag drag_ = Drag::None;
    int dragPage_ = -1;
    QPointF dragStart_;  // page space
    QPointF dragNow_;    // page space
    int resizeEdges_ = 0;
    QPolygonF ink_;
    std::set<QString> erased_;
    std::map<QString, std::vector<QPolygonF>> erasedPaths_;
    QElapsedTimer tripleClick_;
    QString lastInkKey_;
    QElapsedTimer lastInkTime_;
    QString pressedLink_;
    int pressedLinkPage_ = -1;
    double pressedLinkY_ = 0;
    std::map<int, std::vector<pdf::Link>> links_;

    struct Place {  // where the view is: its top left corner, on a page (points from its top left)
        int page = -1;
        QPointF at;
    };
    Place place() const;
    void goTo(const Place& place);
    void remember();  // where the view is, before a link moves it (see goBack)
    void followLink(int page, double y);
    std::vector<Place> back_, forward_;

    // the link to a page under a point of the viewport: its page and index there (-1s: none)
    std::pair<int, int> pageLinkAt(QPointF pos);
    void hoverLink(int page, int index);
    void lightLink(int page, int index);
    void paintHoveredLink(QPainter& p, int page);
    int litPage_ = -1, litIndex_ = -1;  // the link under the pointer
    PagePhotos photos_;
    mutable std::map<QString, QRectF> badges_;  // the signs of comments, by key (page points)
    std::vector<QRectF> lit_;           // where its letters are (page points)
    void showLinkPreview();
    void hideLinkPreview();
    QImage drawnPart(int page, const QRectF& area, double scale);  // as the page is drawn (dark, its colour)
    LinkPreview* linkPreview_ = nullptr;
    QTimer linkPreviewTimer_;
    QTimer previewLeaveTimer_;  // the mouse left the link: hidden, unless it went into the preview
    int previewPage_ = -1, previewIndex_ = -1;  // the link the mouse rests on

    ReadAloud* readAloud_ = nullptr;
    ReadAloudBar* readAloudBar_ = nullptr;
    QPointF readAloudTo_;
    QTimer readAloudGlide_;  // the view on its way to the word, as if a spring drew it there
    QElapsedTimer readAloudStep_;
    QPointF readAloudAt_, readAloudSpeed_;  // where it is, finer than a scroll bar; pixels a second
    QElapsedTimer looksAround_;             // since it was moved by hand
    bool followsReadAloud_ = true, movedForReadAloud_ = false;
    QElapsedTimer readAlong_;  // since it was last told

    int placePage_ = -1;  // a place shown (showPlace), fading
    QRectF place_;
    double placeShown_ = 0;
    QVariantAnimation* placeFade_ = nullptr;

    QString findText_;
    bool findCaseSensitive_ = false;
    std::vector<std::pair<int, std::vector<QRectF>>> hits_;
    int hitIndex_ = -1;

    SelectionPopup* popup_ = nullptr;
    TranslationPopup* translation_ = nullptr;
    struct TranslationAnchor {  // what is translated: its first and last line (page points)
        int firstPage = -1, lastPage = -1;
        QRectF first, last;
        bool above = false;  // shown above it (no room below)
    } translationAnchor_;
    QPlainTextEdit* textEditor_ = nullptr;
    QString editingKey_;
    CommentBubble* bubble_ = nullptr;
    QTimer hoverTimer_;    // the mouse rests on an annotation: show its comment
    QTimer unhoverTimer_;  // it left: hide the comment
    QString hoverKey_;
    QString pressedAnn_;  // a click on it (selected already, or on its badge) edits its comment
    QPointF pressPos_;
    QPointF mousePos_{-1, -1};  // in the viewport, while the mouse is over it
};

} // namespace on::gui
