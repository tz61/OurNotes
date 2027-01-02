#include "gui/reader/pdf_view.h"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QContextMenuEvent>
#include <QDesktopServices>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHelpEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLocale>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QRegion>
#include <QScrollBar>
#include <QStyleHints>
#include <QToolButton>
#include <QToolTip>
#include <QUrl>
#include <QVariantAnimation>

#include <cmath>

#include "core/schema.h"
#include "gui/app_context.h"
#include "gui/annotation_lines.h"
#include "gui/comment_sign.h"
#include "gui/common.h"
#include "gui/icons.h"
#include "gui/math_text.h"
#include "gui/memory.h"
#include "gui/read_aloud.h"
#include "gui/reader/comment_bubble.h"
#include "gui/reader/ink_shapes.h"
#include "gui/reader/line_widths.h"
#include "gui/reader/picture_source.h"
#include "gui/reader/read_aloud_bar.h"
#include "gui/reader/render_worker.h"
#include "gui/reader/translation_popup.h"
#include "gui/theme.h"

namespace on::gui {

namespace {

// The text box being typed in: keys it has no use for stay with it, instead of going on to
// the page (Ctrl+Shift+Space turned it, Alt+Left went a page back...).
class TextBoxEdit : public QPlainTextEdit {
public:
    using QPlainTextEdit::QPlainTextEdit;

protected:
    void keyPressEvent(QKeyEvent* e) override
    {
        QPlainTextEdit::keyPressEvent(e);
        e->accept();
    }
};

constexpr double kMargin = 12;
constexpr double kGap = 10;
constexpr double kBaseScale = 96.0 / 72.0;
constexpr double kNoteSize = 22;  // points
constexpr double kMostPixels = 6e6;       // of a whole page's image; beyond it the page is drawn in parts
constexpr qint64 kMostWhole = 96 << 20;   // bytes of whole pages kept beside those in sight
constexpr int kPartGrid = 128;            // parts begin and end on it (device pixels)
constexpr double kMostAhead = 1.5e6;      // pixels of one drawn ahead
constexpr double kPartsAhead = 384;       // how far around what is in sight they are drawn (device pixels, at least)
const double kZoomSteps[] = {0.25, 0.33, 0.5, 0.67, 0.75, 0.8, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0, 4.0, 5.0};

double r3(double v) { return std::round(v * 1000) / 1000; }

QRectF toQ(const pdf::Rect& r) { return QRectF(QPointF(r.x0, r.y0), QPointF(r.x1, r.y1)); }
pdf::Rect toP(const QRectF& r) { return {(float)r.left(), (float)r.top(), (float)r.right(), (float)r.bottom()}; }

double distanceToSegment(QPointF p, QPointF a, QPointF b)
{
    QPointF ab = b - a, ap = p - a;
    double len2 = ab.x() * ab.x() + ab.y() * ab.y();
    double t = len2 > 0 ? std::clamp((ap.x() * ab.x() + ap.y() * ab.y()) / len2, 0.0, 1.0) : 0;
    QPointF d = p - (a + t * ab);
    return std::hypot(d.x(), d.y());
}

} // namespace

// Floating buttons shown under a text selection (like Zotero's selection popup).
class SelectionPopup : public QFrame {
public:
    SelectionPopup(PdfView* view, QWidget* parent) : QFrame(parent)
    {
        setFrameShape(QFrame::StyledPanel);
        setAutoFillBackground(true);
        auto* h = new QHBoxLayout(this);
        h->setContentsMargins(4, 3, 4, 3);
        h->setSpacing(2);
        for (auto& c : schema::kAnnotationColors) {
            auto* b = new QToolButton(this);
            b->setIcon(colorIcon(c.hex, 16));
            b->setToolTip(QObject::tr("Highlight (%1)").arg(c.name));
            b->setAutoRaise(true);
            QObject::connect(b, &QToolButton::clicked, this, [this, hex = QString(c.hex)] { highlight(hex); });
            h->addWidget(b);
        }
        underline_ = addButton(h, icon("tool-underline"), QObject::tr("Underline"));
        copy_ = addButton(h, icon("copy"), QObject::tr("Copy"));
        reference_ = addButton(h, icon("type-link"), QObject::tr("Copy Reference (pasted into a note: the text, and a link here)"));
        translate_ = addButton(h, icon("translate"), QObject::tr("Translate (T)"));
        translate_->setObjectName("translateSelection");
        note_ = addButton(h, icon("new-note"), QObject::tr("Add to Note"));
        Q_UNUSED(view);
    }
    QToolButton* underline_;
    QToolButton* copy_;
    QToolButton* reference_;
    QToolButton* translate_;
    QToolButton* note_;
    std::function<void(const QString&)> highlight;

private:
    QToolButton* addButton(QHBoxLayout* h, const QIcon& ic, const QString& tip)
    {
        auto* b = new QToolButton(this);
        b->setIcon(ic);
        b->setToolTip(tip);
        b->setAutoRaise(true);
        h->addWidget(b);
        return b;
    }
};

// Where a link leads, small, under it (see PdfView::showLinkPreview): the pages as drawn, from
// where the link points on. With the mouse in it, the wheel scrolls it (with Shift, or a
// sideways wheel: across), on into the pages after and before; Ctrl+wheel zooms it, a drag
// moves it. Each time it is shown it begins afresh.
class LinkPreview : public QWidget {
public:
    explicit LinkPreview(QWidget* parent) : QWidget(parent)
    {
        setObjectName("linkPreview");
        setCursor(Qt::OpenHandCursor);
        hide();
    }

    std::function<QImage(int page, const QRectF& area, double scale)> draw;  // a page's part (points)
    std::function<QSizeF(int page)> pageSize;  // points
    int pages = 0;
    std::function<void(bool inside)> hovered;  // the mouse came in, or left

