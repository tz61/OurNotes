#include "gui/reader/annotation_sidebar.h"

#include <QElapsedTimer>
#include <QApplication>
#include <QClipboard>
#include <QFontInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QScrollBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "core/schema.h"
#include "gui/reader/line_widths.h"
#include "gui/common.h"
#include "gui/icons.h"
#include "gui/item_pane.h"
#include "gui/math_text.h"

namespace on::gui {

namespace {

QString typeName(const QString& type)
{
    if (type == "highlight")
        return QObject::tr("Highlight");
    if (type == "underline")
        return QObject::tr("Underline");
    if (type == "note")
        return QObject::tr("Note");
    if (type == "text")
        return QObject::tr("Text");
    if (type == "image")
        return QObject::tr("Image");
    if (type == "ink")
        return QObject::tr("Ink");
    return type;
}

} // namespace

// --- FitImageView ----------------------------------------------------------------------------

void FitImageView::setImage(const QImage& image)
{
    image_ = image;
    QSizePolicy sp(QSizePolicy::Preferred, QSizePolicy::Preferred);
    sp.setHeightForWidth(true);
    setSizePolicy(sp);
    updateGeometry();
    update();
}

int FitImageView::heightForWidth(int width) const
{
    if (image_.isNull() || image_.width() == 0)
        return 0;
    qreal w = std::min<qreal>(width, image_.width() / image_.devicePixelRatio());
    return qRound(w * image_.height() / image_.width());
}

QSize FitImageView::sizeHint() const
{
    if (image_.isNull())
        return {0, 0};
    int w = qRound(image_.width() / image_.devicePixelRatio());
    return {w, heightForWidth(w)};
}

void FitImageView::paintEvent(QPaintEvent*)
{
    if (image_.isNull())
        return;
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    qreal w = std::min<qreal>(width(), image_.width() / image_.devicePixelRatio());
    qreal h = w * image_.height() / image_.width();
    p.drawImage(QRectF((width() - w) / 2, 0, w, h), image_);
}

// --- MathTextView ------------------------------------------------------------------------

void MathTextView::setText(const QString& text)
{
    text_ = text;
    QSizePolicy sp(QSizePolicy::Preferred, QSizePolicy::Preferred);
    sp.setHeightForWidth(true);
    setSizePolicy(sp);
    updateGeometry();
    update();
}

// (the window's font is measured in points, a formula drawn in pixels)
static QFont inPixels(QFont f)
{
    f.setPixelSize(QFontInfo(f).pixelSize());
    return f;
}

int MathTextView::heightForWidth(int width) const
{
    return int(std::ceil(drawMathText(nullptr, QRectF(0, 0, std::max(20, width - 8), 1e6), text_, inPixels(font()), Qt::black, 1))) + 6;
}

void MathTextView::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    drawMathText(&p, QRectF(rect()).adjusted(4, 3, -4, -3), text_, inPixels(font()), palette().color(QPalette::Text), devicePixelRatioF());
}

// --- AnnotationCard ----------------------------------------------------------------------