    void start(int page, QPointF at, QSize size, double scale)
    {
        page_ = page;
        at_ = at;
        scale_ = scale;
        tiles_.clear();
        resize(size);
        update();
    }
    QRectF area() const { return QRectF(at_, QSizeF(size()) / scale_); }  // on page(), points
    int page() const { return page_; }
    double scale() const { return scale_; }

protected:
    // a touchpad's pinch zooms this (macOS, Wayland; X11 sends Ctrl+wheel), and none of its
    // gestures is for the page under it
    bool event(QEvent* e) override
    {
        if (e->type() != QEvent::NativeGesture)
            return QWidget::event(e);
        auto* g = static_cast<QNativeGestureEvent*>(e);
        if (g->gestureType() == Qt::ZoomNativeGesture)
            zoom(1 + g->value(), g->position());
        e->accept();
        return true;
    }
    void paintEvent(QPaintEvent*) override
    {
        QPainter p(this);
        p.fillRect(rect(), palette().color(QPalette::Dark));  // (between pages)
        double dpr = devicePixelRatioF();
        double y = -at_.y() * scale_;  // the top of page_, here
        int page = page_;
        for (; page < pages && y < height(); ++page) {
            QSizeF size = pageSize(page);
            QRectF onWidget(-at_.x() * scale_, y, size.width() * scale_, size.height() * scale_);
            QRectF shown = onWidget & QRectF(rect());
            if (!shown.isEmpty()) {
                auto& tile = tileFor(page, QRectF((shown.topLeft() - onWidget.topLeft()) / scale_, shown.size() / scale_));
                // pixel for pixel from a device pixel (see PdfView::paintEvent; the tile is whole ones)
                QPointF at = (onWidget.topLeft() + tile.area.topLeft() * scale_) * dpr;
                p.drawImage(QRectF(QPointF(std::round(at.x()), std::round(at.y())) / dpr, tile.area.size() * scale_), tile.image);
            }
            y += size.height() * scale_ + kGap;
        }
        // the tiles of the pages here kept, and one each side (wheeled on through many: not all)
        tiles_.erase(tiles_.begin(), tiles_.lower_bound(page_ - 1));
        tiles_.erase(tiles_.upper_bound(page), tiles_.end());
        p.setPen(palette().color(QPalette::Mid));
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
    void wheelEvent(QWheelEvent* e) override
    {
        if (e->modifiers() & Qt::ControlModifier) {
            if (double steps = e->angleDelta().y() / 120.0; steps != 0)
                zoom(std::pow(1.1, steps), e->position());
        } else {
            QPointF d = e->pixelDelta().isNull() ? QPointF(e->angleDelta()) / 3 : QPointF(e->pixelDelta());
            if ((e->modifiers() & Qt::ShiftModifier) && d.x() == 0)
                d = QPointF(d.y(), 0);
            scrollBy(-d);
        }
        e->accept();  // (not the page's)
    }
    void mousePressEvent(QMouseEvent* e) override
    {
        dragFrom_ = e->position();
        setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent* e) override
    {
        if (e->buttons() & Qt::LeftButton) {
            scrollBy(dragFrom_ - e->position());
            dragFrom_ = e->position();
        }
    }
    void mouseReleaseEvent(QMouseEvent*) override { setCursor(Qt::OpenHandCursor); }
    void enterEvent(QEnterEvent*) override
    {
        if (hovered)
            hovered(true);
    }
    void leaveEvent(QEvent*) override
    {
        if (hovered)
            hovered(false);
    }
    void hideEvent(QHideEvent*) override { tiles_.clear(); }  // (drawn again when next shown)

private:
    static constexpr int kGap = 6;  // pixels between pages
    struct Tile {
        QRectF area;  // points
        QImage image;
    };

    double gap() const { return kGap / scale_; }  // points
    void scrollBy(QPointF pixels)
    {
        at_ += pixels / scale_;
        settle();
        update();
    }
    void zoom(double factor, QPointF pos)
    {
        double scale = std::clamp(scale_ * factor, std::min(0.4, scale_), std::max(4.0, scale_));  // (begun past these: no further)
        QPointF under = at_ + pos / scale_;  // (stays under the mouse)
        scale_ = scale;
        at_ = under - pos / scale_;
        tiles_.clear();
        settle();
        update();
    }
    // the top on the page it is in; not past the first page's top, the last one's foot, the sides
    void settle()
    {
        while (at_.y() < 0 && page_ > 0)
            at_.ry() += pageSize(--page_).height() + gap();
        while (page_ + 1 < pages && at_.y() >= pageSize(page_).height() + gap())
            at_.ry() -= pageSize(page_++).height() + gap();
        QSizeF shown = QSizeF(size()) / scale_, page = pageSize(page_);
        if (page_ + 1 >= pages)
            at_.setY(std::min(at_.y(), std::max(0.0, page.height() - shown.height())));
        at_.setY(std::max(0.0, at_.y()));
        at_.setX(std::clamp(at_.x(), 0.0, std::max(0.0, page.width() - shown.width())));
    }
    // a part of a page drawn, around what is to be shown (moving a little draws nothing again)
    const Tile& tileFor(int page, const QRectF& needed)
    {
        auto it = tiles_.find(page);
        // (where a page's edge shows, rounding can put needed a hair past area)
        if (it == tiles_.end() || !it->second.area.adjusted(-1e-6, -1e-6, 1e-6, 1e-6).contains(needed)) {
            QRectF area = needed.adjusted(-needed.width() / 2, -needed.height(), needed.width() / 2, needed.height()) &
                          QRectF(QPointF(), pageSize(page));
            double px = scale_ * devicePixelRatioF();  // (to whole device pixels, as it is drawn)
            QRect pixels = QRectF(area.topLeft() * px, area.size() * px).toAlignedRect();
            area = QRectF(QPointF(pixels.topLeft()) / px, QSizeF(pixels.size()) / px);
            it = tiles_.insert_or_assign(page, Tile{area, draw(page, area, scale_)}).first;
        }
        return it->second;
    }

    int page_ = 0;
    QPointF at_;  // the top left, on page_ (points)
    double scale_ = 1;
    std::map<int, Tile> tiles_;
    QPointF dragFrom_;
};

PdfView::PdfView(QWidget* parent) : QAbstractScrollArea(parent)
{
    setProperty("onDesk", true);  // (the ground its scroll bars are on)
    setFocusPolicy(Qt::StrongFocus);
    viewport()->setMouseTracking(true);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    verticalScrollBar()->setSingleStep(40);
    horizontalScrollBar()->setSingleStep(40);
    popup_ = new SelectionPopup(this, viewport());
    popup_->hide();
    translation_ = new TranslationPopup(viewport());
    connect(translation_, &TranslationPopup::sizeChanged, this, [this] { placeTranslation(true); });
    bubble_ = new CommentBubble(viewport());
    hoverTimer_.setSingleShot(true);
    hoverTimer_.setInterval(350);
    connect(&hoverTimer_, &QTimer::timeout, this, [this] {
        if (!hoverKey_.isEmpty() && commentKeyAt(mousePos_) == hoverKey_)
            showComment(hoverKey_, false);
    });
    linkPreview_ = new LinkPreview(viewport());
    linkPreview_->draw = [this](int page, const QRectF& area, double scale) { return drawnPart(page, area, scale); };
    linkPreview_->pageSize = [this](int page) { return pageSizes_[page]; };
    linkPreview_->hovered = [this](bool inside) {
        if (inside)
            previewLeaveTimer_.stop();  // (moved from the link into it: kept)
        else
            hideLinkPreview();
    };
    linkPreviewTimer_.setSingleShot(true);
    linkPreviewTimer_.setInterval(350);
    connect(&linkPreviewTimer_, &QTimer::timeout, this, &PdfView::showLinkPreview);
    previewLeaveTimer_.setSingleShot(true);
    previewLeaveTimer_.setInterval(300);  // (time to move the mouse from the link into it)
    connect(&previewLeaveTimer_, &QTimer::timeout, this, [this] {
        if (!linkPreview_->underMouse())
            hideLinkPreview();
    });
    unhoverTimer_.setSingleShot(true);
    unhoverTimer_.setInterval(250);
    connect(&unhoverTimer_, &QTimer::timeout, this, [this] {
        if (bubble_->isVisible() && !bubble_->isEditing() && !bubble_->underMouse() &&
            commentKeyAt(mousePos_) != bubble_->key())
            bubble_->finish(false);
    });
    connect(bubble_, &CommentBubble::left, &unhoverTimer_, qOverload<>(&QTimer::start));
    connect(bubble_, &CommentBubble::editRequested, this, [this](const QString& key) { showComment(key, true); });
    connect(bubble_, &CommentBubble::edited, this, [this](const QString& key, const QString& comment) {
        auto* a = findAnn(key);
        if (!a || a->external || !editable_)
            return;
        Json data = a->data;
        data["annotationComment"] = ss(comment);
        emit annotationChanged(data, Json(a->data));
    });
    darkPages_ = darkPdfPages();
    linksMarked_ = highlightPdfLinks();
    adaptColors_ = adaptPageColors();
    tone_ = pageTone(darkPages_);
    if (auto* ctx = AppContext::tryGet()) {
        connect(ctx, &AppContext::appearanceChanged, this, [this] {
            setDarkPages(darkPdfPages());
            linksMarked_ = highlightPdfLinks();
            adaptColors_ = adaptPageColors();
            requestRenders();  // (the pages stay as they are until they are drawn anew)
        });
        connect(ctx, &AppContext::pageToneChanged, this, [this] {
            tone_ = pageTone(darkPages_);
            requestRenders();
            viewport()->update();  // (meanwhile the paper alone, see toneVeil)
        });
    }
    popup_->highlight = [this](const QString& c) { createFromSelection("highlight", c); };
    connect(popup_->underline_, &QToolButton::clicked, this, [this] { createFromSelection("underline", color_); });
    connect(popup_->copy_, &QToolButton::clicked, this, [this] {
        copySelection();
        hidePopup();
    });
    connect(popup_->reference_, &QToolButton::clicked, this, [this] {
        if (hasTextSelection())
            emit referenceCopied(selectedQuote());
        hidePopup();
    });
    connect(popup_->translate_, &QToolButton::clicked, this, [this] {
        hidePopup();
        translateSelection();
    });
    connect(popup_->note_, &QToolButton::clicked, this, [this] {
        if (hasTextSelection())
            emit quoteToNote(selectedQuote());
        hidePopup();
    });
    placeFade_ = new QVariantAnimation(this);
    placeFade_->setDuration(2400);
    placeFade_->setStartValue(1.0);
    placeFade_->setKeyValueAt(0.5, 1.0);  // (shown a while, then fading)
    placeFade_->setEndValue(0.0);
    connect(placeFade_, &QVariantAnimation::valueChanged, this, [this](const QVariant& v) {
        placeShown_ = v.toDouble();
        viewport()->update();
    });
    readAloud_ = new ReadAloud(this);
    readAloudBar_ = new ReadAloudBar(readAloud_, viewport());
    readAloudGlide_.setTimerType(Qt::PreciseTimer);
    readAloudGlide_.setInterval(8);
    connect(&readAloudGlide_, &QTimer::timeout, this, &PdfView::glideForReadAloud);
    connect(readAloudBar_, &ReadAloudBar::used, this, [this] {
        followsReadAloud_ = true;
        looksAround_.invalidate();
    });
    connect(readAloud_, &ReadAloud::stateChanged, this, [this] {
        const bool on = readAloud_->isOn();
        if (on && !readAloudBar_->isVisible())
            placeReadAloudBar();
        readAloudBar_->setVisible(on);
        if (!on)
            readAloudGlide_.stop();
        viewport()->update();
    });
    connect(readAloud_, &ReadAloud::speedChanged, this, &PdfView::placeReadAloudBar);
    connect(readAloud_, &ReadAloud::moved, this, [this] {
        viewport()->update();
        if (!readAloud_->isOn())
            return;
        followReadAloud();
        // (listened to with the page in front, it is being read)
        if (readAloud_->state() == ReadAloud::Reading && isVisible() && (!readAlong_.isValid() || readAlong_.elapsed() > 5000)) {
            readAlong_.start();
            emit readAlong();
        }
    });
    lastInkTime_.invalidate();
    releaseTimer_.setSingleShot(true);
    connect(&releaseTimer_, &QTimer::timeout, this, &PdfView::releaseMemory);
    // rendered pages are the bulk (megabytes each) and quick to render again
    zoomTimer_.setSingleShot(true);
    zoomTimer_.setInterval(90);
    connect(&zoomTimer_, &QTimer::timeout, this, [this] {
        if (std::exchange(passing_, false))
            requestRenders();
    });
    imagesTimer_.setSingleShot(true);
    imagesTimer_.setInterval(3000);
    connect(&imagesTimer_, &QTimer::timeout, this, [this] {
        dropImages();
        pictures_.clear();
        ++generation_;
        if (worker_)
            worker_->setQueue({});  // nor those still to come (shown again, they are asked for)
        releaseFreedMemory();
    });
}

PdfView::~PdfView()
{
    readAloud_->blockSignals(true);  // (those it would tell may be gone)
    readAloud_->setDocument(nullptr);
    worker_.reset();
    doc_.reset();
    releaseFreedMemory();
}

void PdfView::open(const fs::path& path)
{
    auto doc = pdf::Document::open(path);
    if (doc->needsPassword())
        throw Error("This PDF is password-protected.");
    readAloud_->setDocument(doc.get());
    doc_ = std::move(doc);
    pageSizes_.clear();
    for (int i = 0; i < doc_->pageCount(); ++i) {
        auto s = doc_->pageSize(i);
        pageSizes_.push_back(QSizeF(s.width, s.height));
    }
    path_ = path;
    ++files_;
    hideTranslation();
    dropImages();
    links_.clear();
    photos_ = {};
    startWorker();
    relayout(false);
}

void PdfView::reopen(const fs::path& path)
{
    bubble_->finish(true);  // (what is being written, saved while its page is there)
    closeTextEditor(true);
    auto state = viewState();
    readAloud_->setDocument(nullptr);
    auto before = std::move(doc_);
    try {
        open(path);
    } catch (...) {
        doc_ = std::move(before);
        readAloud_->setDocument(doc_.get());
        throw;
    }
    // nothing of the old pages' text or places
    drag_ = Drag::None;
    dragPage_ = -1;
    pressedLink_.clear();
    pressedAnn_.clear();
    placePage_ = -1;
    back_.clear();
    forward_.clear();
    hideLinkPreview();
    hidePopup();
    clearTextSelection();
    clearFind();
    ++generation_;  // (pages of the old file still on their way are not shown)
    restoreViewState(state);
}

void PdfView::startWorker()
{
    worker_ = std::make_unique<RenderWorker>(path_);
    ++workers_;
    connect(worker_.get(), &RenderWorker::rendered, this,
            [this, from = workers_](int page, double scale, quint64 generation, bool thumbnail, const PageLook& shown, const QImage& image,
                                    const QList<QRectF>& photos) {
                if (from != workers_ || !worker_)  // (perhaps a page of the file shown before)
                    return;
                worker_->arrived();
                onRendered(page, scale, generation, thumbnail, shown, image, photos);
            });
    connect(worker_.get(), &RenderWorker::partRendered, this,
            [this, from = workers_](int page, double scale, const QRect& box, const PageLook& shown, const QImage& image,
                                    const QList<QRectF>& photos) {
                if (from != workers_ || !worker_)
                    return;
                worker_->arrived();
                onPartRendered(page, scale, box, shown, image, photos);
            });
    connect(worker_.get(), &RenderWorker::photosFound, this, [this, file = files_](int page, const QList<QRectF>& photos) {
        if (auto it = cache_.find(page); file == files_ && it != cache_.end() && !it->second.look.changesPage())
            it->second.photos = photos;
    });
}

void PdfView::setReleaseDelays(int imagesMs, int allMs)
{
    imagesTimer_.setInterval(imagesMs);
    releaseAfter_ = allMs;
}

void PdfView::releaseMemory()
{
    pictures_.clear();
    if (!worker_)
        return;
    worker_.reset();  // stops its thread and closes its copy of the document
    if (minimised_) {
        // (what is in sight is there at once when the window is back, if not sharp yet)
        parts_.clear();
        const auto [first, last] = visiblePages();
        for (auto it = cache_.begin(); it != cache_.end();)
            it = it->first < first || it->first > last ? cache_.erase(it) : std::next(it);
    } else {
        dropImages();
    }
    ++generation_;
    if (doc_)
        doc_->releaseMemory();
    releaseFreedMemory();
}

void PdfView::showEvent(QShowEvent* e)
{
    QAbstractScrollArea::showEvent(e);
    if (window() != window_) {
        if (window_)
            window_->removeEventFilter(this);
        window_ = window();
        window_->installEventFilter(this);
    }
    if (!window_->isMinimized())  // (Windows says so of what is in a window right after it was minimised)
        seenAgain();
}

void PdfView::seenAgain()
{
    releaseTimer_.stop();
    imagesTimer_.stop();
    minimised_ = false;
    if (worker_)
        requestRenders();  // (only the pages it has no image of, e.g. all after imagesTimer_)
    if (!worker_ && !path_.empty())
        // not for a tab shown only in passing, e.g. while several tabs are being closed
        QTimer::singleShot(50, this, [this] {
            if (isVisible() && !worker_) {
                startWorker();
                requestRenders();
                emit renderingRestarted();
            }
        });
}

void PdfView::hideEvent(QHideEvent* e)
{
    QAbstractScrollArea::hideEvent(e);
    hideLinkPreview();
    if (!e->spontaneous()) {  // another tab was chosen (not a minimised window)
        bubble_->finish(true);
        if (worker_)
            worker_->setQueue({});  // (what the tab chosen draws does not wait for this one's)
        imagesTimer_.start();
        releaseTimer_.start(releaseAfter_);
    } else {
        minimise();
    }
}

// Or its application is hidden
void PdfView::minimise()
{
    minimised_ = true;
    releaseTimer_.start(std::min(releaseAfter_, 5000));  // (what was in sight stays, and is there when it is back)
}

// --- geometry ------------------------------------------------------------------------------

QPointF PdfView::scrollOffset() const
{
    return QPointF(horizontalScrollBar()->value(), verticalScrollBar()->value());
}

void PdfView::relayout(bool keepPosition)
{
    // remember what is at the top of the viewport
    int anchorPage = -1;
    double anchorY = 0;
    if (keepPosition && !pageRects_.empty()) {
        QPointF top = scrollOffset() + QPointF(0, 1);
        anchorPage = pageAt(top);
        anchorY = toPage(anchorPage, top).y();
    }
    double vpW = viewport()->width(), vpH = viewport()->height();
    double maxW = 0, maxH = 0;
    for (auto& s : pageSizes_) {
        maxW = std::max(maxW, s.width());
        maxH = std::max(maxH, s.height());
    }
    if (maxW > 0) {
        if (fit_ == Fit::Width)
            scale_ = std::max(0.1, (vpW - 2 * kMargin) / maxW);
        else if (fit_ == Fit::Page)
            scale_ = std::max(0.1, std::min((vpW - 2 * kMargin) / maxW, (vpH - 2 * kMargin) / maxH));
    }
    double contentW = maxW * scale_ + 2 * kMargin;
    double width = std::max(contentW, vpW);
    pageRects_.clear();
    double y = kMargin;
    for (auto& s : pageSizes_) {
        double w = s.width() * scale_, h = s.height() * scale_;
        pageRects_.push_back(QRectF((width - w) / 2, y, w, h));
        y += h + kGap;
    }
    contentSize_ = QSizeF(contentW, y - kGap + kMargin);
    // The scroll bars take the new size before the view is put back where it was; in
    // between, the old offset points elsewhere (dozens of pages away, deep into a long
    // document), and the renders asked for there dropped the pages in view: blank
    // pages while zooming. Only the final place counts.
    ++settling_;
    updateScrollBars();
    if (anchorPage >= 0)
        verticalScrollBar()->setValue(int(pageRects_[anchorPage].top() + anchorY * scale_ - 1));
    --settling_;
    if (settling_ == 0)
        scrolled();
    else
        viewport()->update();
}

void PdfView::updateScrollBars()
{
    auto vp = viewport()->size();
    horizontalScrollBar()->setRange(0, std::max(0, int(contentSize_.width() - vp.width())));
    horizontalScrollBar()->setPageStep(vp.width());
    verticalScrollBar()->setRange(0, std::max(0, int(contentSize_.height() - vp.height())));
    verticalScrollBar()->setPageStep(vp.height());
}

int PdfView::pageAt(QPointF content, bool nearest) const
{
    for (size_t i = 0; i < pageRects_.size(); ++i)
        if (content.y() <= pageRects_[i].bottom() + kGap / 2)
            return (nearest || pageRects_[i].contains(content)) ? (int)i : -1;
    return nearest && !pageRects_.empty() ? (int)pageRects_.size() - 1 : -1;
}

QPointF PdfView::toPage(int page, QPointF content) const
{
    return (content - pageRects_[page].topLeft()) / scale_;
}

QRectF PdfView::toView(int page, const QRectF& r) const
{
    QPointF origin = pageRects_[page].topLeft() - scrollOffset();
    return QRectF(origin + r.topLeft() * scale_, r.size() * scale_);
}

QPointF PdfView::toView(int page, QPointF p) const
{
    return pageRects_[page].topLeft() - scrollOffset() + p * scale_;
}

std::pair<int, int> PdfView::visiblePages(double margin) const
{
    double top = verticalScrollBar()->value() - margin;
    double bottom = verticalScrollBar()->value() + viewport()->height() + margin;
    int first = -1, last = -1;
    for (size_t i = 0; i < pageRects_.size(); ++i) {
        if (pageRects_[i].bottom() < top)
            continue;
        if (pageRects_[i].top() > bottom)
            break;
        if (first < 0)
            first = (int)i;
        last = (int)i;
    }
    return {first, last};
}

int PdfView::currentPage() const
{
    if (pageRects_.empty())
        return 0;
    double y = verticalScrollBar()->value() + viewport()->height() / 3.0;
    return std::max(0, pageAt(QPointF(0, y)));
}

void PdfView::goToPage(int page, double yPoints)
{
    if (page < 0 || page >= pageCount())
        return;
    double y = pageRects_[page].top() - kGap / 2;
    if (yPoints >= 0)
        y = pageRects_[page].top() + yPoints * scale_ - viewport()->height() / 4.0;
    verticalScrollBar()->setValue(int(y));
}

double PdfView::zoom() const { return scale_ / kBaseScale; }

void PdfView::setZoom(double zoom, QPointF anchor)
{
    zoom = std::clamp(zoom, 0.1, 8.0);
    QPointF content, pagePt;
    int page = -1;
    if (anchor.x() >= 0) {
        content = anchor + scrollOffset();
        page = pageAt(content);
        if (page >= 0)
            pagePt = toPage(page, content);
    }
    fit_ = Fit::None;
    scale_ = zoom * kBaseScale;
    ++generation_;
    // (the next step soon after the last: another will follow. What is there is stretched until it
    // rests, but drawn anew now and then on the way)
    passing_ = zoomClock_.isValid() && zoomClock_.elapsed() < 120 && drawnClock_.isValid() && drawnClock_.elapsed() < 260;
    zoomClock_.restart();
    zoomTimer_.start();
    speed_ = {};
    ++settling_;  // see relayout
    relayout(page < 0);
    if (page >= 0) {
        QPointF newContent = pageRects_[page].topLeft() + pagePt * scale_;
        horizontalScrollBar()->setValue(int(newContent.x() - anchor.x()));
        verticalScrollBar()->setValue(int(newContent.y() - anchor.y()));
    }
    --settling_;
    scrolled();
    emit zoomChanged(this->zoom());
}

Json PdfView::viewState() const
{
    Json state = Json::object();
    if (!doc_ || pageRects_.empty())
        return state;
    int page = currentPage();
    // the corner may lie outside the page (in the margin, or on the page above); the
    // page's coordinate system extends there
    QPointF corner = toPage(page, scrollOffset());
    auto pdf = doc_->pageToPdf(page, pdf::Point{float(corner.x()), float(corner.y())});
    state["pageIndex"] = page;
    if (fit_ == Fit::Width)
        state["scale"] = "page-width";
    else if (fit_ == Fit::Page)
        state["scale"] = "page-fit";
    else
        state["scale"] = std::round(zoom() * 1000) / 10;
    // tenths of a point, so the view comes back to the pixel (Zotero reads either)
    state["top"] = std::round(double(pdf.y) * 10) / 10;
    state["left"] = std::round(double(pdf.x) * 10) / 10;
    state["scrollMode"] = 0;
    state["spreadMode"] = 0;
    return state;
}

void PdfView::restoreViewState(const Json& state)
{
    if (!doc_ || pageRects_.empty())
        return;
    auto scale = state.value("scale", Json());
    if (scale.is_number()) {
        fit_ = Fit::None;
        scale_ = std::clamp(scale.get<double>() / 100, 0.1, 8.0) * kBaseScale;
    } else if (scale == "page-fit") {
        fit_ = Fit::Page;
    } else if (scale.is_string()) {  // "page-width", or pdf.js's "auto"
        fit_ = Fit::Width;
    }
    ++generation_;
    relayout(false);
    emit zoomChanged(zoom());
    auto pageIndex = state.value("pageIndex", Json());
    int page = pageIndex.is_number_integer() ? std::clamp(pageIndex.get<int>(), 0, pageCount() - 1) : 0;
    auto top = state.value("top", Json()), left = state.value("left", Json());
    if (top.is_number() && left.is_number()) {
        auto p = doc_->pdfToPage(page, pdf::Point{left.get<float>(), top.get<float>()});
        QPointF corner = pageRects_[page].topLeft() + QPointF(p.x, p.y) * scale_;
        horizontalScrollBar()->setValue(int(std::lround(corner.x())));
        verticalScrollBar()->setValue(int(std::lround(corner.y())));
    } else {
        goToPage(page);
    }
}

void PdfView::zoomIn()
{
    double z = zoom();
    for (double s : kZoomSteps)
        if (s > z + 0.01) {
            setZoom(s);
            return;
        }
}

void PdfView::zoomOut()
{
    double z = zoom();
    for (int i = (int)std::size(kZoomSteps) - 1; i >= 0; --i)
        if (kZoomSteps[i] < z - 0.01) {
            setZoom(kZoomSteps[i]);
            return;
        }
}

void PdfView::fitWidth()
{
    fit_ = Fit::Width;
    ++generation_;
    relayout();
    emit zoomChanged(zoom());
}

void PdfView::fitPage()
{
    fit_ = Fit::Page;
    ++generation_;
    relayout();
    emit zoomChanged(zoom());
}

void PdfView::resizeEvent(QResizeEvent* e)
{
    QAbstractScrollArea::resizeEvent(e);
    double old = scale_;
    relayout();
    if (std::abs(old - scale_) > 1e-6) {
        ++generation_;
        emit zoomChanged(zoom());
    }
    placeComment();
    placeReadAloudBar();
}

void PdfView::scrollContentsBy(int, int)
{
    if (settling_ != 0)
        return;
    if (!movedForReadAloud_ && readAloud_->isOn()) {
        // scrolled away from what is read aloud: the view stays there; back at it, it goes with it again
        readAloudGlide_.stop();
        followsReadAloud_ = readAloudInSight(false);
        looksAround_.start();
    }
    moving_ = scrollOffset() - lastOffset_;
    const double since = scrollClock_.isValid() ? double(scrollClock_.nsecsElapsed()) / 1e9 : 1;
    scrollClock_.restart();
    speed_ = since > 0.12 ? QPointF() : (speed_ + moving_ / std::max(since, 0.004)) / 2;
    scrolled();
}

// After the view moved (or its layout changed): what follows the pages, the renders
// for where it is now, and the page it shows.
void PdfView::scrolled()
{
    hidePopup();
    placeTranslation(false);  // (it goes with the text)
    hideLinkPreview();
    placeComment();
    if (textEditor_ && !editingKey_.isEmpty())
        if (auto* a = findAnn(editingKey_))
            textEditor_->setGeometry(toView(a->page, a->rects.empty() ? a->bounds : a->rects[0]).toRect());
    requestRenders();
    viewport()->update();
    int page = currentPage();
    if (page != lastPage_) {
        lastPage_ = page;
        emit pageChanged(page);
    }
    emit viewChanged();
}

// --- rendering ------------------------------------------------------------------------------

double PdfView::wholeScale(int page) const
{
    const auto& size = pageSizes_[page];
    return std::min(shownScale(), std::sqrt(kMostPixels / std::max(1.0, size.width() * size.height())));
}

QPointF PdfView::pageCorner(int page) const
{
    const double dpr = devicePixelRatioF();
    const QPointF at = pageRects_[page].topLeft() - scrollOffset();
    return {std::round(at.x() * dpr) / dpr, std::round(at.y() * dpr) / dpr};
}

QRect PdfView::partInSight(int page, const QMarginsF& around) const
{
    const double dpr = devicePixelRatioF(), scale = shownScale();
    const QPointF corner = pageCorner(page) * dpr;
    const QRect sight = QRectF(viewport()->rect()).marginsAdded(around).toAlignedRect();
    // (a pixel more: where it is painted is rounded to the window's)
    const QRect seen = QRectF(QPointF(sight.topLeft()) * dpr - corner, QSizeF(sight.size()) * dpr).toAlignedRect().adjusted(-1, -1, 1, 1);
    const auto& size = pageSizes_[page];
    return seen & QRect(0, 0, int(std::ceil(size.width() * scale - 1e-3)), int(std::ceil(size.height() * scale - 1e-3)));
}

QRegion PdfView::partsThere(int page) const
{
    QRegion there;
    for (auto& part : parts_)
        if (part.page == page && isExact(part))
            there += part.box;
    return there;
}

void PdfView::requestRenders()
{
    if (!worker_)
        return;
    const double dpr = devicePixelRatioF(), want = shownScale();
    renderDpr_ = dpr;
    lastOffset_ = scrollOffset();
    auto [first, last] = visiblePages(viewport()->height() * 0.75);
    if (first < 0)
        return;
    auto [firstSeen, lastSeen] = visiblePages();
    const double centerY = verticalScrollBar()->value() + viewport()->height() / 2.0;
    const PageLook now = look();
    std::vector<int> pages;
    for (int i = first; i <= last; ++i)
        pages.push_back(i);
    std::sort(pages.begin(), pages.end(), [&](int a, int b) {
        return std::abs(pageRects_[a].center().y() - centerY) < std::abs(pageRects_[b].center().y() - centerY);
    });
    if (passing_) {
        std::deque<RenderWorker::Request> bare;  // (a page that has just come into sight is not blank)
        for (int p : pages)
            if (p >= firstSeen && p <= lastSeen && !cache_.count(p))
                bare.push_back({p, wholeScale(p), generation_, false, now});
        worker_->setQueue(std::move(bare));
        trimImages();
        return;
    }
    drawnClock_.restart();
    // what is in sight first, then what may be there next: parts around it, and the pages beside
    std::deque<RenderWorker::Request> q, under, ahead, beside;
    const auto away = worker_->onTheWay();
    const double across = std::max(kPartsAhead / dpr, viewport()->width() / 4.0), along = std::max(kPartsAhead / dpr, viewport()->height() / 2.0);
    // (thrown: as far as it goes in the next quarter of a second; and first what will be in sight when it
    // has been drawn, not what will have passed by then)
    auto reach = [](double usual, double way, double speed, double most) {
        return way > 0 ? std::min(most, std::max(2 * usual, speed * 0.25)) : usual;
    };
    const double farX = 2.0 * viewport()->width(), farY = 2.5 * viewport()->height();
    const QMarginsF around(reach(across, -moving_.x(), -speed_.x(), farX), reach(along, -moving_.y(), -speed_.y(), farY),
                           reach(across, moving_.x(), speed_.x(), farX), reach(along, moving_.y(), speed_.y(), farY));
    const QPointF lead = speed_ * 0.07;
    const bool thrown = std::abs(lead.x()) > viewport()->width() / 5.0 || std::abs(lead.y()) > viewport()->height() / 5.0;
    const QMarginsF soon(-lead.x(), -lead.y(), lead.x(), lead.y());
    for (int p : pages) {
        const bool seen = p >= firstSeen && p <= lastSeen, parts = inParts(p);
        const double whole = wholeScale(p);
        auto it = cache_.find(p);
        // (under the parts, one that was drawn for a smaller zoom does as well)
        const bool there = it != cache_.end() && it->second.look == now &&
                           (parts ? it->second.scale > 0.75 * whole && it->second.scale < 1.001 * whole : std::abs(it->second.scale - whole) < 1e-3);
        if (!there)
            (parts ? seen ? under : beside : seen ? q : beside).push_back({p, whole, generation_, false, now});
        if (!parts)
            continue;
        QRegion have = partsThere(p);
        for (auto& r : away)
            if (!r.part.isNull() && r.page == p && std::abs(r.scale - want) < 1e-3 && r.look == now)
                have += r.part;
        const QRect all(0, 0, int(std::ceil(pageSizes_[p].width() * want - 1e-3)), int(std::ceil(pageSizes_[p].height() * want - 1e-3)));
        auto ask = [&](const QRect& box, std::deque<RenderWorker::Request>& queue) {
            if (box.isEmpty())
                return;
            const QRect grid = QRect(QPoint(box.left() / kPartGrid * kPartGrid, box.top() / kPartGrid * kPartGrid),
                                     QPoint((box.right() / kPartGrid + 1) * kPartGrid - 1, (box.bottom() / kPartGrid + 1) * kPartGrid - 1)) &
                               all;
            // (what is only ahead in pieces: what comes into sight meanwhile does not wait long)
            std::function<void(const QRect&)> add = [&](const QRect& missing) {
                if (&queue == &ahead && double(missing.width()) * missing.height() > kMostAhead) {
                    const bool wide = missing.width() > missing.height();
                    const int half = ((wide ? missing.left() + missing.width() / 2 : missing.top() + missing.height() / 2) / kPartGrid + 1) * kPartGrid;
                    QRect one = missing, other = missing;
                    wide ? one.setRight(half - 1) : one.setBottom(half - 1);
                    wide ? other.setLeft(half) : other.setTop(half);
                    add(one);
                    add(other);
                } else {
                    queue.push_back({p, want, generation_, false, now, missing});
                }
            };
            for (const QRect& missing : QRegion(grid) - have)
                add(missing);
            have += grid;
        };
        if (thrown)
            ask(partInSight(p, soon), q);
        if (seen)
            ask(partInSight(p), q);
        ask(partInSight(p, around), ahead);
    }
    // (the way it moves first)
    const double way = std::hypot(moving_.x(), moving_.y());
    const QPointF next = lastOffset_ + QRectF(viewport()->rect()).center() + (way > 0 ? moving_ / way * viewport()->height() / 2.0 : QPointF());
    auto far = [&](const RenderWorker::Request& r) {
        const QPointF d = pageRects_[r.page].topLeft() + QRectF(r.part).center() / dpr - next;
        return std::hypot(d.x(), d.y());
    };
    std::stable_sort(ahead.begin(), ahead.end(), [&](const auto& a, const auto& b) { return far(a) < far(b); });
    for (auto* more : {&under, &ahead, &beside})
        q.insert(q.end(), more->begin(), more->end());
    worker_->setQueue(std::move(q));
    trimImages();
}

qint64 PdfView::imageBytes() const
{
    qint64 bytes = 0;
    for (auto& [page, c] : cache_)
        bytes += c.image.sizeInBytes();
    for (auto& part : parts_)
        bytes += part.image.sizeInBytes();
    return bytes;
}

bool PdfView::isSharp() const
{
    auto [first, last] = visiblePages();
    for (int i = first; first >= 0 && i <= last; ++i) {
        if (inParts(i)) {
            if (const QRect seen = partInSight(i); !seen.isEmpty() && !(QRegion(seen) - partsThere(i)).isEmpty())
                return false;
        } else if (auto it = cache_.find(i); it == cache_.end() || std::abs(it->second.scale - shownScale()) > 1e-3 || it->second.look != look()) {
            return false;
        }
    }
    return first >= 0;
}

void PdfView::dropImages()
{
    cache_.clear();
    parts_.clear();
}

// Images far from what is in sight go: a page's by the number of pages and by their bytes, parts by
// their bytes.
void PdfView::trimImages()
{
    auto [first, last] = visiblePages(viewport()->height() * 0.75);
    if (first < 0)
        return;
    qint64 freed = 0;
    auto drop = [&](std::map<int, Cached>::iterator it) {
        freed += it->second.image.sizeInBytes();
        return cache_.erase(it);
    };
    qint64 whole = 0;
    for (auto it = cache_.begin(); it != cache_.end();) {
        if (it->first < first - 4 || it->first > last + 4) {
            it = drop(it);
        } else {
            if (it->first < first || it->first > last)
                whole += it->second.image.sizeInBytes();
            ++it;
        }
    }
    while (whole > kMostWhole) {
        auto lowest = cache_.begin(), highest = std::prev(cache_.end());
        auto farthest = first - lowest->first > highest->first - last ? lowest : highest;
        whole -= farthest->second.image.sizeInBytes();
        drop(farthest);
    }

    const QPointF middle = QRectF(viewport()->rect()).center();
    auto placeOf = [&](const Part& part) {  // in the viewport
        const double s = scale_ / part.scale;
        return QRectF(pageRects_[part.page].topLeft() - scrollOffset() + QPointF(part.box.topLeft()) * s, QSizeF(part.box.size()) * s);
    };
    auto gone = [&](auto which) {
        for (auto& part : parts_)
            if (which(part))
                freed += part.image.sizeInBytes();
        parts_.erase(std::remove_if(parts_.begin(), parts_.end(), which), parts_.end());
    };
    // another zoom's (or colours') until this one's are all there; of those before, the last two
    if (isSharp()) {
        gone([&](const Part& part) { return !inParts(part.page) || !isExact(part); });
    } else {
        std::vector<double> others;
        for (auto part = parts_.rbegin(); part != parts_.rend(); ++part)
            if (!isExact(*part) && std::find(others.begin(), others.end(), part->scale) == others.end())
                others.push_back(part->scale);
        if (others.size() > 2)
            gone([&](const Part& part) { return !isExact(part) && std::find(others.begin(), others.begin() + 2, part.scale) == others.begin() + 2; });
    }
    const double dpr = devicePixelRatioF();
    const qint64 most = std::max<qint64>(32 << 20, qint64(4 * 3 * dpr * dpr * viewport()->width() * viewport()->height()));
    qint64 bytes = 0;
    for (auto& part : parts_)
        bytes += part.image.sizeInBytes();
    while (bytes > most) {
        double farthest = -1;
        size_t which = 0;
        for (size_t i = 0; i < parts_.size(); ++i) {
            const QRectF at = placeOf(parts_[i]);
            const double away = std::hypot(std::max({at.left() - middle.x(), 0.0, middle.x() - at.right()}),
                                           std::max({at.top() - middle.y(), 0.0, middle.y() - at.bottom()}));
            if (away > farthest) {
                farthest = away;
                which = i;
            }
        }
        if (placeOf(parts_[which]).intersects(QRectF(viewport()->rect())))
            break;  // (all of them are in sight)
        bytes -= parts_[which].image.sizeInBytes();
        freed += parts_[which].image.sizeInBytes();
        parts_.erase(parts_.begin() + std::ptrdiff_t(which));
    }
    if (freed > (8 << 20))
        releaseFreedMemory();
}

PageLook PdfView::look() const { return {darkPages_, tone_, adaptColors_, linksMarked_}; }

void PdfView::onRendered(int page, double scale, quint64 generation, bool thumbnail, const PageLook& shown, const QImage& image,
                         const QList<QRectF>& photos)
{
    if (shown.dark != darkPages_)
        return;  // rendered before dark mode was switched
    if (thumbnail) {
        emit thumbnailRendered(page, image);
        return;
    }
    double want = scale_ * devicePixelRatioF();
    auto it = cache_.find(page);
    if (shown.links != linksMarked_ || shown.adapt != adaptColors_)
        return;  // (the one on its way is as it is to be; another tone's is nearer than none)
    bool exact = std::abs(scale - want) < 1e-3;
    if (!exact && it != cache_.end() && generation < generation_)
        return;  // keep the existing image until the right one arrives
    QImage img = image;
    img.setDevicePixelRatio(devicePixelRatioF());
    cache_[page] = {img, scale, shown, photos};
    trimImages();
    auto [first, last] = visiblePages();
    if (page >= first && page <= last)
        viewport()->update(pageRects_[page].translated(-scrollOffset()).toAlignedRect());
}

void PdfView::onPartRendered(int page, double scale, const QRect& box, const PageLook& shown, const QImage& image, const QList<QRectF>& photos)
{
    if (image.isNull() || page >= pageCount() || shown.dark != darkPages_ || shown.links != linksMarked_ || shown.adapt != adaptColors_)
        return;
    if (!inParts(page))
        return;  // (zoomed out meanwhile)
    Part part{page, scale, box, shown, image, photos};
    part.image.setDevicePixelRatio(devicePixelRatioF());
    if (!isExact(part)) {
        // (zoomed on meanwhile: still sharper than what is under it, but not than one that is right)
        const auto it = cache_.find(page);
        if (it != cache_.end() && scale < it->second.scale)
            return;
        const QRectF place(QPointF(box.topLeft()) / scale, QSizeF(box.size()) / scale);
        parts_.erase(std::remove_if(parts_.begin(), parts_.end(),
                                    [&](const Part& p) {
                                        return p.page == page && !isExact(p) &&
                                               place.contains(QRectF(QPointF(p.box.topLeft()) / p.scale, QSizeF(p.box.size()) / p.scale));
                                    }),
                     parts_.end());
    }
    parts_.push_back(std::move(part));
    trimImages();
    const double s = scale_ / scale;
    viewport()->update(QRectF(pageCorner(page) + QPointF(box.topLeft()) * s, QSizeF(box.size()) * s).toAlignedRect().adjusted(-1, -1, 1, 1));
}

void PdfView::requestThumbnails(double scale, const std::vector<bool>& have)
{
    if (!worker_)
        return;
    std::deque<RenderWorker::Request> q;
    for (int i = 0; i < pageCount(); ++i)
        if (i >= (int)have.size() || !have[i])
            q.push_back({i, scale, 0, true, {darkPages_, 0, adaptColors_}});
    worker_->addRequests(q);
}

QImage PdfView::annotationImage(const Json& data, double scale)
{
    auto v = makeView(data);
    if (!doc_ || v.page < 0 || v.rects.empty())
        return {};
    if (v.picture) {
        auto image = pictureProvider ? pictureProvider(data) : QImage();
        QSize most = (v.rects[0].size() * scale).toSize();
        if (!image.isNull() && (image.width() > most.width() || image.height() > most.height()))
            image = image.scaled(most.expandedTo({1, 1}), Qt::KeepAspectRatio, Qt::SmoothTransformation);
        image.setDevicePixelRatio(1);
        return image;
    }
    try {
        auto img = doc_->renderClip(v.page, (float)scale, toP(v.rects[0]));
        return QImage(img.pixels.data(), img.width, img.height, img.stride, QImage::Format_RGB888).copy();
    } catch (const std::exception&) {
        return {};
    }
}

void PdfView::setDarkPages(bool dark)
{
    if (dark == darkPages_)
        return;
    darkPages_ = dark;
    tone_ = pageTone(dark);  // the one remembered for these pages
    ++generation_;
    dropImages();
    requestRenders();
    viewport()->update();
    emit darkPagesChanged(dark);
}

void PdfView::changeEvent(QEvent* e)
{
    QAbstractScrollArea::changeEvent(e);
    if (e->type() == QEvent::PaletteChange)
        setDarkPages(darkPdfPages());
}

// --- painting --------------------------------------------------------------------------------

void PdfView::paintEvent(QPaintEvent*)
{
    QPainter p(viewport());
    QColor bg = colors().desk;
    p.fillRect(viewport()->rect(), bg);
    auto [first, last] = visiblePages();
    if (first < 0)
        return;
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    double dpr = devicePixelRatioF();
    // moved to a screen of another pixel density (nothing else asks for pages then): the
    // pages at this one, instead of the others' stretched until the next scroll
    if (worker_ && dpr != renderDpr_)
        requestRenders();
    for (int i = first; i <= last; ++i) {
        QRectF r = pageRects_[i].translated(-scrollOffset());
        p.fillRect(r.adjusted(1, 2, 2, 3), QColor(0, 0, 0, 45));
        p.fillRect(r, pageToneColor(darkPages_, tone_));
        auto it = cache_.find(i);
        // until it is there in the page's colour of now: its paper at once
        auto veil = [&](const QRectF& over, const PageLook& drawn, const QList<QRectF>& photos) {
            if (drawn.tone == tone_)
                return;
            p.save();
            QRegion paper(over.toAlignedRect());
            for (auto& photo : photos)
                paper -= QRegion(toView(i, photo).toRect());
            p.setClipRegion(paper, Qt::IntersectClip);
            p.fillRect(over, toneVeil(darkPages_, drawn.tone, tone_));
            p.restore();
        };
        // on a pixel of the window: at 150 % the view itself may begin in the middle of one, and the parts of
        // a page were then rounded one this way and one that way, with a line of its paper between them
        const QTransform toPixels = p.deviceTransform();
        const QPointF exact = toPixels.map(pageCorner(i));
        const QPointF corner = toPixels.inverted().map(QPointF(std::floor(exact.x() + 0.499), std::floor(exact.y() + 0.499)));
        const bool parts = inParts(i);
        const QRect seen = parts ? partInSight(i) : QRect();
        if (it != cache_.end() && std::abs(it->second.scale - scale_ * dpr) < 1e-3) {
            // pixel for pixel from a device pixel: stretched into the page's rect, which
            // is a pixel larger or smaller and often between pixels (at 150 % always),
            // every glyph was resampled and blurred
            p.setRenderHint(QPainter::SmoothPixmapTransform, false);
            p.drawImage(corner, it->second.image);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
            veil(r, it->second.look, it->second.photos);
        } else if (!parts || !(QRegion(seen) - partsThere(i)).isEmpty()) {
            if (it != cache_.end()) {  // another zoom's, until this one's arrives, or all of the page under its parts
                p.drawImage(r, it->second.image);
                veil(r, it->second.look, it->second.photos);
            }
            for (auto& part : parts_) {
                if (part.page != i || isExact(part))
                    continue;
                const double s = scale_ / part.scale;
                const QRectF at(r.topLeft() + QPointF(part.box.topLeft()) * s, QSizeF(part.box.size()) * s);
                if (!at.intersects(QRectF(viewport()->rect())))
                    continue;
                p.drawImage(at, part.image);
                veil(at, part.look, part.photos.isEmpty() && it != cache_.end() ? it->second.photos : part.photos);
            }
        }
        if (parts) {
            p.setRenderHint(QPainter::SmoothPixmapTransform, false);
            for (auto& part : parts_)
                if (part.page == i && isExact(part) && part.box.intersects(seen))
                    p.drawImage(corner + QPointF(part.box.topLeft()) / dpr, part.image);
            p.setRenderHint(QPainter::SmoothPixmapTransform);
        }
        paintHoveredLink(p, i);
        paintAnnotations(p, i);
        paintTextSelection(p, i);
        paintReadAloud(p, i);
        if (placePage_ == i && placeShown_ > 0) {  // a place a link named (showPlace)
            QColor c = palette().color(QPalette::Highlight);
            c.setAlphaF(0.4 * placeShown_);
            p.fillRect(toView(i, place_.adjusted(-2, -2, 2, 2)), c);
        }
        // find hits
        for (int h = 0; h < (int)hits_.size(); ++h) {
            if (hits_[h].first != i)
                continue;
            QColor c = h == hitIndex_ ? QColor(255, 140, 0, 110) : QColor(255, 220, 0, 90);
            for (auto& rect : hits_[h].second)
                p.fillRect(toView(i, rect), c);
        }
        // tool previews
        if (dragPage_ == i && drag_ == Drag::Area) {
            QRectF area = QRectF(dragStart_, dragNow_).normalized();
            p.setPen(QPen(QColor(color_), areaLine(lineWidth_, scale_), Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(toView(i, area));
        }
        if (dragPage_ == i && drag_ == Drag::Ink && ink_.size() > 1) {
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(QColor(color_), std::max(1.0, lineWidth_ * scale_), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            std::vector<QPolygonF> strokes =
                inkMode_ == InkMode::Freehand ? std::vector<QPolygonF>{ink_} : inkShape(inkMode_, ink_.first(), ink_.last(), lineWidth_);
            for (auto& path : strokes) {
                QPolygonF poly;
                for (auto& pt : path)
                    poly << toView(i, pt);
                p.drawPolyline(poly);
            }
        }
    }
}

void PdfView::paintAnnotations(QPainter& p, int page)
{
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    QPointF delta;
    bool resizing = drag_ == Drag::Resizing && dragPage_ == page;
    if (drag_ == Drag::Moving && dragPage_ == page)
        if (auto* a = findAnn(selectedAnn_))
            delta = moveBy(*a);
    for (auto& a : anns_) {
        bool onNext = a.page == page - 1 && !a.nextRects.empty();  // (its rest, on this page)
        if (a.page != page && !onNext)
            continue;
        bool selected = a.key == selectedAnn_;
        QPointF d = selected ? delta : QPointF();
        QColor c = a.color;
        const auto& paths = erasedPaths_.count(a.key) ? erasedPaths_[a.key] : a.paths;  // (not copied each paint)
        if (a.type == "highlight" || a.type == "underline") {
            for (auto& r : onNext ? a.nextRects : a.rects) {
                QRectF v = toView(page, r);
                if (a.type == "highlight")
                    paintHighlight(p, v, c);
                else
                    paintUnderline(p, v, c, a.width);
            }
        } else if (a.type == "note") {
            QRectF v = toView(page, a.bounds.translated(d));
            QPainterPath path;
            double fold = v.width() * 0.3;
            path.moveTo(v.topLeft());
            path.lineTo(v.topRight());
            path.lineTo(v.right(), v.bottom() - fold);
            path.lineTo(v.right() - fold, v.bottom());
            path.lineTo(v.bottomLeft());
            path.closeSubpath();
            p.setPen(QPen(c.darker(140), 1));
            p.setBrush(c);
            p.drawPath(path);
            QPainterPath corner;
            corner.moveTo(v.right(), v.bottom() - fold);
            corner.lineTo(v.right() - fold, v.bottom() - fold);
            corner.lineTo(v.right() - fold, v.bottom());
            corner.closeSubpath();
            p.setBrush(c.darker(125));
            p.drawPath(corner);
        } else if (a.type == "text") {
            if (a.key == editingKey_)
                continue;
            QRectF r = selected && resizing ? resizedBounds(a) : a.bounds.translated(d);
            QRectF v = toView(page, r);
            QFont f = font();
            f.setPixelSize(std::max(4, int((selected && resizing ? resizedTextSize(a) : a.fontSize) * scale_)));
            drawBoxText(&p, v, a.comment, f, c, devicePixelRatioF());
        } else if (a.picture) {
            QRectF r = selected && resizing ? resizedBounds(a) : a.bounds.translated(d);
            paintPicture(p, a, toView(page, r), selected && resizing);
        } else if (a.type == "image") {
            QRectF r = selected && resizing ? resizedBounds(a) : a.bounds.translated(d);
            p.setPen(QPen(c, areaLine(a.width, scale_)));
            p.setBrush(Qt::NoBrush);
            p.drawRect(toView(page, r));
        } else if (a.type == "ink") {
            p.setPen(QPen(c, std::max(1.0, a.width * scale_), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            for (auto& path : paths) {
                QPolygonF poly;
                for (auto& pt : path)
                    poly << toView(page, pt + d);
                p.drawPolyline(poly);
            }
        }
        if (selected) {
            QRectF b = onNext ? a.nextBounds : resizing ? resizedBounds(a) : a.bounds.translated(d);
            const double gap = frameGap(a);
            QRectF v = toView(page, b).adjusted(-gap, -gap, gap, gap);
            p.setPen(QPen(palette().color(QPalette::Highlight), 1.5, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRect(v);
            if (resizable(a)) {
                // handles on the corners and edges, each of which can be dragged
                p.setPen(QPen(palette().color(QPalette::Base), 1));
                p.setBrush(palette().color(QPalette::Highlight));
                QPointF c = v.center();
                for (QPointF h : {v.topLeft(), QPointF(c.x(), v.top()), v.topRight(), QPointF(v.right(), c.y()),
                                  v.bottomRight(), QPointF(c.x(), v.bottom()), v.bottomLeft(), QPointF(v.left(), c.y())})
                    p.drawRect(QRectF(h - QPointF(4, 4), QSizeF(8, 8)));
            }
        }
    }
    for (auto& a : anns_)
        if (a.page == page && hasCommentBadge(a)) {
            bool selected = a.key == selectedAnn_;
            QRectF b = selected && resizing ? resizedBounds(a) : a.bounds.translated(selected ? delta : QPointF());
            drawCommentSign(p, commentBadge(a, b), a.color);
        }
    p.restore();
}

void PdfView::paintHighlight(QPainter& p, const QRectF& onView, QColor color) const
{
    color.setAlphaF(0.42);
    // multiply darkens the paper under the text; on dark pages, screen lightens it
    p.setCompositionMode(darkPages_ ? QPainter::CompositionMode_Screen : QPainter::CompositionMode_Multiply);
    p.fillRect(onView, color);
    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
}

void PdfView::paintUnderline(QPainter& p, const QRectF& onView, const QColor& color, double width) const
{
    p.fillRect(underlinePlace(onView, width), color);
}

void PdfView::paintTextSelection(QPainter& p, int page)
{
    QColor c = palette().color(QPalette::Highlight);
    c.setAlphaF(0.35);
    // being dragged with the highlight or underline tool: already what it will be, as far as
    // the mouse has come
    bool marking = drag_ == Drag::Selecting && editable_;
    for (auto& span : selectionSpans())
        if (span.page == page)
            for (auto& r : doc_->text(page).rectsOf(span.from, span.to)) {
                QRectF v = toView(page, toQ(r));
                if (marking && tool_ == ReaderTool::Highlight)
                    paintHighlight(p, v, QColor(color_));
                else if (marking && tool_ == ReaderTool::Underline)
                    paintUnderline(p, v, QColor(color_), lineWidth_);
                else
                    p.fillRect(v, c);
            }
}

// --- annotations -------------------------------------------------------------------------------

void PdfView::setAnnotations(const std::vector<Json>& annotations)
{
    anns_.clear();
    badges_.clear();
    for (auto& a : annotations) {
        auto v = makeView(a);
        if (v.page >= 0 && v.page < pageCount())
            anns_.push_back(std::move(v));
    }
    if (!selectedAnn_.isEmpty() && !findAnn(selectedAnn_))
        selectedAnn_.clear();
    for (auto it = pictures_.begin(); it != pictures_.end();)  // (one not there: looked for again)
        it = it->second.image.isNull() || !findAnn(it->first) ? pictures_.erase(it) : std::next(it);
    placeComment();
    viewport()->update();
}

PdfView::AnnView PdfView::makeView(const Json& data) const
{
    AnnView v;
    v.key = jqs(data, "key");
    v.data = data;
    v.type = jqs(data, "annotationType");
    v.color = QColor(jqs(data, "annotationColor"));
    if (!v.color.isValid())
        v.color = QColor("#ffd400");
    v.comment = jqs(data, "annotationComment");
    // a sticky note's or a text box's comment is what it shows; the others get a badge
    v.badge = v.type != "note" && v.type != "text" && !v.comment.trimmed().isEmpty();
    v.external = jbool(data, "annotationIsExternal");
    v.picture = v.type == "image" && !jstr(data, "annotationPicture").empty();
    auto pos = data.value("annotationPosition", Json::object());
    if (pos.is_string()) {
        try {
            pos = Json::parse(pos.get<std::string>());
        } catch (...) {
            pos = Json::object();
        }
    }
    v.page = (int)jint(pos, "pageIndex", -1);
    if (!doc_ || v.page < 0 || v.page >= doc_->pageCount())
        return v;
    v.width = schema::lineWidthOf(data);
    v.fontSize = pos.value("fontSize", 12.0);
    for (auto& r : pos.value("rects", Json::array())) {
        if (!r.is_array() || r.size() != 4)
            continue;
        auto pr = doc_->pdfToPage(v.page, pdf::Rect{r[0].get<float>(), r[1].get<float>(), r[2].get<float>(),
                                                     r[3].get<float>()});
        v.rects.push_back(toQ(pr));
        v.bounds = v.bounds.isNull() ? toQ(pr) : v.bounds.united(toQ(pr));
    }
    if (v.type == "text" && v.rects.size() == 1 && !v.external) {  // as high as its text at least
        v.rects[0].setHeight(std::max(v.rects[0].height(), boxTextHeight(v.comment, font(), v.fontSize, v.rects[0].width())));
        v.bounds = v.rects[0];
    }
    if (v.page + 1 < doc_->pageCount())  // (the rest of text across two pages)
        for (auto& r : pos.value("nextPageRects", Json::array())) {
            if (!r.is_array() || r.size() != 4)
                continue;
            auto pr = doc_->pdfToPage(v.page + 1, pdf::Rect{r[0].get<float>(), r[1].get<float>(), r[2].get<float>(),
                                                             r[3].get<float>()});
            v.nextRects.push_back(toQ(pr));
            v.nextBounds = v.nextBounds.isNull() ? toQ(pr) : v.nextBounds.united(toQ(pr));
        }
    for (auto& path : pos.value("paths", Json::array())) {
        QPolygonF poly;
        for (size_t i = 0; i + 1 < path.size(); i += 2) {
            auto pt = doc_->pdfToPage(v.page, pdf::Point{path[i].get<float>(), path[i + 1].get<float>()});
            poly << QPointF(pt.x, pt.y);
        }
        if (!poly.isEmpty()) {
            v.paths.push_back(poly);
            auto br = poly.boundingRect().adjusted(-v.width, -v.width, v.width, v.width);
            v.bounds = v.bounds.isNull() ? br : v.bounds.united(br);
        }
    }
    if (v.type == "note" && !v.rects.empty())
        v.bounds = QRectF(v.rects[0].topLeft(), QSizeF(kNoteSize, kNoteSize));
    return v;
}

PdfView::AnnView* PdfView::findAnn(const QString& key)
{
    for (auto& a : anns_)
        if (a.key == key)
            return &a;
    return nullptr;
}

// How far from the middle of an area's line (pixels) it is still taken hold of; of a thick one, all of it
constexpr double kLineOutside = 6, kLineInside = 4;

double PdfView::halfLine(const AnnView& a) const { return areaLine(a.width, scale_) / 2; }
double PdfView::frameGap(const AnnView& a) const { return a.isArea() ? std::max(3.0, halfLine(a) + 1.5) : 3; }

const PdfView::AnnView* PdfView::annotationAt(int page, QPointF pt, bool words) const
{
    auto on = [&](const AnnView& a, const std::vector<QRectF>& rects) {
        return std::any_of(rects.begin(), rects.end(), [&](const QRectF& r) {
            if (a.type != "underline" || words)
                return r.contains(pt);
            const QRectF v(r.topLeft() * scale_, r.size() * scale_);
            return onUnderline(v, pt * scale_, a.width, std::clamp(v.height() * 0.15, 2.0, 4.0));
        });
    };
    // (the line of an underline is there on highlighted words as well, whichever was made first)
    auto before = [](const AnnView& a, const AnnView* found) { return !found || (a.type == "underline" && found->type == "highlight"); };
    // later annotations are drawn on top: search backwards; prefer point annotations
    const AnnView* found = nullptr;
    const AnnView* area = nullptr;  // one whose line is near: after what is right there
    double nearest = 0;
    for (auto it = anns_.rbegin(); it != anns_.rend(); ++it) {
        auto& a = *it;
        if (a.page == page - 1 && before(a, found) && on(a, a.nextRects))  // (the rest of text across two pages, on this page)
            found = &a;
        if (a.page != page)
            continue;
        if (a.isArea()) {
            const double half = halfLine(a);
            if (!onLine(a.bounds, pt, std::max(kLineOutside, half + 3) / scale_, std::max(kLineInside, half + 2) / scale_))
                continue;
            const double away = awayFromLine(a.bounds, pt);
            if (away * scale_ <= std::max(2.0, half))
                return &a;
            if (!area || away < nearest) {
                area = &a;
                nearest = away;
            }
        } else if (a.type == "note" || a.type == "text" || a.type == "image") {
            if (a.bounds.adjusted(-2, -2, 2, 2).contains(pt))
                return &a;
        } else if (a.type == "ink") {
            for (auto& path : a.paths)
                for (int i = 1; i < path.size(); ++i)
                    if (distanceToSegment(pt, path[i - 1], path[i]) < a.width + 3)
                        return &a;
        } else if (before(a, found) && on(a, a.rects)) {
            found = &a;
        }
    }
    return found ? found : area;
}

// worked out when the annotation is loaded: this is asked on every paint and mouse move
bool PdfView::hasCommentBadge(const AnnView& a) const { return a.badge; }

// In the viewport. Two about one line are under each other; one dragged takes its own along.
QRectF PdfView::commentBadge(const AnnView& a, const QRectF& bounds) const
{
    auto it = badges_.find(a.key);
    if (it == badges_.end()) {
        QRectF b = commentSignPlace(doc_.get(), a.page, a.bounds, a.rects, pageSizes_[a.page]);
        for (auto& other : anns_)
            if (auto o = badges_.find(other.key); o != badges_.end() && other.page == a.page && o->second.intersects(b))
                b.moveTop(o->second.bottom() + 1);
        it = badges_.emplace(a.key, b).first;
    }
    return toView(a.page, it->second.translated(bounds.topRight() - a.bounds.topRight()));
}

const PdfView::AnnView* PdfView::commentBadgeAt(QPointF viewPos) const
{
    auto [first, last] = visiblePages();
    for (auto it = anns_.rbegin(); it != anns_.rend(); ++it)
        if (it->page >= first && it->page <= last && hasCommentBadge(*it) &&
            commentBadge(*it, it->bounds).adjusted(-3, -3, 3, 3).contains(viewPos))
            return &*it;
    return nullptr;
}

QRectF PdfView::commentBadgeRect(const QString& key) const
{
    for (auto& a : anns_)
        if (a.key == key)
            return hasCommentBadge(a) ? commentBadge(a, a.bounds) : QRectF();
    return {};
}

void PdfView::selectAnnotation(const QString& key, bool scrollTo)
{
    selectedAnn_ = key;
    if (scrollTo)
        if (auto* a = findAnn(key)) {
            QRectF v = toView(a->page, a->bounds);
            if (!viewport()->rect().contains(v.toRect()))
                goToPage(a->page, a->bounds.top());
        }
    viewport()->update();
}

Json PdfView::positionFromRects(int page, const std::vector<QRectF>& rects) const
{
    Json arr = Json::array();
    for (auto& r : rects) {
        auto pr = doc_->pageToPdf(page, toP(r));
        arr.push_back({r3(pr.x0), r3(pr.y0), r3(pr.x1), r3(pr.y1)});
    }
    return Json{{"pageIndex", page}, {"rects", arr}};
}

Json PdfView::baseAnnotation(const QString& type, int page, int charOffset, double top) const
{
    return Json{{"key", newKey()},
                {"itemType", "annotation"},
                {"annotationType", ss(type)},
                {"annotationText", ""},
                {"annotationComment", ""},
                {"annotationColor", ss(color_)},
                {"annotationPageLabel", doc_->pageLabel(page)},
                {"annotationSortIndex", pdf::sortIndex(page, charOffset, (float)top)},
                {"tags", Json::array()}};
}

void PdfView::createFromSelection(const QString& type, const QString& color)
{
    if (!hasTextSelection() || !editable_)
        return;
    // text across two pages: one annotation, the rest on the next page (as Zotero has it,
    // nextPageRects); across more, one for each two
    std::vector<Json> made;
    auto spans = selectionSpans();
    auto rectsOf = [&](const SelSpan& span) {
        std::vector<QRectF> rects;
        for (auto& r : doc_->text(span.page).rectsOf(span.from, span.to))
            rects.push_back(toQ(r));
        return rects;
    };
    for (size_t i = 0; i < spans.size(); ++i) {
        auto& span = spans[i];
        auto rects = rectsOf(span);
        if (rects.empty())
            continue;
        double top = rects.front().top();
        for (auto& r : rects)
            top = std::min(top, r.top());
        auto data = baseAnnotation(type, span.page, span.from, top);
        data["annotationColor"] = ss(color);
        auto text = qs(doc_->text(span.page).textOf(span.from, span.to));
        auto position = positionFromRects(span.page, rects);
        if (i + 1 < spans.size() && spans[i + 1].page == span.page + 1) {
            auto& next = spans[++i];
            if (auto more = rectsOf(next); !more.empty()) {
                position["nextPageRects"] = positionFromRects(next.page, more)["rects"];
                text = joinedText(text, qs(doc_->text(next.page).textOf(next.from, next.to)));
            }
        }
        data["annotationText"] = ss(text);
        data["annotationPosition"] = position;
        if (schema::hasLine(data))
            schema::setLineWidth(&data, lineWidth_);
        made.push_back(data);
    }
    clearTextSelection();
    hidePopup();
    if (made.size() == 1)
        emit annotationCreated(made[0]);
    else if (made.size() > 1)
        emit annotationsCreated(made);
}

void PdfView::createInk()
{
    if (ink_.size() < 2 || dragPage_ < 0)
        return;
    std::vector<QPolygonF> strokes;
    if (inkMode_ == InkMode::Freehand) {
        strokes.push_back(ink_);
    } else {
        if (QLineF(ink_.first(), ink_.last()).length() < 2)
            return;
        strokes = inkShape(inkMode_, ink_.first(), ink_.last(), lineWidth_);
        if (strokes.empty())
            return;
    }
    Json paths = Json::array();
    QRectF bounds;
    for (auto& stroke : strokes) {
        Json path = Json::array();
        for (auto& pt : stroke) {
            auto pp = doc_->pageToPdf(dragPage_, pdf::Point{(float)pt.x(), (float)pt.y()});
            path.push_back(r3(pp.x));
            path.push_back(r3(pp.y));
        }
        paths.push_back(path);
        auto box = stroke.boundingRect();
        bounds = bounds.isNull() ? box : bounds.united(box);
    }
    // freehand strokes drawn in quick succession on the same page belong to one annotation
    if (inkMode_ == InkMode::Freehand)
        if (auto* last = findAnn(lastInkKey_);
            last && last->page == dragPage_ && lastInkTime_.isValid() && lastInkTime_.elapsed() < 2500 &&
            last->color == QColor(color_) && last->width == lineWidth_) {
            Json data = last->data;
            data["annotationPosition"]["paths"].push_back(paths[0]);
            lastInkTime_.restart();
            emit annotationChanged(data, Json(last->data));
            return;
        }
    auto data = baseAnnotation("ink", dragPage_, 0, bounds.top());
    data["annotationPosition"] = Json{{"pageIndex", dragPage_}, {"paths", paths}};
    schema::setLineWidth(&data, lineWidth_);
    lastInkKey_ = inkMode_ == InkMode::Freehand ? qs(jstr(data, "key")) : QString();
    lastInkTime_.restart();
    emit annotationCreated(data);
}

void PdfView::eraseAt(int page, QPointF pt)
{
    double radius = 6;
    for (auto& a : anns_) {
        if (a.page != page || a.type != "ink" || a.external)
            continue;
        auto& paths = erasedPaths_.count(a.key) ? erasedPaths_[a.key] : (erasedPaths_[a.key] = a.paths);
        std::vector<QPolygonF> kept;
        bool changed = false;
        for (auto& path : paths) {
            QPolygonF cur;
            for (auto& p : path) {
                if (std::hypot(p.x() - pt.x(), p.y() - pt.y()) < radius + a.width) {
                    changed = true;
                    if (cur.size() > 1)
                        kept.push_back(cur);
                    cur.clear();
                } else {
                    cur << p;
                }
            }
            if (cur.size() > 1)
                kept.push_back(cur);
        }
        if (changed) {
            paths = kept;
            erased_.insert(a.key);
        } else if (!erased_.count(a.key)) {
            erasedPaths_.erase(a.key);
        }
    }
    viewport()->update();
}

bool PdfView::resizable(const AnnView& a) const
{
    return (a.type == "image" || a.type == "text") && !a.external && editable_;
}

// Which edges of a box the pointer would drag (a corner is two edges); 0 when it is
// inside the box, away from it, or where an area's line moves it.
int PdfView::edgesAt(const AnnView& a, QPointF pos) const
{
    if (!resizable(a))
        return 0;
    const double t = frameGap(a) + 3;  // px around the line
    QRectF v = toView(a.page, a.bounds);
    if (!v.adjusted(-t, -t, t, t).contains(pos))
        return 0;
    if (a.isArea() && !onLine(v, pos, 2 * t, std::max(kLineInside, halfLine(a) + 2)))  // (outside: as above, also at a corner)
        return 0;
    double dl = std::abs(pos.x() - v.left()), dr = std::abs(pos.x() - v.right());
    double dt = std::abs(pos.y() - v.top()), db = std::abs(pos.y() - v.bottom());
    int edges = 0;
    if (std::min(dl, dr) <= t)
        edges |= dl <= dr ? EdgeLeft : EdgeRight;
    if (std::min(dt, db) <= t)
        edges |= dt <= db ? EdgeTop : EdgeBottom;
    // by its line an area is moved as well: between the corners it is sized at the handle in the middle
    const bool across = edges & (EdgeTop | EdgeBottom), down = edges & (EdgeLeft | EdgeRight);
    if (a.isArea() && across != down) {
        const double way = across ? std::abs(pos.x() - v.center().x()) : std::abs(pos.y() - v.center().y());
        if (way > std::min(8.0, (across ? v.width() : v.height()) / 8))
            return 0;
    }
    return edges;
}

bool PdfView::holds(const AnnView& a, QPointF pos) const
{
    QRectF v = toView(a.page, a.bounds);
    return a.isArea() ? onLine(v, pos, std::max(kLineOutside, halfLine(a) + 3), std::max(kLineInside, halfLine(a) + 2)) : v.contains(pos);
}

// The box whose edge is under the pointer: the selected annotation's first, then area
// annotations (whose frame is visible) from the top.
const PdfView::AnnView* PdfView::edgeAt(int page, QPointF pos, int* edges) const
{
    if (auto* a = const_cast<PdfView*>(this)->findAnn(selectedAnn_); a && a->page == page)
        if ((*edges = edgesAt(*a, pos)))
            return a;
    for (auto it = anns_.rbegin(); it != anns_.rend(); ++it)
        if (it->page == page && it->type == "image")
            if ((*edges = edgesAt(*it, pos)))
                return &*it;
    *edges = 0;
    return nullptr;
}

// Where an annotation can be put: on its page, and beside it only where it is already.
QRectF PdfView::roomFor(const AnnView& a) const
{
    return QRectF(QPointF(), pageRects_[a.page].size() / scale_).united(a.bounds);
}

// A new box moved so that all of it is on the page.
QRectF PdfView::onPaper(int page, QRectF r) const
{
    QSizeF paper = pageRects_[page].size() / scale_;
    r.moveLeft(std::max(0.0, std::min(r.left(), paper.width() - r.width())));
    r.moveTop(std::max(0.0, std::min(r.top(), paper.height() - r.height())));
    return r;
}

QPointF PdfView::moveBy(const AnnView& a) const
{
    QPointF d = dragNow_ - dragStart_;
    QRectF room = roomFor(a);
    return {std::clamp(d.x(), room.left() - a.bounds.left(), room.right() - a.bounds.right()),
            std::clamp(d.y(), room.top() - a.bounds.top(), room.bottom() - a.bounds.bottom())};
}

// The page that the pointer is on; beside the pages, or over another one, that of an annotation
// which reaches there (the selected one first), so that it can be taken hold of there too.
int PdfView::pageUnder(QPointF pos) const
{
    int page = pageAt(pos + scrollOffset(), false);
    if (tool_ != ReaderTool::Select)
        return page;
    if (auto* a = const_cast<PdfView*>(this)->findAnn(selectedAnn_))
        if (edgesAt(*a, pos) || (page < 0 && holds(*a, pos)))
            return a->page;
    if (page < 0)
        for (auto it = anns_.rbegin(); it != anns_.rend(); ++it)
            if ((it->type == "text" || it->type == "image" || it->type == "note") && holds(*it, pos))
                return it->page;
    return page;
}

// How many times as large a box becomes that keeps its proportions, by the edge or corner dragged (of a
// corner's two edges, the farther), within its room.
static double grownBy(const QRectF& box, const QRectF& room, int edges, QPointF d)
{
    const bool left = edges & 1, top = edges & 2, across = edges & (1 | 4), down = edges & (2 | 8);  // (see Edge)
    double byWidth = 1 + (left ? -d.x() : d.x()) / box.width(), byHeight = 1 + (top ? -d.y() : d.y()) / box.height();
    double by = across && down ? std::max(byWidth, byHeight) : across ? byWidth : byHeight;
    return std::min({by, (left ? box.right() - room.left() : room.right() - box.left()) / box.width(),
                     (top ? box.bottom() - room.top() : room.bottom() - box.top()) / box.height()});
}

double PdfView::resizedTextSize(const AnnView& a) const
{
    const bool corner = (resizeEdges_ & (EdgeLeft | EdgeRight)) && (resizeEdges_ & (EdgeTop | EdgeBottom));
    if (a.type != "text" || !corner || a.fontSize <= 0 || a.bounds.isEmpty())
        return a.fontSize;
    double by = grownBy(a.bounds, roomFor(a), resizeEdges_, dragNow_ - dragStart_);
    double size = std::floor(a.fontSize * by * 2 + (by < 1 ? 0.5 : 0)) / 2;  // (half points; no larger than there is room)
    size = by < 1 ? std::min(size, a.fontSize) : std::max(size, a.fontSize);
    return std::clamp(size, std::min(kLeastTextSize, a.fontSize), std::max(kMostTextSize, a.fontSize));
}

QRectF PdfView::resizedBounds(const AnnView& a) const
{
    QRectF r = a.bounds, room = roomFor(a);
    QPointF d = dragNow_ - dragStart_;
    // the dragged edges move; they never cross the opposite ones
    double minW = a.type == "text" ? 20 : 4, minH = a.type == "text" ? 10 : 4;
    if (resizeEdges_ & EdgeLeft)
        r.setLeft(std::min(std::max(r.left() + d.x(), room.left()), r.right() - minW));
    if (resizeEdges_ & EdgeRight)
        r.setRight(std::max(std::min(r.right() + d.x(), room.right()), r.left() + minW));
    if (resizeEdges_ & EdgeTop)
        r.setTop(std::min(std::max(r.top() + d.y(), room.top()), r.bottom() - minH));
    if (resizeEdges_ & EdgeBottom)
        r.setBottom(std::max(std::min(r.bottom() + d.y(), room.bottom()), r.top() + minH));
    const bool corner = (resizeEdges_ & (EdgeLeft | EdgeRight)) && (resizeEdges_ & (EdgeTop | EdgeBottom));
    const double textSize = resizedTextSize(a);
    double by = 0;
    if (a.picture && !a.bounds.isEmpty())  // a picture keeps its proportions
        by = std::max(grownBy(a.bounds, room, resizeEdges_, d), 8 / std::min(a.bounds.width(), a.bounds.height()));
    else if (a.type == "text" && corner && a.fontSize > 0 && !a.bounds.isEmpty())  // and so does text, by a corner
        by = textSize / a.fontSize;
    if (by > 0) {
        QSizeF size = a.bounds.size() * by;
        r = QRectF(resizeEdges_ & EdgeLeft ? a.bounds.right() - size.width() : a.bounds.left(),
                   resizeEdges_ & EdgeTop ? a.bounds.bottom() - size.height() : a.bounds.top(), size.width(), size.height());
    }
    if (a.type == "text") {  // narrower, it grows as its text needs
        if (double h = boxTextHeight(a.comment, font(), textSize, r.width()); h > r.height())
            resizeEdges_ & EdgeTop ? r.setTop(r.bottom() - h) : r.setBottom(r.top() + h);
        if (r.bottom() > room.bottom())
            r.moveBottom(room.bottom());
        if (r.top() < room.top())
            r.moveTop(room.top());
    }
    return r;
}

static Qt::CursorShape resizeCursor(int edges)
{
    bool h = edges & (1 | 4), v = edges & (2 | 8);
    if (h && v)
        return ((edges & 1) != 0) == ((edges & 2) != 0) ? Qt::SizeFDiagCursor : Qt::SizeBDiagCursor;
    return h ? Qt::SizeHorCursor : Qt::SizeVerCursor;
}

Json PdfView::movedData(const AnnView& a, QPointF delta, const QRectF& resized, double textSize) const
{
    Json data = a.data;
    auto& pos = data["annotationPosition"];
    if (a.type == "ink") {
        Json paths = Json::array();
        for (auto& path : a.paths) {
            Json arr = Json::array();
            for (auto& pt : path) {
                auto pp = doc_->pageToPdf(a.page, pdf::Point{float(pt.x() + delta.x()), float(pt.y() + delta.y())});
                arr.push_back(r3(pp.x));
                arr.push_back(r3(pp.y));
            }
            paths.push_back(arr);
        }
        pos["paths"] = paths;
    } else {
        QRectF r = a.type == "note" ? a.bounds : (a.rects.empty() ? a.bounds : a.rects[0]);
        r = resized.isValid() ? resized : r.translated(delta);
        auto rects = positionFromRects(a.page, {r})["rects"];
        pos["rects"] = rects;
        if (textSize > 0)
            pos["fontSize"] = textSize;
    }
    double top = resized.isValid() ? resized.top() : a.bounds.top() + delta.y();
    data["annotationSortIndex"] = pdf::sortIndex(a.page, 0, (float)top);
    return data;
}

// Saves a move or resize that has just ended (drag_ is already reset).
void PdfView::commitMoved(Drag drag)
{
    auto* a = findAnn(selectedAnn_);
    if (!a)
        return;
    if (drag == Drag::Resizing) {
        QRectF r = resizedBounds(*a);
        QRectF b = a->bounds;
        if (std::max({std::abs(r.left() - b.left()), std::abs(r.top() - b.top()), std::abs(r.right() - b.right()),
                      std::abs(r.bottom() - b.bottom())}) >= 0.5)
            emit annotationChanged(movedData(*a, {}, r, a->type == "text" ? resizedTextSize(*a) : 0), Json(a->data));
        return;
    }
    QPointF delta = moveBy(*a);
    if (std::hypot(delta.x(), delta.y()) >= 0.5)
        emit annotationChanged(movedData(*a, delta), Json(a->data));
}

// --- pictures put on a page ---------------------------------------------------------------------

const PdfView::ShownPicture& PdfView::pictureOf(const AnnView& a)
{
    auto it = pictures_.find(a.key);
    if (it == pictures_.end())
        it = pictures_.emplace(a.key, ShownPicture{pictureProvider ? pictureProvider(a.data) : QImage(), {}}).first;
    return it->second;
}

void PdfView::paintPicture(QPainter& p, const AnnView& a, const QRectF& onView, bool changing)
{
    auto& picture = const_cast<ShownPicture&>(pictureOf(a));
    if (picture.image.isNull()) {  // its file is not on this computer
        QColor ink(128, 128, 128);
        p.setPen(QPen(ink, 1, Qt::DashLine));
        p.setBrush(QColor(128, 128, 128, 40));
        p.drawRect(onView);
        QFont f = font();
        p.setFont(f);
        p.setPen(ink);
        p.drawText(onView.adjusted(4, 4, -4, -4), Qt::AlignCenter | Qt::TextWordWrap, tr("Picture not downloaded"));
        return;
    }
    // whole, in the middle (a box of other proportions, given to it by another program)
    QSizeF size = QSizeF(picture.image.size()).scaled(onView.size(), Qt::KeepAspectRatio);
    QRectF r(onView.center() - QPointF(size.width() / 2, size.height() / 2), size);
    double dpr = devicePixelRatioF();
    QSize pixels = (size * dpr).toSize().expandedTo({1, 1});
    if (!changing && pixels.width() < picture.image.width() && pixels.height() < picture.image.height()) {
        // much smaller than it is, drawn straight it was jagged: scaled once for this size,
        // and drawn on whole pixels
        if (picture.scaled.size() != pixels)
            picture.scaled = picture.image.scaled(pixels, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
        r = QRectF(QPointF(std::round(r.x() * dpr) / dpr, std::round(r.y() * dpr) / dpr), QSizeF(pixels) / dpr);
        p.drawImage(r, picture.scaled);
        return;
    }
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    p.drawImage(r, picture.image);
}

void PdfView::showPictureMenu(int page, QPointF pt)
{
    auto* menu = new QMenu(this);
    menu->setObjectName("pictureMenu");
    menu->setAttribute(Qt::WA_DeleteOnClose);
    auto picture = std::make_shared<PictureFile>(pictureFromMime(QApplication::clipboard()->mimeData()));
    auto keys = "\t" + QKeySequence(QKeySequence::Paste).toString(QKeySequence::NativeText);
    auto* paste = menu->addAction(icon("copy"),
                                  (picture->isNull() ? tr("Paste Picture (none on the clipboard)")
                                                     : tr("Paste Picture (%1 × %2)")
                                                           .arg(picture->size.width())
                                                           .arg(picture->size.height())) +
                                      keys,
                                  this, [this, picture, page, pt] { placePicture(*picture, page, pt, false); });
    paste->setObjectName("pastePicture");
    paste->setEnabled(!picture->isNull());
    auto* file = menu->addAction(icon("open"), tr("Picture from File…"), this, [this, page, pt] {
        auto& config = AppContext::get().config();
        auto folder = qs(config.get("/reader/pictureFolder", "").get<std::string>());
        auto path = QFileDialog::getOpenFileName(this, tr("Picture from File"), folder, pictureFileFilter());
        if (path.isEmpty())
            return;
        config.set("/reader/pictureFolder", ss(QFileInfo(path).absolutePath()));
        QString error;
        auto picture = pictureFromFile(path, &error);
        if (picture.isNull())
            QMessageBox::warning(this, tr("Picture from File"),
                                 asPlainText(tr("%1 cannot be put on the page: %2").arg(QFileInfo(path).fileName(), error)));
        else
            placePicture(picture, page, pt, false);
    });
    file->setObjectName("pictureFromFile");
    menu->setActiveAction(paste->isEnabled() ? paste : file);  // (Enter takes it)
    menu->popup(viewport()->mapToGlobal(toView(page, pt).toPoint()));
}

// At the mouse, or in the middle of what is shown when the mouse is elsewhere.
void PdfView::pastePicture()
{
    auto picture = pictureFromMime(QApplication::clipboard()->mimeData());
    if (picture.isNull()) {
        QToolTip::showText(QCursor::pos(), tr("There is no picture on the clipboard"), viewport());
        return;
    }
    QPointF at = mousePos_;
    int page = viewport()->rect().contains(at.toPoint()) && at.x() >= 0 ? pageAt(at + scrollOffset(), false) : -1;
    if (page < 0) {
        at = QRectF(viewport()->rect()).center();
        page = pageAt(at + scrollOffset(), true);
    }
    if (page >= 0)
        placePicture(picture, page, toPage(page, at + scrollOffset()), true);
}

void PdfView::placePicture(const PictureFile& picture, int page, QPointF pt, bool middle)
{
    if (!doc_ || !editable_ || picture.isNull() || page < 0 || page >= pageCount())
        return;
    // its own size (at 96 pixels an inch), at most half the page across and down
    QSizeF paper = pageSizes_[page];
    QSizeF size = QSizeF(picture.size) * (72.0 / 96.0);
    if (size.width() > paper.width() / 2 || size.height() > paper.height() / 2)
        size.scale(paper / 2, Qt::KeepAspectRatio);
    if (double least = std::min(size.width(), size.height()); least < 8 && least > 0)
        size *= 8 / least;
    QRectF r(middle ? pt - QPointF(size.width() / 2, size.height() / 2) : pt, size);
    r.moveLeft(std::max(0.0, std::min(r.left(), paper.width() - r.width())));  // on the page
    r.moveTop(std::max(0.0, std::min(r.top(), paper.height() - r.height())));
    int offset = doc_->text(page).hitTest({(float)r.left(), (float)r.top()}, true);
    auto data = baseAnnotation("image", page, std::max(0, offset), r.top());
    data["annotationPosition"] = positionFromRects(page, {r});
    auto key = jqs(data, "key");
    emit pictureCreated(data, picture);
    // it can be moved and resized at once
    emit toolChangeRequested(ReaderTool::Select);
    if (findAnn(key)) {
        selectedAnn_ = key;
        emit annotationSelected(key);
    }
    viewport()->update();
}

void PdfView::deleteSelectedAnnotation()
{
    auto* a = findAnn(selectedAnn_);
    if (!a || a->external || !editable_)
        return;
    auto key = selectedAnn_;
    selectedAnn_.clear();
    emit annotationDeleted(key);
}

void PdfView::setAnnotationColor(const QString& key, const QString& color)
{
    auto* a = findAnn(key);
    if (!a || a->external || !editable_)
        return;
    Json data = a->data;
    data["annotationColor"] = ss(color);
    emit annotationChanged(data, Json(a->data));
}

void PdfView::setAnnotationLineWidth(const QString& key, double width)
{
    auto* a = findAnn(key);
    if (!a || !schema::hasLine(a->data) || a->external || !editable_ || width == a->width)
        return;
    Json data = a->data;
    schema::setLineWidth(&data, width);
    emit annotationChanged(data, Json(a->data));
}

void PdfView::setTextSize(const QString& key, double size)
{
    auto* a = findAnn(key);
    if (!a || a->type != "text" || a->external || !editable_ || size == a->fontSize)
        return;
    auto box = boxForTextSize(a->comment, font(), a->bounds, a->fontSize, size, roomFor(*a));
    emit annotationChanged(movedData(*a, {}, box, size), Json(a->data));
}

double PdfView::newTextSize(int page) const
{
    std::vector<Json> boxes;
    for (auto& a : anns_)
        if (a.type == "text")
            boxes.push_back(a.data);
    return doc_->newTextSize(page, boxes);
}

QString PdfView::commentKeyAt(QPointF viewPos) const
{
    if (pageRects_.empty() || !viewport()->rect().contains(viewPos.toPoint()))
        return {};
    const AnnView* a = commentBadgeAt(viewPos);
    if (!a) {
        QPointF content = viewPos + scrollOffset();
        int page = pageAt(content, false);
        if (page >= 0)
            a = annotationAt(page, toPage(page, content), true);
    }
    // a text box shows its text on the page already
    return a && !a->comment.isEmpty() && a->type != "text" ? a->key : QString();
}

void PdfView::showComment(const QString& key, bool edit)
{
    auto* a = findAnn(key);
    if (!a || a->type == "text")
        return;
    if (a->external || !editable_)
        edit = false;
    if (!edit && a->comment.isEmpty())
        return;
    if (bubble_->isVisible() && bubble_->key() != key)
        bubble_->finish(true);
    QRectF anchor = toView(a->page, a->bounds);
    hoverTimer_.stop();
    unhoverTimer_.stop();
    if (edit)
        bubble_->edit(key, a->comment, anchor);
    else
        bubble_->preview(key, a->comment, anchor);
}

void PdfView::finishComment() { bubble_->finish(true); }

void PdfView::placeComment()
{
    if (!bubble_->isVisible())
        return;
    auto* a = findAnn(bubble_->key());
    if (!a) {
        bubble_->finish(false);  // deleted meanwhile
        return;
    }
    QRectF anchor = toView(a->page, a->bounds);
    if (!bubble_->isEditing() && !anchor.intersects(viewport()->rect()))
        bubble_->finish(false);
    else
        bubble_->place(anchor);
}

void PdfView::editTextAnnotation(const QString& key)
{
    auto* a = findAnn(key);
    if (!a || a->type != "text" || a->external || !editable_)
        return;
    closeTextEditor(true);
    editingKey_ = key;
    textEditor_ = new TextBoxEdit(viewport());
    textEditor_->setPlainText(a->comment);
    QFont f = font();
    f.setPixelSize(std::max(6, int(a->fontSize * scale_)));
    textEditor_->setFont(f);
    textEditor_->setFrameShape(QFrame::Box);
    textEditor_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    textEditor_->setStyleSheet(QString("QPlainTextEdit { color: %1; background: rgba(255,255,255,200); border: 1px "
                                       "dashed %1; }")
                                   .arg(a->color.name()));
    textEditor_->document()->setDocumentMargin(0);
    textEditor_->setGeometry(toView(a->page, a->rects.empty() ? a->bounds : a->rects[0]).toRect());
    textEditor_->show();
    textEditor_->setFocus();
    textEditor_->installEventFilter(this);
    connect(textEditor_, &QPlainTextEdit::textChanged, this, [this] {
        // grow the box while typing
        auto* a = findAnn(editingKey_);
        if (!a || !textEditor_)
            return;
        int needed = int(textEditor_->document()->size().height() * QFontMetrics(textEditor_->font()).lineSpacing()) + 6;
        if (needed > textEditor_->height())
            textEditor_->resize(textEditor_->width(), needed);
    });
    viewport()->update();
}

void PdfView::closeTextEditor(bool commit)
{
    if (!textEditor_)
        return;
    auto* editor = textEditor_;
    textEditor_ = nullptr;
    auto key = editingKey_;
    editingKey_.clear();
    QString text = editor->toPlainText();
    QSize size = editor->size();
    editor->deleteLater();
    if (!commit)
        return;
    auto* a = findAnn(key);
    if (!a)
        return;
    if (text.trimmed().isEmpty() && a->comment.isEmpty()) {
        emit annotationDeleted(key);
        return;
    }
    Json data = a->data;
    data["annotationComment"] = ss(text);
    // keep the box tall enough for the text
    QRectF r = a->rects.empty() ? a->bounds : a->rects[0];
    double h = size.height() / scale_;
    if (text.contains('$')) {  // (formulas may stand taller than their source)
        QFont f = font();
        f.setPixelSize(std::max(4, int(a->fontSize * scale_)));
        h = std::max(h, drawMathText(nullptr, toView(a->page, r), text, f, a->color, devicePixelRatioF()) / scale_);
    }
    if (h > r.height() + 1) {
        r.setHeight(h);
        data["annotationPosition"]["rects"] = positionFromRects(a->page, {r})["rects"];
    }
    if (text != a->comment || h > (a->rects.empty() ? 0 : a->rects[0].height()) + 1)
        emit annotationChanged(data, Json(a->data));
    viewport()->update();
}

// --- selection --------------------------------------------------------------------------------

std::vector<PdfView::SelSpan> PdfView::selectionSpans() const
{
    if (!hasTextSelection())
        return {};
    auto first = std::make_pair(selAnchorPage_, selAnchor_), last = std::make_pair(selFocusPage_, selFocus_);
    if (last < first)
        std::swap(first, last);
    std::vector<SelSpan> spans;
    for (int page = first.first; page <= last.first; ++page) {
        int count = (int)doc_->text(page).chars.size();
        int from = page == first.first ? first.second : 0, to = page == last.first ? last.second : count - 1;
        if (count > 0 && from <= to)
            spans.push_back({page, from, to});
    }
    return spans;
}

QString PdfView::joinedText(QString before, const QString& after)
{
    if (before.endsWith('-') && !after.isEmpty() && after[0].isLower())
        before.chop(1);  // (a word broken at the foot of the page)
    else if (!before.isEmpty() && !after.isEmpty())
        before += ' ';
    return before + after;
}

QString PdfView::selectedText() const
{
    QString out;
    for (auto& span : selectionSpans())
        out = joinedText(out, qs(doc_->text(span.page).textOf(span.from, span.to)));
    return out;
}

PdfQuote PdfView::selectedQuote() const
{
    PdfQuote quote;
    auto spans = selectionSpans();
    if (spans.empty())
        return quote;
    quote.text = selectedText();
    quote.page = spans[0].page;  // (where it begins)
    for (auto& r : doc_->text(spans[0].page).rectsOf(spans[0].from, spans[0].to))
        quote.place = quote.place.isNull() ? toQ(r) : quote.place.united(toQ(r));
    return quote;
}

void PdfView::showPlace(int page, const QRectF& place)
{
    if (page < 0 || page >= pageCount())
        return;
    remember();  // (Ctrl+Left: back to where it was)
    goToPage(page, place.isNull() ? -1 : place.top());
    if (place.isNull())
        return;
    placePage_ = page;
    place_ = place;
    placeFade_->stop();
    placeFade_->start();
}

// --- reading aloud ------------------------------------------------------------------------------

void PdfView::readAloudFromHere()
{
    if (pageRects_.empty())
        return;
    followsReadAloud_ = true;
    looksAround_.invalidate();
    if (hasTextSelection()) {
        const auto first = selectionSpans().front();
        clearTextSelection();
        hidePopup();
        viewport()->update();
        readAloud_->start(first.page, first.from);
        return;
    }
    const int page = currentPage();
    const QRectF seen = QRectF(viewport()->rect()).translated(scrollOffset());
    readAloud_->startIn(page, QRectF(toPage(page, seen.topLeft()), toPage(page, seen.bottomRight())));
}

void PdfView::paintReadAloud(QPainter& p, int page)
{
    if (!readAloud_->isOn())
        return;
    const auto c = ReadAloud::colors(darkPages_);
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    p.setBrush(c.sentence);
    QPainterPath all;  // (boxes that touch are not twice as dark there)
    all.setFillRule(Qt::WindingFill);
    for (auto& place : readAloud_->sentence())
        if (place.page == page)
            all.addRoundedRect(toView(page, place.box.adjusted(-1.5, 0, 1.5, 0)), 3, 3);
    p.drawPath(all);
    p.setBrush(c.word);
    p.setPen(QPen(c.edge, 1.2));
    for (auto& place : readAloud_->word())
        if (place.page == page)
            p.drawRoundedRect(toView(page, place.box.adjusted(-1.2, -0.8, 1.2, 0.8)), 3, 3);
    p.restore();
}

bool PdfView::readAloudInSight(bool well) const
{
    const auto word = readAloud_->word();
    if (word.empty())
        return true;
    const QRectF at = toView(word[0].page, word[0].box);
    QRectF room(viewport()->rect());
    if (well) {
        const double edge = std::min(24.0, room.height() * 0.05);
        room.adjust(4, edge, -4, -std::max(edge, room.bottom() - readAloudBar_->y() + 4.0));
        return at.top() >= room.top() && at.bottom() <= room.bottom() && (at.width() > room.width() || (at.left() >= room.left() && at.right() <= room.right()));
    }
    return at.intersects(room);
}

void PdfView::moveForReadAloud(QPointF to)
{
    movedForReadAloud_ = true;
    horizontalScrollBar()->setValue(int(std::lround(to.x())));
    verticalScrollBar()->setValue(int(std::lround(to.y())));
    movedForReadAloud_ = false;
}

void PdfView::glideForReadAloud()
{
    const double t = std::min(0.05, double(readAloudStep_.nsecsElapsed()) / 1e9), pull = 10, left = std::exp(-pull * t);
    readAloudStep_.restart();
    const QPointF off = readAloudAt_ - readAloudTo_, d = (readAloudSpeed_ + pull * off) * t;
    readAloudSpeed_ = (readAloudSpeed_ - pull * d) * left;
    readAloudAt_ = readAloudTo_ + (off + d) * left;
    moveForReadAloud(readAloudAt_);
    if (off.manhattanLength() < 0.4 && readAloudSpeed_.manhattanLength() < 4)
        readAloudGlide_.stop();
}

// Where the column of text the word is in is higher or wider than there is room for, the word stays in the
// middle that way, and the page glides under it; a column that fits is only brought into sight. (Half a
// page in a paper of two columns, else the whole page's text.)
void PdfView::followReadAloud()
{
    const auto word = readAloud_->word();
    // (moved by hand: a while to look at something, as long as the word is in sight all the same)
    if (!followsReadAloud_ || word.empty() || (looksAround_.isValid() && looksAround_.elapsed() < 2500 && readAloudInSight(true)))
        return;
    const QRectF at = toView(word[0].page, word[0].box);
    const auto column = readAloud_->column();
    const QRectF all = column.page == word[0].page ? toView(column.page, column.box) : at;
    const double width = viewport()->width() - 8, foot = std::min(viewport()->height(), readAloudBar_->y()), height = foot - 24;
    const QPointF from = scrollOffset();
    QPointF to = readAloudGlide_.isActive() ? readAloudTo_ : from;
    if (all.width() > width)
        to.setX(from.x() + at.center().x() - viewport()->width() / 2.0);
    else if (at.left() < 4 || at.right() > 4 + width)
        to.setX(from.x() + all.center().x() - viewport()->width() / 2.0);
    if (all.height() > height)
        to.setY(from.y() + at.center().y() - foot / 2);
    else if (at.top() < 12 || at.bottom() > 12 + height)
        to.setY(from.y() + all.center().y() - foot / 2);
    to.setX(std::clamp(to.x(), 0.0, double(horizontalScrollBar()->maximum())));
    to.setY(std::clamp(to.y(), 0.0, double(verticalScrollBar()->maximum())));
    readAloudTo_ = to;
    if (!isVisible() || std::abs(to.y() - from.y()) > 3 * viewport()->height()) {
        readAloudGlide_.stop();
        moveForReadAloud(to);
    } else if (!readAloudGlide_.isActive() && to.toPoint() != from.toPoint()) {
        readAloudAt_ = from;
        readAloudSpeed_ = {};
        readAloudStep_.start();
        readAloudGlide_.start();
    }
}

void PdfView::placeReadAloudBar()
{
    readAloudBar_->adjustSize();
    readAloudBar_->move((viewport()->width() - readAloudBar_->width()) / 2, std::max(4, viewport()->height() - readAloudBar_->height() - 14));
    readAloudBar_->raise();
}

PdfView::Place PdfView::place() const
{
    if (pageRects_.empty())
        return {};
    auto corner = scrollOffset();
    int page = pageAt(corner, true);
    return {page, toPage(page, corner)};
}

void PdfView::goTo(const Place& place)
{
    if (place.page < 0 || place.page >= (int)pageRects_.size())
        return;
    QPointF corner = pageRects_[place.page].topLeft() + place.at * scale_;  // (at this zoom)
    horizontalScrollBar()->setValue(int(std::lround(corner.x())));
    verticalScrollBar()->setValue(int(std::lround(corner.y())));
}

void PdfView::remember()
{
    if (pageRects_.empty())
        return;
    back_.push_back(place());
    if (back_.size() > 200)
        back_.erase(back_.begin());
    forward_.clear();  // (a new way from here: what was forward of it is gone)
}

void PdfView::followLink(int page, double y)
{
    remember();
    goToPage(page, std::isfinite(y) ? y : -1);
}

void PdfView::goBack()
{
    if (back_.empty())
        return;
    forward_.push_back(place());
    auto to = back_.back();
    back_.pop_back();
    goTo(to);
}

void PdfView::goForward()
{
    if (forward_.empty())
        return;
    back_.push_back(place());
    auto to = forward_.back();
    forward_.pop_back();
    goTo(to);
}

QWidget* PdfView::linkPreview() const { return linkPreview_; }

std::pair<int, int> PdfView::pageLinkAt(QPointF pos)
{
    if (pageRects_.empty() || tool_ != ReaderTool::Select || pos.x() < 0)
        return {-1, -1};
    QPointF content = pos + scrollOffset();
    int page = pageAt(content, false);
    if (page < 0)
        return {-1, -1};
    QPointF pt = toPage(page, content);
    if (!links_.count(page))
        links_[page] = doc_->links(page);
    auto& links = links_[page];
    for (int i = 0; i < (int)links.size(); ++i)
        if (toQ(links[i].rect).contains(pt))
            return {page, i};
    return {-1, -1};
}

// The link the pointer is on is lit: all of its letters, and its other lines (each is a link of its
// own to the same place, close to it).
void PdfView::lightLink(int page, int index)
{
    if (page == litPage_ && index == litIndex_)
        return;
    const int before = std::exchange(litPage_, page);
    litIndex_ = index;
    lit_.clear();
    if (page >= 0) {
        auto& links = links_[page];
        auto letters = [&](const pdf::Link& l) { return toQ(doc_->linkLetters(page, l.rect)); };
        auto same = [&](const pdf::Link& a, const pdf::Link& b) {
            return a.uri == b.uri && a.page == b.page && (a.page < 0 || !(std::abs(a.y - b.y) > 0.5));
        };
        std::vector<bool> taken(links.size(), false);
        lit_.push_back(letters(links[index]));
        taken[index] = true;
        for (size_t k = 0; k < lit_.size(); ++k)
            for (size_t i = 0; i < links.size(); ++i) {
                if (taken[i] || !same(links[i], links[index]))
                    continue;
                QRectF r = letters(links[i]);
                double line = std::min(std::min(r.width(), r.height()), std::min(lit_[k].width(), lit_[k].height()));
                double between = std::max(r.top(), lit_[k].top()) - std::min(r.bottom(), lit_[k].bottom());
                if (between < 0.9 * line && between > -1.5 * line) {
                    lit_.push_back(r);
                    taken[i] = true;
                }
            }
    }
    for (int p : {before, page})
        if (p >= 0 && p < pageCount())
            viewport()->update(pageRects_[p].translated(-scrollOffset()).toAlignedRect());
}

void PdfView::paintHoveredLink(QPainter& p, int page)
{
    if (page != litPage_ || lit_.empty())
        return;
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(Qt::NoPen);
    QColor c = darkPages_ ? QColor(130, 180, 255) : QColor(38, 101, 171);
    c.setAlphaF(darkPages_ ? 0.26f : 0.17f);
    p.setBrush(c);
    QPainterPath all;
    all.setFillRule(Qt::WindingFill);  // (lines that touch are not twice as strong)
    for (auto& r : lit_)
        all.addRoundedRect(toView(page, r).adjusted(-2.5, -1.5, 2.5, 1.5), 3, 3);
    p.drawPath(all);
    p.restore();
}

void PdfView::hoverLink(int page, int index)
{
    if (page == previewPage_ && index == previewIndex_) {
        previewLeaveTimer_.stop();  // (back on it)
        return;
    }
    if (page < 0 && linkPreview_->isVisible()) {  // off the link: a moment to get into the preview
        previewLeaveTimer_.start();
        return;
    }
    hideLinkPreview();
    previewPage_ = page;
    previewIndex_ = index;
    if (page >= 0)
        linkPreviewTimer_.start();
}

void PdfView::hideLinkPreview()
{
    linkPreviewTimer_.stop();
    previewLeaveTimer_.stop();
    linkPreview_->hide();
    previewPage_ = previewIndex_ = -1;
}

QRectF PdfView::linkPreviewArea() const { return linkPreview_->area(); }

QImage PdfView::drawnPart(int page, const QRectF& area, double scale)
{
    double dpr = devicePixelRatioF();
    QImage image;
    try {
        auto img = doc_->renderClip(page, float(scale * dpr), toP(area), false, look().changesPage() && adaptColors_);
        image = QImage(img.pixels.data(), img.width, img.height, img.stride, QImage::Format_RGB888).copy();
    } catch (const std::exception&) {
        image = QImage(QSize(1, 1), QImage::Format_RGB888);
        image.fill(Qt::white);
    }
    if (look().changesPage()) {  // as the page is drawn
        showPage(image, look(), photos_.of(*doc_, page), doc_->imageRects(page), scale * dpr, doc_->pageSize(page),
                 {float(area.left()), float(area.top())});
    }
    return image;
}

void PdfView::showLinkPreview()
{
    if (previewPage_ < 0 || !links_.count(previewPage_) || previewIndex_ >= (int)links_[previewPage_].size())
        return;
    auto link = links_[previewPage_][previewIndex_];
    int target = link.page;
    if (target < 0 || target >= pageCount())
        return;
    QSizeF size = pageSizes_[target];
    const double y = std::isfinite(link.y) ? std::max<double>(0, link.y) : 0;
    const auto across = doc_->textAcross(target, link.x, link.y);  // (as wide as the text there)
    const double left = across.first, right = across.second;
    // at the page's zoom, unless that is wider than a preview
    double widest = std::clamp(viewport()->width() * 0.6, 260.0, 600.0);
    double scale = std::min(scale_, widest / std::max(1.0, right - left));
    double top = std::clamp(y - 8, 0.0, std::max(0.0, size.height() - 40));
    double height = std::min(size.height() - top, std::clamp(viewport()->height() * 0.3, 120.0, 240.0) / scale);
    linkPreview_->pages = pageCount();
    linkPreview_->start(target, {left, top}, QSize(int(std::ceil((right - left) * scale)), int(std::ceil(height * scale))), scale);
    // under the link (over it, near the bottom), from the mouse on, inside the view
    QRectF at = toView(previewPage_, toQ(link.rect));
    int w = linkPreview_->width(), h = linkPreview_->height();
    int px = std::clamp(int(mousePos_.x()) - 24, 4, std::max(4, viewport()->width() - w - 4));
    int py = int(at.bottom()) + 6;
    if (py + h > viewport()->height() - 4)
        py = std::max(4, int(at.top()) - 6 - h);
    linkPreview_->move(px, py);
    linkPreview_->show();
    linkPreview_->raise();
}

void PdfView::clearTextSelection()
{
    selAnchorPage_ = selAnchor_ = selFocusPage_ = selFocus_ = -1;
    viewport()->update();
}

void PdfView::copySelection()
{
    if (hasTextSelection()) {
        QApplication::clipboard()->setText(selectedText());
    } else if (auto* a = findAnn(selectedAnn_); a && a->picture) {
        if (auto& image = pictureOf(*a).image; !image.isNull())
            QApplication::clipboard()->setImage(image);
    } else if (a) {
        auto text = jqs(a->data, "annotationText");
        QApplication::clipboard()->setText(text.isEmpty() ? a->comment : text);
    }
}

void PdfView::showPopup()
{
    auto spans = selectionSpans();
    if (spans.empty() || !editable_)
        return;
    auto firstRects = doc_->text(spans.front().page).rectsOf(spans.front().from, spans.front().to);
    auto lastRects = doc_->text(spans.back().page).rectsOf(spans.back().from, spans.back().to);
    if (firstRects.empty() || lastRects.empty())
        return;
    QRectF last = toView(spans.back().page, toQ(lastRects.back()));
    popup_->adjustSize();
    QPoint pos(int(last.center().x() - popup_->width() / 2), int(last.bottom() + 6));
    pos.setX(std::clamp(pos.x(), 2, std::max(2, viewport()->width() - popup_->width() - 2)));
    if (pos.y() + popup_->height() > viewport()->height())
        pos.setY(int(toView(spans.front().page, toQ(firstRects.front())).top() - popup_->height() - 6));
    popup_->move(pos);
    popup_->show();
    popup_->raise();
}

void PdfView::hidePopup() { popup_->hide(); }

void PdfView::selectionMade()
{
    showPopup();
    if (TranslationPopup::translateAtOnce())
        translateSelection();
}

void PdfView::translateSelection()
{
    auto spans = selectionSpans();
    if (spans.empty()) {
        if (!selectedAnn_.isEmpty())
            translateAnnotation(selectedAnn_);
        return;
    }
    auto firstRects = doc_->text(spans.front().page).rectsOf(spans.front().from, spans.front().to);
    auto lastRects = doc_->text(spans.back().page).rectsOf(spans.back().from, spans.back().to);
    if (firstRects.empty() || lastRects.empty())
        return;
    translateText(selectedText(), spans.front().page, toQ(firstRects.front()), spans.back().page,
                  toQ(lastRects.back()));
}

void PdfView::translateAnnotation(const QString& key)
{
    auto* a = findAnn(key);
    if (!a || a->page < 0)
        return;
    auto text = jqs(a->data, "annotationText");
    if (text.trimmed().isEmpty())
        text = a->comment;  // (a note: what it says)
    if (text.trimmed().isEmpty())
        return;
    QRectF first = a->rects.empty() ? a->bounds : a->rects.front();
    QRectF last = a->rects.empty() ? a->bounds : a->rects.back();
    translateText(text, a->page, first, a->page, last);
}

void PdfView::translateText(const QString& text, int firstPage, const QRectF& first, int lastPage, const QRectF& last)
{
    if (firstPage < 0 || lastPage < 0 || firstPage >= pageCount() || lastPage >= pageCount())
        return;
    translationAnchor_ = {firstPage, lastPage, first, last, false};
    translation_->translate(text);  // (shown, then placed: see sizeChanged)
}

// Under the text (under the selection's buttons when they are there), or above it when
// there is no room below. Scrolled, it stays on the side it was put.
void PdfView::placeTranslation(bool chooseSide)
{
    auto& a = translationAnchor_;
    if (!translation_->isVisible() || a.firstPage < 0 || a.lastPage >= (int)pageRects_.size())
        return;
    QRectF first = toView(a.firstPage, a.first), last = toView(a.lastPage, a.last);
    QRect buttons = popup_->isVisible() ? popup_->geometry() : QRect();
    int h = translation_->height(), w = translation_->width();
    int below = int(std::ceil(last.bottom())) + 6;
    if (!buttons.isNull() && buttons.top() >= last.bottom())
        below = buttons.bottom() + 4;
    int above = int(first.top()) - 6 - h;
    if (!buttons.isNull() && buttons.bottom() <= first.top())
        above = buttons.top() - 4 - h;
    if (chooseSide)
        a.above = below + h > viewport()->height() && above >= 0;
    int x = std::clamp(int(last.center().x()) - w / 2, 2, std::max(2, viewport()->width() - w - 2));
    translation_->move(x, a.above ? above : below);
    translation_->raise();
}

void PdfView::hideTranslation()
{
    if (translation_)
        translation_->cancel();
}

// --- mouse --------------------------------------------------------------------------------------

void PdfView::setTool(ReaderTool tool)
{
    tool_ = tool;
    if (tool != ReaderTool::Select && tool != ReaderTool::Highlight && tool != ReaderTool::Underline) {
        clearTextSelection();
        hideTranslation();
    }
    hidePopup();
    updateCursor(viewport()->mapFromGlobal(QCursor::pos()));
}

void PdfView::setColor(const QString& color) { color_ = color; }
void PdfView::setLineWidth(double width) { lineWidth_ = width; }
void PdfView::setInkMode(InkMode mode) { inkMode_ = mode; }

void PdfView::setEditable(bool editable)
{
    editable_ = editable;
    if (!editable)
        setTool(ReaderTool::Select);
}

void PdfView::setNotesAvailable(bool available)
{
    notesAvailable_ = available;
    popup_->note_->setVisible(available);
}

void PdfView::updateCursor(QPointF pos)
{
    if (pageRects_.empty())
        return;
    if (commentBadgeAt(pos)) {
        viewport()->setCursor(Qt::PointingHandCursor);
        return;
    }
    QPointF content = pos + scrollOffset();
    int page = pageUnder(pos);
    Qt::CursorShape shape = Qt::ArrowCursor;
    if (page >= 0) {
        QPointF pt = toPage(page, content);
        switch (tool_) {
        case ReaderTool::Select: {
            int edges = 0;
            if (edgeAt(page, pos, &edges)) {
                shape = resizeCursor(edges);
                break;
            }
            if (auto* a = annotationAt(page, pt); a && a->type != "highlight") {
                shape = a->external || !editable_ || a->type == "underline" ? Qt::PointingHandCursor : Qt::SizeAllCursor;
                break;
            }
            if (!links_.count(page))
                links_[page] = doc_->links(page);
            for (auto& l : links_[page])
                if (toQ(l.rect).contains(pt)) {
                    shape = Qt::PointingHandCursor;
                    break;
                }
            if (shape == Qt::ArrowCursor && doc_->text(page).hitTest({(float)pt.x(), (float)pt.y()}, false) >= 0)
                shape = Qt::IBeamCursor;
            break;
        }
        case ReaderTool::Highlight:
        case ReaderTool::Underline:
            shape = Qt::IBeamCursor;  // (they select text)
            break;
        case ReaderTool::Picture:
            shape = Qt::CrossCursor;
            break;
        default:
            break;
        }
    }
    viewport()->setCursor(shape);
}

void PdfView::mousePressEvent(QMouseEvent* e)
{
    hideLinkPreview();
    if (e->button() == Qt::BackButton || e->button() == Qt::ForwardButton) {  // (a mouse's side buttons)
        e->button() == Qt::BackButton ? goBack() : goForward();
        return;
    }
    if (e->button() != Qt::LeftButton || pageRects_.empty()) {
        QAbstractScrollArea::mousePressEvent(e);
        return;
    }
    setFocus();
    hidePopup();
    hideTranslation();
    closeTextEditor(true);
    bubble_->finish(true);
    hoverTimer_.stop();
    pressedAnn_.clear();
    pressPos_ = e->position();
    if (auto* a = commentBadgeAt(e->position())) {
        // with any tool, the badge selects its annotation (and its comment opens)
        QString key = a->key;
        pressedAnn_ = key;
        selectedAnn_ = key;
        clearTextSelection();
        emit annotationSelected(key);
        viewport()->update();
        return;
    }
    QPointF content = e->position() + scrollOffset();
    int page = pageUnder(e->position());
    if (page < 0) {
        clearTextSelection();
        selectedAnn_.clear();
        viewport()->update();
        return;
    }
    QPointF pt = toPage(page, content);
    dragPage_ = page;
    dragStart_ = dragNow_ = pt;
    bool triple = tripleClick_.isValid() && tripleClick_.elapsed() < QApplication::styleHints()->mouseDoubleClickInterval();
    tripleClick_.invalidate();

    switch (tool_) {
    case ReaderTool::Select:
    case ReaderTool::Highlight:
    case ReaderTool::Underline: {
        if (tool_ == ReaderTool::Select) {
            int edges = 0;
            if (auto* a = edgeAt(page, e->position(), &edges)) {
                // an edge or corner of a box: resize from there (a click on an area's: as on its line)
                pressedAnn_ = a->isArea() && selectedAnn_ == a->key ? a->key : QString();
                selectedAnn_ = a->key;
                clearTextSelection();
                emit annotationSelected(a->key);
                drag_ = Drag::Resizing;
                resizeEdges_ = edges;
                viewport()->update();
                return;
            }
            if (auto* a = annotationAt(page, pt)) {
                // the first click selects it (Delete deletes it); a click on it selected (not a
                // drag) edits its comment
                pressedAnn_ = selectedAnn_ == a->key ? a->key : QString();
                selectedAnn_ = a->key;
                clearTextSelection();
                emit annotationSelected(a->key);
                if (!a->external && editable_ && a->type != "highlight" && a->type != "underline")
                    drag_ = Drag::Moving;
                viewport()->update();
                return;
            }
            if (!links_.count(page))
                links_[page] = doc_->links(page);
            pressedLink_.clear();
            for (auto& l : links_[page])
                if (toQ(l.rect).contains(pt)) {
                    pressedLink_ = qs(l.uri);
                    pressedLinkPage_ = l.page;
                    pressedLinkY_ = l.y;
                    break;
                }
            if (!selectedAnn_.isEmpty()) {
                selectedAnn_.clear();
                emit annotationSelected({});
            }
        }
        auto& text = doc_->text(page);
        int idx = text.hitTest({(float)pt.x(), (float)pt.y()}, false);
        if (triple && selAnchorPage_ == page && idx >= 0) {
            auto [a, b] = text.lineAt(idx);
            selAnchorPage_ = selFocusPage_ = page;
            selAnchor_ = a;
            selFocus_ = b;
            viewport()->update();
            return;
        }
        clearTextSelection();
        // off the text (a margin, between columns) a drag still selects, from the
        // nearest character, with every tool
        if (idx < 0)
            idx = text.hitTest({(float)pt.x(), (float)pt.y()}, true);
        if (idx >= 0) {
            selAnchorPage_ = page;
            selAnchor_ = idx;
            selFocusPage_ = selFocus_ = -1;  // nothing selected until the mouse moves
            drag_ = Drag::Selecting;
        }
        viewport()->update();
        return;
    }
    case ReaderTool::Note: {
        if (!editable_)
            return;
        QRectF r = onPaper(page, {pt - QPointF(kNoteSize / 2, kNoteSize / 2), QSizeF(kNoteSize, kNoteSize)});
        int offset = doc_->text(page).hitTest({(float)pt.x(), (float)pt.y()}, true);
        auto data = baseAnnotation("note", page, std::max(0, offset), r.top());
        data["annotationPosition"] = positionFromRects(page, {r});
        emit annotationCreated(data);
        emit annotationSelected(qs(jstr(data, "key")));
        selectedAnn_ = qs(jstr(data, "key"));
        return;
    }
    case ReaderTool::Text: {
        if (!editable_)
            return;
        const double fontSize = newTextSize(page);
        // (as wide as there is room to the right, or a little to the left)
        double room = pageRects_[page].width() / scale_ - pt.x();
        QRectF r = onPaper(page, {pt, QSizeF(std::clamp(room, 60.0, 220.0), fontSize * 1.6)});
        int offset = doc_->text(page).hitTest({(float)pt.x(), (float)pt.y()}, true);
        auto data = baseAnnotation("text", page, std::max(0, offset), r.top());
        auto pos = positionFromRects(page, {r});
        pos["fontSize"] = fontSize;
        pos["rotation"] = 0;
        data["annotationPosition"] = pos;
        emit annotationCreated(data);
        editTextAnnotation(qs(jstr(data, "key")));
        return;
    }
    case ReaderTool::Area:
        if (editable_)
            drag_ = Drag::Area;
        return;
    case ReaderTool::Picture:
        if (editable_)
            showPictureMenu(page, pt);
        return;
    case ReaderTool::Ink:
        if (editable_) {
            drag_ = Drag::Ink;
            ink_.clear();
            ink_ << pt;
        }
        return;
    case ReaderTool::Eraser:
        if (editable_) {
            drag_ = Drag::Erasing;
            erased_.clear();
            erasedPaths_.clear();
            eraseAt(page, pt);
        }
        return;
    }
}

void PdfView::mouseMoveEvent(QMouseEvent* e)
{
    mousePos_ = e->position();
    if (drag_ == Drag::None && e->buttons() == Qt::NoButton && !bubble_->isEditing()) {
        // resting on an annotation shows its comment
        auto key = commentKeyAt(e->position());
        if (!key.isEmpty()) {
            unhoverTimer_.stop();
            if (!(bubble_->isVisible() && bubble_->key() == key) && hoverKey_ != key) {
                hoverKey_ = key;
                hoverTimer_.start();
            }
        } else {
            hoverKey_.clear();
            hoverTimer_.stop();
            if (bubble_->isVisible())
                unhoverTimer_.start();
        }
    }
    if (drag_ == Drag::None) {
        if (e->buttons() == Qt::NoButton) {
            auto [page, index] = pageLinkAt(e->position());
            lightLink(page, index);
            if (page >= 0 && links_[page][index].page < 0)
                page = index = -1;  // (to the web: nothing to preview)
            hoverLink(page, index);
        }
        updateCursor(e->position());
        QAbstractScrollArea::mouseMoveEvent(e);
        return;
    }
    QPointF content = e->position() + scrollOffset();
    // autoscroll while dragging past the edges
    if (e->position().y() < 0)
        verticalScrollBar()->setValue(verticalScrollBar()->value() - 20);
    else if (e->position().y() > viewport()->height())
        verticalScrollBar()->setValue(verticalScrollBar()->value() + 20);
    QPointF pt = toPage(dragPage_, content);
    if (drag_ == Drag::Area) {  // (of the page alone)
        QSizeF paper = pageRects_[dragPage_].size() / scale_;
        pt = {std::clamp(pt.x(), 0.0, paper.width()), std::clamp(pt.y(), 0.0, paper.height())};
    }
    dragNow_ = pt;
    switch (drag_) {
    case Drag::Selecting: {
        // on to the page the mouse is over (a selection across pages): its character nearest
        // the mouse; on a page without text, the last (or first) of the page before (after) it
        int page = pageAt(content, true), idx = -1, step = page < selAnchorPage_ ? 1 : -1;
        for (; page >= 0 && page < pageCount(); page += step) {
            auto& text = doc_->text(page);
            if (page == pageAt(content, true)) {
                QPointF at = toPage(page, content);
                idx = text.hitTest({(float)at.x(), (float)at.y()}, true);
            } else if (!text.chars.empty()) {
                idx = step < 0 ? (int)text.chars.size() - 1 : 0;
            }
            if (idx >= 0 || page == selAnchorPage_)
                break;
        }
        // (a mouse that moved no further than a double click allows has only been clicked: with
        // the highlight or underline tool a bit of a word would have been marked by it)
        if (idx >= 0 && (page != selAnchorPage_ || selFocusPage_ >= 0 ||
                         QLineF(pressPos_, e->position()).length() > QApplication::styleHints()->mouseDoubleClickDistance())) {
            selFocusPage_ = page;
            selFocus_ = idx;
        }
        break;
    }
    case Drag::Ink:
        if (inkMode_ != InkMode::Freehand) {
            if (ink_.size() < 2)
                ink_ << pt;
            else
                ink_.last() = pt;
        } else if (ink_.isEmpty() || std::hypot(ink_.last().x() - pt.x(), ink_.last().y() - pt.y()) > 0.6) {
            ink_ << pt;
        }
        break;
    case Drag::Erasing:
        eraseAt(dragPage_, pt);
        break;
    default:
        break;
    }
    viewport()->update();
}

void PdfView::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() != Qt::LeftButton) {
        QAbstractScrollArea::mouseReleaseEvent(e);
        return;
    }
    auto drag = drag_;
    drag_ = Drag::None;
    // A click on a word, while it is read aloud: on from there (on a highlight as well)
    if (readAloud_->isOn() && tool_ == ReaderTool::Select && dragPage_ >= 0 && pressedLink_.isEmpty() && !hasTextSelection() &&
        (e->position() - pressPos_).manhattanLength() < QApplication::startDragDistance()) {
        auto* a = annotationAt(dragPage_, dragStart_);
        if (!a || a->type == "highlight" || a->type == "underline") {
            followsReadAloud_ = true;
            looksAround_.invalidate();
            if (readAloud_->startAt(dragPage_, dragStart_))
                pressedAnn_.clear();
        }
    }
    switch (drag) {
    case Drag::Selecting:
        if (hasTextSelection()) {
            if (tool_ == ReaderTool::Highlight)
                createFromSelection("highlight", color_);
            else if (tool_ == ReaderTool::Underline)
                createFromSelection("underline", color_);
            else
                selectionMade();
        } else if (!pressedLink_.isEmpty()) {
            if (pressedLinkPage_ >= 0)
                followLink(pressedLinkPage_, pressedLinkY_);
            else if (pressedLink_.startsWith("http") || pressedLink_.startsWith("mailto:"))
                QDesktopServices::openUrl(QUrl(pressedLink_));
        }
        break;
    case Drag::Area: {
        QRectF area = QRectF(dragStart_, dragNow_).normalized();
        if (area.width() > 3 && area.height() > 3) {
            auto data = baseAnnotation("image", dragPage_, 0, area.top());
            data["annotationPosition"] = positionFromRects(dragPage_, {area});
            schema::setLineWidth(&data, lineWidth_);
            emit annotationCreated(data);
        }
        break;
    }
    case Drag::Ink:
        createInk();
        ink_.clear();
        break;
    case Drag::Erasing:
        for (auto& key : erased_) {
            auto* a = findAnn(key);
            if (!a)
                continue;
            auto& paths = erasedPaths_[key];
            if (paths.empty()) {
                emit annotationDeleted(key);
                continue;
            }
            AnnView copy = *a;
            copy.paths = paths;
            emit annotationChanged(movedData(copy, {}, {}), Json(copy.data));
        }
        erased_.clear();
        erasedPaths_.clear();
        break;
    case Drag::Moving:
    case Drag::Resizing:
        commitMoved(drag);
        break;
    case Drag::None:
        if (!pressedLink_.isEmpty() && tool_ == ReaderTool::Select) {
            if (pressedLinkPage_ >= 0)
                followLink(pressedLinkPage_, pressedLinkY_);
            else if (pressedLink_.startsWith("http") || pressedLink_.startsWith("mailto:"))
                QDesktopServices::openUrl(QUrl(pressedLink_));
        }
        break;
    }
    pressedLink_.clear();
    dragPage_ = -1;
    if (!pressedAnn_.isEmpty() && (e->position() - pressPos_).manhattanLength() < QApplication::startDragDistance())
        showComment(pressedAnn_, true);
    pressedAnn_.clear();
    viewport()->update();
}

void PdfView::mouseDoubleClickEvent(QMouseEvent* e)
{
    if (bubble_->isEditing() && !bubble_->isChanged())
        bubble_->finish(false);  // opened by the first click of this double click
    if (e->button() != Qt::LeftButton || pageRects_.empty() || commentBadgeAt(e->position()))
        return;
    QPointF content = e->position() + scrollOffset();
    int page = pageUnder(e->position());
    if (page < 0)
        return;
    QPointF pt = toPage(page, content);
    if (auto* a = tool_ == ReaderTool::Select ? annotationAt(page, pt) : nullptr) {
        if (a->type == "text") {
            editTextAnnotation(a->key);
            return;
        }
        if (a->isArea() || a->type == "underline") {  // (its line, not the word beside it)
            pressedAnn_ = a->key;
            pressPos_ = e->position();
            return;
        }
    }
    if (tool_ != ReaderTool::Select && tool_ != ReaderTool::Highlight && tool_ != ReaderTool::Underline)
        return;
    auto [a, b] = doc_->text(page).wordNear({(float)pt.x(), (float)pt.y()});
    if (a < 0)
        return;
    selAnchorPage_ = selFocusPage_ = page;
    selAnchor_ = a;
    selFocus_ = b;
    drag_ = Drag::None;
    tripleClick_.start();
    viewport()->update();
    if (tool_ == ReaderTool::Highlight)
        createFromSelection("highlight", color_);
    else if (tool_ == ReaderTool::Underline)
        createFromSelection("underline", color_);
    else
        selectionMade();
}

void PdfView::wheelEvent(QWheelEvent* e)
{
    if (e->modifiers() & Qt::ControlModifier) {
        double steps = e->angleDelta().y() / 120.0;
        if (steps != 0)
            setZoom(zoom() * std::pow(1.1, steps), e->position());
        e->accept();
        return;
    }
    QAbstractScrollArea::wheelEvent(e);
}

void PdfView::keyPressEvent(QKeyEvent* e)
{
    // (not Shift or Ctrl alone: held down for the link preview's wheel, across or zooming)
    static const std::set<int> modifiers{Qt::Key_Shift, Qt::Key_Control, Qt::Key_Meta, Qt::Key_Alt, Qt::Key_AltGr};
    if (!modifiers.count(e->key()))
        hideLinkPreview();
    // back to where a link was followed from, and forward again (a browser's Alt+Left/Right)
    if ((e->modifiers() & ~Qt::KeypadModifier) == Qt::ControlModifier &&
        (e->key() == Qt::Key_Left || e->key() == Qt::Key_Right)) {
        e->key() == Qt::Key_Left ? goBack() : goForward();
        return;
    }
    // 1 … 9: the tools, in the toolbar's order. Only the page itself takes them: in a
    // comment, a text box or any other field the digit is typed (and never gets here).
    if ((e->modifiers() & ~Qt::KeypadModifier) == Qt::NoModifier && e->key() >= Qt::Key_1 && e->key() <= Qt::Key_9) {
        static const ReaderTool tools[] = {ReaderTool::Select, ReaderTool::Highlight, ReaderTool::Underline,
                                           ReaderTool::Note,   ReaderTool::Text,      ReaderTool::Area,
                                           ReaderTool::Ink,    ReaderTool::Eraser,    ReaderTool::Picture};
        auto tool = tools[e->key() - Qt::Key_1];
        if (editable_ || tool == ReaderTool::Select)
            emit toolChangeRequested(tool);
        return;
    }
    if (e->modifiers() == Qt::NoModifier) {  // likewise only here
        switch (e->key()) {
        case Qt::Key_H:
            emit libraryRequested();
            return;
        case Qt::Key_BracketLeft:
        case Qt::Key_BracketRight:
            emit panelToggleRequested(e->key() == Qt::Key_BracketRight);
            return;
        case Qt::Key_I:
        case Qt::Key_N:
            emit contextTabRequested(e->key() == Qt::Key_N ? 1 : 0);
            return;
        case Qt::Key_L:
            emit darkPagesToggleRequested();
            return;
        case Qt::Key_T:
            translateSelection();
            return;
        case Qt::Key_R:
            readAloud_->isOn() ? readAloud_->stop() : readAloudFromHere();
            return;
        case Qt::Key_Q:
        case Qt::Key_W:
        case Qt::Key_E:
            if (editable_)
                emit paletteColorRequested(e->key() == Qt::Key_Q ? 0 : e->key() == Qt::Key_W ? 1 : 2);
            return;
        default:
            break;
        }
    }
    // F: fit the width; F again within 10 s, the whole page, and so on. After a while
    // the first F is the width again.
    if (e->key() == Qt::Key_F && e->modifiers() == Qt::NoModifier) {
        bool again = fitKey_.isValid() && fitKey_.elapsed() < 10000;
        if (again && fit_ == Fit::Width)
            fitPage();
        else
            fitWidth();
        fitKey_.start();
        return;
    }
    if (e->matches(QKeySequence::Copy)) {
        copySelection();
        return;
    }
    if (tool_ == ReaderTool::Picture && editable_ && e->matches(QKeySequence::Paste)) {
        pastePicture();
        return;
    }
    switch (e->key()) {
    case Qt::Key_Delete:
    case Qt::Key_Backspace:
        deleteSelectedAnnotation();
        return;
    case Qt::Key_Escape:
        // (read aloud, with a tool in hand to mark what is heard or a translation in sight: these
        // are put away first, and the next Esc ends the reading)
        if (readAloud_->isOn() && tool_ == ReaderTool::Select &&
            !(translation_->isVisible() && viewport()->rect().intersects(translation_->geometry()))) {
            readAloud_->stop();
            return;
        }
        clearTextSelection();
        hidePopup();
        hideTranslation();
        bubble_->finish(true);
        selectedAnn_.clear();
        if (tool_ != ReaderTool::Select)
            emit toolChangeRequested(ReaderTool::Select);
        viewport()->update();
        return;
    case Qt::Key_Home:
        verticalScrollBar()->setValue(0);
        return;
    case Qt::Key_End:
        verticalScrollBar()->setValue(verticalScrollBar()->maximum());
        return;
    case Qt::Key_Space:
        // Space and Shift+Space page; with Ctrl, Alt or Meta it is no page key (Ctrl+Space
        // switches input methods: it turned the page when none was there to take it)
        if (e->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))
            break;
        if (readAloud_->isOn() && !(e->modifiers() & Qt::ShiftModifier)) {
            followsReadAloud_ = true;
            looksAround_.invalidate();
            readAloud_->toggle();
            return;
        }
        verticalScrollBar()->triggerAction(e->modifiers() & Qt::ShiftModifier ? QAbstractSlider::SliderPageStepSub
                                                                              : QAbstractSlider::SliderPageStepAdd);
        return;
    case Qt::Key_Left:
        if (horizontalScrollBar()->maximum() == 0) {
            goToPage(currentPage() - 1);
            return;
        }
        break;
    case Qt::Key_Right:
        if (horizontalScrollBar()->maximum() == 0) {
            goToPage(currentPage() + 1);
            return;
        }
        break;
    }
    QAbstractScrollArea::keyPressEvent(e);
}

void PdfView::contextMenuEvent(QContextMenuEvent* e)
{
    QPointF content = QPointF(e->pos()) + scrollOffset();
    int page = pageUnder(e->pos());
    QMenu menu(this);
    auto readAloud = [&](int page, int character) {
        if (character < 0)
            return;
        auto* a = menu.addAction(icon("read-aloud"), tr("Read Aloud from Here"), this, [this, page, character] {
            clearTextSelection();
            hidePopup();
            viewport()->update();
            followsReadAloud_ = true;
            looksAround_.invalidate();
            readAloud_->start(page, character);
        });
        a->setObjectName("readAloudFromHere");
    };
    auto characterAt = [&](QPointF pt) { return doc_->text(page).hitTest({(float)pt.x(), (float)pt.y()}, true); };
    if (page >= 0) {
        QPointF pt = toPage(page, content);
        if (auto* a = annotationAt(page, pt, !hasTextSelection())) {  // (underlined words: what is selected of them first)
            selectedAnn_ = a->key;
            emit annotationSelected(a->key);
            viewport()->update();
            auto key = a->key;
            bool can = editable_ && !a->external;
            auto* colors = menu.addMenu(tr("Colour"));
            colors->setEnabled(can);
            colors->menuAction()->setVisible(!a->picture);  // (it has none to show)
            for (auto& c : schema::kAnnotationColors)
                colors->addAction(colorIcon(c.hex), tr(c.name), this,
                                  [this, key, hex = QString(c.hex)] { setAnnotationColor(key, hex); });
            if (schema::hasLine(a->data)) {
                auto* widths = addLineWidths(menu.addMenu(tr("Line Width")), a->width, this,
                                             [this, key](double width) { setAnnotationLineWidth(key, width); });
                widths->setObjectName("lineWidths");
                widths->setEnabled(can);
            }
            if (a->type == "text") {
                auto* sizes = menu.addMenu(tr("Text Size"));
                sizes->setObjectName("textSizes");
                sizes->setEnabled(can);
                auto offered = boxTextSizes();
                if (std::find(offered.begin(), offered.end(), a->fontSize) == offered.end())  // (dragged to another)
                    offered.insert(std::upper_bound(offered.begin(), offered.end(), a->fontSize), a->fontSize);
                for (double size : offered) {
                    auto* one = sizes->addAction(QLocale().toString(size, 'g', 4), this, [this, key, size] { setTextSize(key, size); });
                    one->setCheckable(true);
                    one->setChecked(size == a->fontSize);
                }
                menu.addAction(tr("Edit Text"), this, [this, key] { editTextAnnotation(key); })->setEnabled(can);
            }
            menu.addAction(icon("copy"), tr("Copy"), this, &PdfView::copySelection);
            menu.addAction(icon("type-link"), tr("Copy Reference"), this, [this, key] { emit annotationReferenceCopied(key); });
            if (!jqs(a->data, "annotationText").trimmed().isEmpty() || !a->comment.trimmed().isEmpty())
                menu.addAction(icon("translate"), tr("Translate") + "\tT", this, [this, key] { translateAnnotation(key); });
            if (a->type == "highlight" || a->type == "underline")
                readAloud(page, characterAt(pt));
            menu.addSeparator();
            menu.addAction(icon("trash"), tr("Delete"), this, &PdfView::deleteSelectedAnnotation)->setEnabled(can);
            menu.exec(e->globalPos());
            return;
        }
    }
    if (hasTextSelection()) {
        menu.addAction(icon("copy"), tr("Copy"), this, &PdfView::copySelection);
        menu.addAction(icon("type-link"), tr("Copy Reference"), this, [this] { emit referenceCopied(selectedQuote()); });
        menu.addAction(icon("translate"), tr("Translate") + "\tT", this, &PdfView::translateSelection);
        menu.addAction(icon("tool-highlight"), tr("Highlight"), this, [this] { createFromSelection("highlight", color_); })
            ->setEnabled(editable_);
        menu.addAction(icon("tool-underline"), tr("Underline"), this, [this] { createFromSelection("underline", color_); })
            ->setEnabled(editable_);
        if (notesAvailable_)
            menu.addAction(icon("new-note"), tr("Add to Note"), this, [this] { emit quoteToNote(selectedQuote()); });
        const auto first = selectionSpans().front();
        readAloud(first.page, first.from);
        menu.addSeparator();
    } else if (page >= 0) {
        readAloud(page, characterAt(toPage(page, content)));
    }
    auto* links = menu.addAction(tr("Highlight Links"), this, [](bool on) { setHighlightPdfLinks(on); });
    links->setCheckable(true);
    links->setChecked(highlightPdfLinks());
    if (canGoBack() || canGoForward()) {
        auto shortcut = [](Qt::Key key) { return "\t" + QKeySequence(Qt::CTRL | key).toString(QKeySequence::NativeText); };
        menu.addAction(icon("prev"), tr("Back") + shortcut(Qt::Key_Left), this, &PdfView::goBack)->setEnabled(canGoBack());
        menu.addAction(icon("next"), tr("Forward") + shortcut(Qt::Key_Right), this, &PdfView::goForward)
            ->setEnabled(canGoForward());
        menu.addSeparator();
    }
    menu.addAction(icon("zoom-in"), tr("Zoom In"), this, &PdfView::zoomIn);
    menu.addAction(icon("zoom-out"), tr("Zoom Out"), this, &PdfView::zoomOut);
    menu.addAction(icon("fit-width"), tr("Fit Width"), this, &PdfView::fitWidth);
    menu.addAction(icon("fit-page"), tr("Fit Page"), this, &PdfView::fitPage);
    menu.exec(e->globalPos());
}

bool PdfView::viewportEvent(QEvent* e)
{
    // a touchpad pinch on macOS and Wayland (X11 sends Ctrl+wheel instead, see wheelEvent)
    if (e->type() == QEvent::NativeGesture) {
        auto* g = static_cast<QNativeGestureEvent*>(e);
        if (g->gestureType() == Qt::ZoomNativeGesture) {
            setZoom(zoom() * (1 + g->value()), g->position());
            g->accept();
            return true;
        }
    }
    if (e->type() == QEvent::ToolTip && !pageRects_.empty()) {
        QToolTip::hideText();  // comments show in their bubble
        return true;
    }
    if (e->type() == QEvent::Leave) {
        hideLinkPreview();
        lightLink(-1, -1);
        mousePos_ = {-1, -1};
        hoverKey_.clear();
        hoverTimer_.stop();
        if (bubble_->isVisible() && !bubble_->isEditing())
            unhoverTimer_.start();
    }
    return QAbstractScrollArea::viewportEvent(e);
}

bool PdfView::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == window_ && e->type() == QEvent::WindowStateChange && isVisible()) {
        if (!window_->isMinimized())
            seenAgain();
        else if (!minimised_)
            minimise();
    }
    if (textEditor_ && watched == textEditor_) {
        if (e->type() == QEvent::KeyPress) {
            auto* ke = static_cast<QKeyEvent*>(e);
            bool ctrlEnter = (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) &&
                             (ke->modifiers() & Qt::ControlModifier);
            if (ke->key() == Qt::Key_Escape || ctrlEnter) {
                QMetaObject::invokeMethod(this, [this] { closeTextEditor(true); }, Qt::QueuedConnection);
                setFocus();
                return true;
            }
        } else if (e->type() == QEvent::FocusOut) {
            QMetaObject::invokeMethod(this, [this] { closeTextEditor(true); }, Qt::QueuedConnection);
        }
    }
    return QAbstractScrollArea::eventFilter(watched, e);
}

// --- find --------------------------------------------------------------------------------------

void PdfView::setFindCaseSensitive(bool on)
{
    if (on == findCaseSensitive_)
        return;
    findCaseSensitive_ = on;
    findText_.clear();
}

void PdfView::find(const QString& text, bool backwards)
{
    if (!doc_ || text.trimmed().isEmpty()) {
        clearFind();
        return;
    }
    if (text != findText_) {
        findText_ = text;
        hits_.clear();
        hitIndex_ = -1;
        auto needle = ss(text);
        for (int i = 0; i < pageCount(); ++i)
            for (auto& hit : doc_->search(i, needle, 512, findCaseSensitive_)) {
                std::vector<QRectF> rects;
                for (auto& r : hit)
                    rects.push_back(toQ(r));
                hits_.push_back({i, rects});
            }
        // continue from the current page: the step below lands on the first hit at or
        // after it (forwards) or the last hit before it (backwards)
        int cur = currentPage();
        hitIndex_ = backwards ? 0 : -1;
        for (int h = 0; h < (int)hits_.size(); ++h)
            if (hits_[h].first >= cur) {
                hitIndex_ = backwards ? h : h - 1;
                break;
            }
    }
    if (hits_.empty()) {
        emit findStatus(0, 0);
        viewport()->update();
        return;
    }
    int n = (int)hits_.size();
    hitIndex_ = ((hitIndex_ + (backwards ? -1 : 1)) % n + n) % n;
    auto& hit = hits_[hitIndex_];
    QRectF v = toView(hit.first, hit.second.front());
    if (!viewport()->rect().adjusted(0, 40, 0, -40).contains(v.toRect()))
        goToPage(hit.first, hit.second.front().top());
    emit findStatus(hitIndex_ + 1, n);
    viewport()->update();
}

void PdfView::clearFind()
{
    findText_.clear();
    hits_.clear();
    hitIndex_ = -1;
    viewport()->update();
}

} // namespace on::gui