AnnotationCard::AnnotationCard(const Json& data, bool editable, QWidget* parent)
    : QFrame(parent), data_(data), editable_(editable)
{
    setObjectName("annotationCard");
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(8, 4, 6, 6);
    v->setSpacing(3);
    auto* head = new QHBoxLayout;
    header_ = new QLabel(this);
    menu_ = new QToolButton(this);
    menu_->setIcon(icon("menu"));
    menu_->setAutoRaise(true);
    menu_->setPopupMode(QToolButton::InstantPopup);
    menu_->setProperty("menuUnmarked", true);
    head->addWidget(header_, 1);
    head->addWidget(menu_);
    v->addLayout(head);
    text_ = new QLabel(this);
    text_->setWordWrap(true);
    text_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->addWidget(text_);
    image_ = new FitImageView(this);
    v->addWidget(image_);
    comment_ = new AutoTextEdit(false, this);
    comment_->setPlaceholderText(tr("Add comment"));
    v->addWidget(comment_);
    comment_->installEventFilter(this);
    formulas_ = new MathTextView(this);
    formulas_->setObjectName("commentFormulas");
    formulas_->installEventFilter(this);
    v->addWidget(formulas_);
    tags_ = new QLabel(this);
    tags_->setTextFormat(Qt::PlainText);
    tags_->setWordWrap(true);
    v->addWidget(tags_);

    auto* menu = new QMenu(menu_);
    auto* colors = menu->addMenu(tr("Colour"));
    for (auto& c : schema::kAnnotationColors)
        colors->addAction(colorIcon(c.hex), tr(c.name), this, [this, hex = std::string(c.hex)] {
            Json d = data_;
            d["annotationColor"] = hex;
            emit changed(d, data_);
        });
    auto* widths = addLineWidths(menu->addMenu(tr("Line Width")), schema::kUsualLineWidth, this, [this](double width) {
        Json d = data_;
        schema::setLineWidth(&d, width);
        if (d != data_)
            emit changed(d, data_);
    });
    widths->setObjectName("lineWidths");
    menu->addAction(icon("copy"), tr("Copy Text"), this, [this] {
        auto text = jqs(data_, "annotationText");
        QApplication::clipboard()->setText(text.isEmpty() ? jqs(data_, "annotationComment") : text);
    });
    menu->addAction(icon("type-link"), tr("Copy Reference"), this, [this] { emit referenceCopied(data_); });
    auto* note = menu->addAction(icon("new-note"), tr("Add to Note"), this, [this] { emit addToNote(data_); });
    menu->addSeparator();
    menu->addAction(icon("trash"), tr("Delete"), this, [this] { emit deleted(jqs(data_, "key")); });
    menu_->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this, colors, widths, menu, note] {
        bool can = editable_ && !jbool(data_, "annotationIsExternal");
        colors->setEnabled(can);
        colors->menuAction()->setVisible(jstr(data_, "annotationPicture").empty());  // (it has none to show)
        widths->setEnabled(can);
        widths->menuAction()->setVisible(schema::hasLine(data_));
        checkLineWidth(widths, schema::lineWidthOf(data_));
        menu->actions().last()->setEnabled(can);
        note->setVisible(!notesAvailable || notesAvailable());
    });
    connect(comment_, &AutoTextEdit::editingFinished, this, [this] {
        auto text = comment_->toPlainText();
        if (text == jqs(data_, "annotationComment"))
            return;
        Json d = data_;
        d["annotationComment"] = ss(text);
        emit changed(d, data_);
    });
    refresh();
}

void AnnotationCard::update(const Json& data, bool editable)
{
    bool imageChanged = data.value("annotationPosition", Json()) != data_.value("annotationPosition", Json());
    data_ = data;
    editable_ = editable;
    if (imageChanged)
        image_->setImage({});
    refresh();
}

bool AnnotationCard::isEditing() const { return comment_->hasFocus(); }

void AnnotationCard::focusComment()
{
    editing_ = true;  // (its source, when its formulas were drawn)
    refresh();
    comment_->setFocus();
    comment_->moveCursor(QTextCursor::End);
}

bool AnnotationCard::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == comment_ && e->type() == QEvent::FocusOut) {
        auto reason = static_cast<QFocusEvent*>(e)->reason();
        if (reason != Qt::PopupFocusReason && reason != Qt::ActiveWindowFocusReason) {  // (it comes back from these)
            editing_ = false;
            QMetaObject::invokeMethod(this, &AnnotationCard::refresh, Qt::QueuedConnection);  // once it is saved
        }
    }
    if (watched == formulas_ && e->type() == QEvent::MouseButtonRelease && !comment_->isReadOnly())
        focusComment();
    return QFrame::eventFilter(watched, e);
}

void AnnotationCard::setSelected(bool selected)
{
    if (selected == selected_)
        return;
    selected_ = selected;
    refresh();
}

void AnnotationCard::refresh()
{
    auto type = jqs(data_, "annotationType");
    QColor color(jqs(data_, "annotationColor"));
    bool external = jbool(data_, "annotationIsExternal");
    QString page = jqs(data_, "annotationPageLabel");
    bool picture = type == "image" && !jstr(data_, "annotationPicture").empty();
    // (who made it, where it was not the user: a chat that was given the library)
    const QString by = jqs(data_, "createdBy").left(40);
    header_->setText(QString("<span style=\"color:%1\">■</span> %2 &nbsp;<small>%3</small>%4")
                         .arg(color.name(), (picture ? tr("Picture") : typeName(type)).toHtmlEscaped(),
                              page.isEmpty() ? QString() : tr("Page %1").arg(page.toHtmlEscaped()),
                              (external ? " <small>(" + tr("in file") + ")</small>" : QString()) +
                                  (by.isEmpty() ? QString() : " &nbsp;<small>· " + by.toHtmlEscaped() + "</small>")));
    auto text = jqs(data_, "annotationText");
    text_->setVisible(!text.isEmpty());
    text_->setText("<i>" + text.toHtmlEscaped() + "</i>");
    if (type == "image" && !image_->hasImage() && imageProvider) {
        auto img = imageProvider(data_);
        if (!img.isNull()) {
            img.setDevicePixelRatio(devicePixelRatioF());
            image_->setImage(img);
        }
    }
    image_->setVisible(type == "image");
    if (!comment_->hasFocus())
        comment_->setTextSilently(jqs(data_, "annotationComment"));
    comment_->setReadOnly(!editable_ || external);
    bool hasComment = !comment_->toPlainText().isEmpty();
    auto runs = mathTextRuns(comment_->toPlainText());
    bool drawn = !editing_ && !comment_->hasFocus() &&
                 std::any_of(runs.begin(), runs.end(), [](auto& r) { return r.kind != MathTextRun::Text; });
    if (drawn)
        formulas_->setText(comment_->toPlainText());
    formulas_->setCursor(comment_->isReadOnly() ? Qt::ArrowCursor : Qt::IBeamCursor);
    formulas_->setVisible(drawn);
    comment_->setVisible(!drawn && (hasComment || (selected_ && !comment_->isReadOnly()) || editing_ || comment_->hasFocus()));
    QStringList tags;
    for (auto& t : data_.value("tags", Json::array()))
        tags << "#" + jqs(t, "tag");
    tags_->setText(tags.join(" "));
    tags_->setVisible(!tags.isEmpty());
    QWidget::update();
}

// Painted rather than styled with a style sheet: style sheets on hundreds of cards are
// slow, and the colours here follow theme changes without any refresh.
void AnnotationCard::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    QColor base = palette().color(QPalette::Base), hl = palette().color(QPalette::Highlight);
    QColor bg = selected_ ? QColor::fromRgbF(base.redF() * 0.75 + hl.redF() * 0.25, base.greenF() * 0.75 + hl.greenF() * 0.25,
                                             base.blueF() * 0.75 + hl.blueF() * 0.25)
                          : base;
    QRectF r = QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5);
    p.setPen(QPen(palette().color(QPalette::Mid), 1));
    p.setBrush(bg);
    p.drawRoundedRect(r, 3, 3);
    // the annotation's colour along the left edge
    QPainterPath edge;
    edge.addRoundedRect(QRectF(0, 0, 8, height()), 3, 3);
    p.setClipRect(QRectF(0, 0, 4, height()));
    p.fillPath(edge, QColor(jqs(data_, "annotationColor")));
}

void AnnotationCard::mousePressEvent(QMouseEvent* e)
{
    emit activated(jqs(data_, "key"));
    QFrame::mousePressEvent(e);
}

// --- AnnotationSidebar ---------------------------------------------------------------------------

AnnotationSidebar::AnnotationSidebar(QWidget* parent) : QWidget(parent)
{
    auto* v = new QVBoxLayout(this);
    v->setContentsMargins(4, 4, 4, 4);
    v->setSpacing(4);
    search_ = new QLineEdit(this);
    search_->setPlaceholderText(tr("Search annotations"));
    search_->setClearButtonEnabled(true);
    v->addWidget(search_);
    colorBar_ = new QWidget(this);
    auto* bar = new QHBoxLayout(colorBar_);
    bar->setContentsMargins(0, 0, 0, 0);
    bar->setSpacing(2);
    for (auto& c : schema::kAnnotationColors) {
        auto* b = new QToolButton(colorBar_);
        b->setIcon(colorIcon(c.hex, 12));
        b->setToolTip(tr("Show only %1").arg(c.name));
        b->setCheckable(true);
        b->setAutoRaise(true);
        connect(b, &QToolButton::toggled, this, [this, b, hex = QString(c.hex)](bool on) {
            for (auto* other : colorBar_->findChildren<QToolButton*>())
                if (other != b && on)
                    other->setChecked(false);
            colorFilter_ = on ? hex : QString();
            applyFilter();
        });
        bar->addWidget(b);
    }
    bar->addStretch();
    v->addWidget(colorBar_);
    scroll_ = new QScrollArea(this);
    scroll_->setWidgetResizable(true);
    scroll_->setFrameShape(QFrame::NoFrame);
    scroll_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    container_ = new QWidget;
    list_ = new QVBoxLayout(container_);
    list_->setContentsMargins(0, 0, 0, 0);
    list_->setSpacing(6);
    empty_ = new QLabel(tr("No annotations yet.\n\nSelect text to highlight it, or pick a tool in the toolbar."),
                        container_);
    empty_->setWordWrap(true);
    empty_->setAlignment(Qt::AlignCenter);
    list_->addWidget(empty_);
    list_->addStretch();
    scroll_->setWidget(container_);
    v->addWidget(scroll_, 1);
    connect(search_, &QLineEdit::textChanged, this, &AnnotationSidebar::applyFilter);
    more_.setSingleShot(true);
    more_.setInterval(5);
    connect(&more_, &QTimer::timeout, this, [this] {
        if (isVisible())
            makeCards(0, 6);
    });
}

void AnnotationSidebar::setAnnotations(const std::vector<Json>& annotations, bool editable)
{
    annotations_ = annotations;
    editable_ = editable;
    QSet<QString> present;
    for (auto& a : annotations_) {
        auto key = jqs(a, "key");
        present.insert(key);
        if (auto* card = cards_.value(key); card && card->data() != a)
            card->update(a, editable_ && !jbool(a, "annotationIsExternal"));
    }
    for (auto it = cards_.begin(); it != cards_.end();) {
        if (!present.contains(it.key())) {
            it.value()->deleteLater();
            it = cards_.erase(it);
        } else {
            ++it;
        }
    }
    empty_->setVisible(annotations_.empty());
    makeCards(12, 0);
    applyFilter();
}

// The cards there are in the annotations' order (by sort index), and those missing, from the top: so many, or
// for so long, or as far as one of them. A paper of two hundred held the window up for a tenth of a second.
void AnnotationSidebar::makeCards(int most, int ms, const QString& until)
{
    QElapsedTimer clock;
    clock.start();
    int index = 0;
    bool reached = false;
    for (auto& a : annotations_) {
        auto key = jqs(a, "key");
        AnnotationCard* card = cards_.value(key);
        if (!card) {
            if (reached || (until.isEmpty() && (ms > 0 ? clock.elapsed() >= ms : most-- <= 0))) {
                if (isVisible())
                    more_.start();  // (else when it is shown)
                return;
            }
            const bool canEdit = editable_ && !jbool(a, "annotationIsExternal");
            card = new AnnotationCard(a, canEdit, container_);
            card->imageProvider = imageProvider;
            card->notesAvailable = [this] { return notesAvailable_; };
            connect(card, &AnnotationCard::activated, this, &AnnotationSidebar::activated);
            connect(card, &AnnotationCard::changed, this, &AnnotationSidebar::changed);
            connect(card, &AnnotationCard::deleted, this, &AnnotationSidebar::deleted);
            connect(card, &AnnotationCard::addToNote, this, &AnnotationSidebar::addToNote);
            connect(card, &AnnotationCard::referenceCopied, this, &AnnotationSidebar::referenceCopied);
            card->update(a, canEdit);
            cards_.insert(key, card);
            list_->insertWidget(index + 1, card);
            card->setVisible(passes(a));
        } else if (list_->indexOf(card) != index + 1) {
            list_->removeWidget(card);
            list_->insertWidget(index + 1, card);
        }
        card->setSelected(key == selected_);
        reached = reached || key == until;
        ++index;
    }
}

void AnnotationSidebar::makeCardsUntil(const QString& key)
{
    if (!cards_.contains(key) &&
        std::any_of(annotations_.begin(), annotations_.end(), [&](const Json& a) { return jqs(a, "key") == key; }))
        makeCards(0, 0, key);
}

void AnnotationSidebar::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    if (cards_.size() < (qsizetype)annotations_.size())
        more_.start();
}

void AnnotationSidebar::setSelected(const QString& key, bool scroll)
{
    if (auto* old = cards_.value(selected_))
        old->setSelected(false);
    selected_ = key;
    if (scroll)
        makeCardsUntil(key);
    if (auto* card = cards_.value(key)) {
        card->setSelected(true);
        if (scroll)
            scroll_->ensureWidgetVisible(card, 0, 40);
    }
}

void AnnotationSidebar::focusComment(const QString& key)
{
    makeCardsUntil(key);
    if (auto* card = cards_.value(key)) {
        scroll_->ensureWidgetVisible(card);
        card->focusComment();
    }
}

bool AnnotationSidebar::passes(const Json& d) const
{
    if (!colorFilter_.isEmpty() && jqs(d, "annotationColor").compare(colorFilter_, Qt::CaseInsensitive) != 0)
        return false;
    const auto q = normalize(ss(search_->text()));
    if (q.empty())
        return true;
    std::string hay = normalize(jstr(d, "annotationText") + " " + jstr(d, "annotationComment"));
    for (auto& t : d.value("tags", Json::array()))
        hay += " " + normalize(jstr(t, "tag"));
    return hay.find(q) != std::string::npos;
}

void AnnotationSidebar::applyFilter()
{
    for (auto* card : cards_)
        card->setVisible(passes(card->data()));
}

} // namespace on::gui
