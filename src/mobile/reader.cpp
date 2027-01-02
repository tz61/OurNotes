#include "mobile/reader.h"

#include <QClipboard>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QImageReader>
#include <QLineF>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QStandardPaths>
#include <QThreadPool>

#include <algorithm>
#include <numeric>
#include <cmath>

#include "core/hash.h"
#include "core/schema.h"
#include "gui/app_context.h"
#include "gui/annotation_lines.h"
#include "gui/common.h"
#include "gui/comment_sign.h"
#include "gui/math_text.h"
#include "gui/memory.h"
#include "gui/read_aloud.h"
#include "gui/sync_controller.h"
#include "gui/theme.h"
#include "mobile/share.h"
#ifdef Q_OS_IOS
#include "mobile/photo_picker.h"
#endif

namespace on::mobile {

using gui::AppContext;
using gui::jqs;
using gui::qs;
using gui::ss;

namespace {

constexpr qreal kGap = 10;           // between pages, points
constexpr qreal kNoteSize = 18;      // a note's icon
// What each reading of the file keeps of its fonts and pictures, to draw faster (bytes): for words and
// links; for the pages; for them small, and for a glance at where a link leads
constexpr size_t kTextCache = 16 << 20, kPageCache = 40 << 20, kSmallCache = 24 << 20;
constexpr const char* kToolNames[] = {"select", "highlight", "underline", "ink", "eraser", "text", "note", "picture"};
constexpr size_t kMaxEdits = 200;

QRectF toQ(const pdf::Rect& r) { return QRectF(QPointF(r.x0, r.y0), QPointF(r.x1, r.y1)).normalized(); }
pdf::Rect toP(const QRectF& r) { return {(float)r.left(), (float)r.top(), (float)r.right(), (float)r.bottom()}; }
pdf::Point toP(QPointF p) { return {(float)p.x(), (float)p.y()}; }
double r3(double v) { return std::round(v * 1000) / 1000; }

qreal toSegment(QPointF p, QPointF a, QPointF b)
{
    QPointF d = b - a;
    qreal l = d.x() * d.x() + d.y() * d.y();
    qreal t = l > 0 ? std::clamp(((p.x() - a.x()) * d.x() + (p.y() - a.y()) * d.y()) / l, 0.0, 1.0) : 0;
    QPointF q = p - (a + d * t);
    return std::hypot(q.x(), q.y());
}

} // namespace

// --- PageModel -----------------------------------------------------------------------------------

int PageModel::rowCount(const QModelIndex& parent) const { return parent.isValid() ? 0 : last_ - first_ + 1; }

QVariant PageModel::data(const QModelIndex& index, int role) const
{
    int page = first_ + index.row();
    if (!index.isValid() || page < 0 || page >= (int)places_.size())
        return {};
    auto& r = places_[page];
    switch (role) {
    case PageRole: return page;
    case XRole: return r.x();
    case YRole: return r.y();
    case WidthRole: return r.width();
    case HeightRole: return r.height();
    default: return {};
    }
}

QHash<int, QByteArray> PageModel::roleNames() const
{
    return {{PageRole, "page"}, {XRole, "pageX"}, {YRole, "pageY"}, {WidthRole, "pageWidth"}, {HeightRole, "pageHeight"}};
}

void PageModel::reset(std::vector<QRectF> places)
{
    beginResetModel();
    places_ = std::move(places);
    first_ = 0;
    last_ = -1;
    endResetModel();
}

void PageModel::setRange(int first, int last)
{
    if (first == first_ && last == last_)
        return;
    if (last_ < first_ || first > last_ || last < first_) {  // nothing in common
        beginResetModel();
        first_ = first;
        last_ = last;
        endResetModel();
        return;
    }
    if (first > first_) {
        beginRemoveRows({}, 0, first - first_ - 1);
        first_ = first;
        endRemoveRows();
    } else if (first < first_) {
        beginInsertRows({}, 0, first_ - first - 1);
        first_ = first;
        endInsertRows();
    }
    if (last < last_) {
        beginRemoveRows({}, last - first_ + 1, last_ - first_);
        last_ = last;
        endRemoveRows();
    } else if (last > last_) {
        beginInsertRows({}, last_ - first_ + 1, last - first_);
        last_ = last;
        endInsertRows();
    }
}

// --- opening ------------------------------------------------------------------------------------

Reader::Reader(QObject* parent) : QObject(parent), model_(this), main_(kPageCache), glance_(kSmallCache), glanceModel_(this)
{
    connect(&main_, &PageImages::changed, this, &Reader::pageChanged);
    connect(&glance_, &PageImages::changed, this, &Reader::glanceChanged);
    // What is not looked at for a while is let go
    auto later = [this](QTimer& timer, int ms, auto&& then) {
        timer.setSingleShot(true);
        timer.setInterval(ms);
        connect(&timer, &QTimer::timeout, this, then);
    };
    later(awayTimer_, 1500, [this] {
        main_.sleep();
        away_ = true;
        emit pageChanged(-1);
    });
    later(smallTimer_, 6000, [this] {
        smallRenderer_.reset();
        small_.clear();
        smallShown_ = {};
        emit smallChanged(-1);
        gui::releaseFreedMemory();
    });
    later(glanceTimer_, 6000, [this] {
        glance_.close();
        gui::releaseFreedMemory();
    });
    readAloud_ = new gui::ReadAloud(this);
    connect(readAloud_, &gui::ReadAloud::stateChanged, this, &Reader::voiceChanged);
    connect(readAloud_, &gui::ReadAloud::stateChanged, this, [this] {
        // (paused on the locked screen: the system stops the app in a moment, with what it holds then)
        if (behind_ && doc_ && readAloud_->state() != gui::ReadAloud::Reading) {
            doc_->releaseMemory();
            gui::releaseFreedMemory();
        }
    });
    connect(readAloud_, &gui::ReadAloud::moved, this, &Reader::spoken);
    connect(readAloud_, &gui::ReadAloud::speedChanged, this, &Reader::speedChanged);
    connect(readAloud_, &gui::ReadAloud::failed, this, &Reader::failed);
    connect(readAloud_, &gui::ReadAloud::switched, this, &Reader::failed);
    placeTimer_.setSingleShot(true);
    placeTimer_.setInterval(1500);
    connect(&placeTimer_, &QTimer::timeout, this, &Reader::sharePlace);
    if (auto* app = qobject_cast<QGuiApplication*>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
            if (state != Qt::ApplicationActive && placeTimer_.isActive())
                sharePlace();  // (the system may end it while it is away)
            behind_ = state == Qt::ApplicationSuspended;
            heard_ = -1;
            // (the system ends it the sooner the more it holds; the textures go with the window's
            // scene, see Session)
            if (state == Qt::ApplicationSuspended && doc_) {
                doc_->releaseMemory();
                main_.sleep();
                glance_.sleep();
                smallRenderer_.reset();
                small_.clear();
            } else if (state != Qt::ApplicationSuspended && doc_) {
                if (inSight_)
                    main_.wake();
                glance_.wake();
                if (smallShown_.width > 0 && !smallRenderer_)
                    showSmall(smallShown_.first, smallShown_.last, smallShown_.width);
            }
        });
    dark_ = gui::darkPdfPages();
    look_ = lookNow();
    // The brightness moves: the pages follow at once, as if seen through a veil (PageItem), and are
    // drawn for it when it rests
    toneTimer_.setSingleShot(true);
    toneTimer_.setInterval(160);
    connect(&toneTimer_, &QTimer::timeout, this, [this] {
        if (auto now = lookNow(); now != look_) {
            look_ = now;
            main_.setLook(look_);
            glance_.setLook(look_);
            if (smallShown_.width > 0)
                showSmall(smallShown_.first, smallShown_.last, smallShown_.width);
        }
    });
    if (auto* ctx = gui::AppContext::tryGet()) {
        connect(ctx, &gui::AppContext::pageToneChanged, &toneTimer_, qOverload<>(&QTimer::start));
        connect(ctx, &gui::AppContext::appearanceChanged, &toneTimer_, qOverload<>(&QTimer::start));
    }
    // a sync brought changes, or another part of the app made them
    reloadTimer_.setSingleShot(true);
    reloadTimer_.setInterval(50);
    connect(&reloadTimer_, &QTimer::timeout, this, &Reader::reload);
    connect(&AppContext::get(), &AppContext::changed, this,
            [this](qint64 lib, const QString& type, const QString&, const QStringList&) {
                if (doc_ && !changing_ && (lib == 0 || lib == libraryId_) && (type == "item" || type == "*"))
                    reloadTimer_.start();
            });
    connect(&findTimer_, &QTimer::timeout, this, [this] {
        // a page at a time, so that a long document does not hold up the screen
        if (!doc_ || findText_.isEmpty() || (int)findCounts_.size() != pageCount()) {
            findTimer_.stop();
            return;
        }
        auto places = [this](int page) {
            auto hits = findCounts_[page] == 0 ? std::vector<std::vector<pdf::Rect>>() : doc_->search(page, ss(findText_));
            hits.erase(std::remove_if(hits.begin(), hits.end(), [](auto& hit) { return hit.empty(); }), hits.end());
            findCounts_[page] = (int)hits.size();
            return hits;
        };
        if (findLeft_ < 0) {  // the place is found: how many there are, page by page
            while (findCounted_ < pageCount() && findCounts_[findCounted_] >= 0)
                ++findCounted_;
            if (findCounted_ < pageCount())
                places(findCounted_);
            else
                findTimer_.stop();
            sayFound();
            return;
        }
        auto hits = places(findPage_);
        int n = (int)hits.size();
        int next = findHit_ == -1 ? (findBackwards_ ? n - 1 : 0) : findHit_ + (findBackwards_ ? -1 : 1);
        if (next >= 0 && next < n) {
            findLeft_ = -1;
            findHit_ = next;
            QRectF r;
            for (auto& part : hits[next])
                r = r.united(toQ(part));
            foundPlace_ = onDocument(findPage_, r);
            sayFound();
            emit findChanged();
            emit goTo(foundPlace_.top());
            return;
        }
        findHit_ = -1;
        if (--findLeft_ < 0) {
            findTimer_.stop();
            foundPlace_ = {};
            findStatus_ = tr("Not found");
            emit findChanged();
            return;
        }
        findPage_ = (findPage_ + (findBackwards_ ? pageCount() - 1 : 1)) % pageCount();
    });
}

Reader::~Reader() { close(); }

// The page read, as the desktop's reader keeps it for the user's other computers
void Reader::sharePlace()
{
    placeTimer_.stop();
    if (placePage_ >= 0 && doc_)
        AppContext::get().library().setSetting(libraryId_, kPagePlacePrefix + ss(key_), placePage_);
    placePage_ = -1;
}

void Reader::close()
{
    ++opening_;  // (one on its way is not wanted any more)
    readAloud_->setDocument(nullptr);
    if (placeTimer_.isActive())
        sharePlace();
    findTimer_.stop();
    awayTimer_.stop();
    smallTimer_.stop();
    glanceTimer_.stop();
    main_.close();
    glance_.close();
    away_ = false;
    smallRenderer_.reset();
    small_.clear();
    smallShown_ = {};
    model_.reset({});
    glanceModel_.reset({});
    places_.clear();
    anns_.clear();
    pictures_.clear();
    edits_.clear();
    undone_ = 0;
    doc_.reset();
}

// The file is opened, and its pages measured, on a thread: the page this is shown on slides in
// meanwhile. Then `opened`.
void Reader::open(qint64 libraryId, const QString& key)
{
    close();
    clearFind();  // (another file, or this one replaced: its places are others)
    libraryId_ = libraryId;
    key_ = key;
    error_.clear();
    auto& lib = AppContext::get().library();
    fs::path file;
    try {
        auto att = lib.item(libraryId, ss(key));
        if (!att)
            throw Error("This file is no longer in the library.");
        auto parent = lib.item(libraryId, jstr(*att, "parentItem"));
        title_ = parent ? jqs(*parent, "title") : jqs(*att, "title");
        item_ = parent ? jqs(*parent, "key") : QString();
        file = lib.attachmentFile(libraryId, *att);
    } catch (const std::exception& e) {
        error_ = qs(e.what());
        emit opened();
        return;
    }
    struct Opening {
        std::unique_ptr<pdf::Document> doc;
        std::vector<QSizeF> sizes;
        QString error;
    };
    auto o = std::make_shared<Opening>();
    QThreadPool::globalInstance()->start([self = QPointer<Reader>(this), o, file, turn = ++opening_] {
        try {
            o->doc = pdf::Document::open(file, kTextCache);
            if (o->doc->needsPassword())
                throw Error("This PDF needs a password; open it on a computer.");
            if (o->doc->pageCount() < 1)
                throw Error("This PDF has no pages: the file is damaged.");
            for (int i = 0; i < o->doc->pageCount(); ++i) {
                auto s = o->doc->pageSize(i);
                o->sizes.emplace_back(s.width, s.height);
            }
        } catch (const std::exception& e) {
            o->doc.reset();
            o->error = qs(e.what());
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, o, turn] {
            if (self && self->opening_ == turn)
                self->receive(std::move(o->doc), o->sizes, o->error);
        }, Qt::QueuedConnection);
    });
}

void Reader::receive(std::unique_ptr<pdf::Document> doc, const std::vector<QSizeF>& sizes, const QString& error)
{
    try {
        if (!doc)
            throw Error(ss(error));
        doc_ = std::move(doc);
        editable_ = AppContext::get().editable(libraryId_);
        qreal width = 0, y = 0;
        for (auto& s : sizes)
            width = std::max<qreal>(width, s.width());
        for (auto& s : sizes) {
            places_.emplace_back(QPointF((width - s.width()) / 2, y), s);
            y += s.height() + kGap;
        }
        size_ = {width, std::max<qreal>(0, y - kGap)};
        model_.reset(places_);
        glanceModel_.reset(places_);
        main_.open(doc_->path(), &places_);
        glance_.open(doc_->path(), &places_);
        main_.setLook(look_);
        glance_.setLook(look_);
        readAloud_->setDocument(doc_.get());
        readAloud_->setTitle(title_);
        const auto speed = AppContext::get().library().readerState(ss(key_)).value("readAloudSpeed", Json());
        readAloud_->setOwnSpeed(speed.is_number() ? std::optional<double>(speed.get<double>()) : std::nullopt);
        importEmbedded();
        reload();
    } catch (const std::exception& e) {
        close();
        error_ = qs(e.what());
    }
    emit opened();
    emit undoChanged();
}

// The annotations kept in the file itself, once (as the desktop's reader does: they are not
// drawn with the pages).
void Reader::importEmbedded()
{
    auto& lib = AppContext::get().library();
    auto att = lib.item(libraryId_, ss(key_));
    if (!att || !editable_)
        return;
    auto marker = "embeddedAnnotations_" + ss(key_);
    auto md5 = jstr(*att, "md5");
    if (!md5.empty() && lib.setting(libraryId_, marker) == Json(md5))
        return;
    std::vector<Json> found;
    try {
        found = doc_->embeddedAnnotations();
    } catch (const std::exception&) {
        return;
    }
    std::set<std::string> known;
    for (auto& e : lib.annotations(libraryId_, ss(key_)))
        known.insert(pdf::annotationSignature(e));
    Library::BatchGuard batch(lib);
    for (auto& a : found) {
        if (known.count(pdf::annotationSignature(a)))
            continue;
        a["parentItem"] = ss(key_);
        lib.createItem(libraryId_, a);
    }
    if (!md5.empty())
        lib.setSetting(libraryId_, marker, md5);
}

QVariantMap Reader::lastPlace() const
{
    if (!doc_ || places_.empty())
        return {};
    auto& lib = AppContext::get().library();
    auto state = lib.readerState(ss(key_));
    // (read further on another computer: the page there)
    auto shared = lib.setting(libraryId_, kPagePlacePrefix + ss(key_));
    if (shared.is_number_integer() && state.value("pageIndex", Json()) != shared)
        state = Json{{"pageIndex", shared}};
    auto index = state.value("pageIndex", Json()), top = state.value("top", Json());
    int page = index.is_number_integer() ? std::clamp(index.get<int>(), 0, pageCount() - 1) : 0;
    qreal y = 0;
    if (top.is_number())
        y = std::clamp<qreal>(doc_->pdfToPage(page, pdf::Point{0, top.get<float>()}).y, -places_[page].height(), places_[page].height());
    return {{"page", page}, {"y", std::max<qreal>(0, places_[page].top() + y)}};
}

void Reader::savePlace(qreal y, int page)
{
    if (!doc_ || page < 0 || page >= pageCount())
        return;
    auto& lib = AppContext::get().library();
    // (the zoom is left as it is: a computer's, whose screen is another)
    auto state = lib.readerState(ss(key_));
    state["pageIndex"] = page;
    state["top"] = r3(doc_->pageToPdf(page, pdf::Point{0, (float)(y - places_[page].top())}).y);
    if (!state.contains("left"))
        state["left"] = 0;
    if (!state.contains("scale"))
        state["scale"] = "page-width";
    lib.setReaderState(ss(key_), state);
    if (page != placePage_) {
        placePage_ = page;
        placeTimer_.start();
    }
}

gui::PageLook Reader::lookNow() const
{
    gui::PageLook look;
    look.dark = dark_;
    look.tone = gui::pageTone(dark_);
    look.adapt = gui::adaptPageColors();
    look.links = gui::highlightPdfLinks();
    look.dimPictures = true;
    return look;
}

std::vector<QRectF> Reader::photosOf(int page) const { return main_.photos(page); }

int Reader::toneOf(int page, bool small, bool detail) const
{
    if (!small)
        return main_.tone(page, detail);
    auto it = small_.find(page);
    return it == small_.end() ? gui::pageTone(dark_) : it->second.look.tone;
}

void Reader::setDark(bool dark)
{
    if (dark == dark_)
        return;
    dark_ = dark;
    gui::setDarkPdfPages(dark);
    look_ = lookNow();
    small_.clear();
    for (auto* images : {&main_, &glance_}) {
        images->setLook(look_);
        images->forget();
    }
    emit darkChanged();
    emit pageChanged(-1);
    emit smallChanged(-1);
}

void Reader::setTool(Tool tool)
{
    if (tool == tool_)
        return;
    cancel();
    tool_ = tool;
    clearSelection();
    if (tool != Select)
        select({});
    emit toolChanged();
    emit colorChanged();
}

QStringList Reader::colors() const
{
    QStringList out;
    for (auto& c : schema::kAnnotationColors)
        out << c.hex;
    return out;
}

QString Reader::color() const { return colorOf(tool_); }

QString Reader::colorOf(Tool tool) const
{
    // (what is read by itself, a line or words, not in yellow)
    const char* first = tool == Text || tool == Underline ? "#ff6666" : tool == Ink ? "#2ea8e5" : "#ffd400";
    return qs(AppContext::get().config().get(std::string("/mobile/colors/") + kToolNames[tool], first).get<std::string>());
}

void Reader::setColor(const QString& color)
{
    if (color == this->color() || !QColor(color).isValid())
        return;
    auto& config = AppContext::get().config();
    config.set(std::string("/mobile/colors/") + kToolNames[tool_], ss(color));
    config.save();
    emit colorChanged();
}

qreal Reader::strokeWidth() const
{
    auto w = AppContext::get().config().get("/mobile/penWidth", 2.0);
    return schema::lineWidthNearest(w.is_number() ? w.get<double>() : schema::kUsualLineWidth).width;
}

void Reader::setStrokeWidth(qreal width)
{
    if (width == strokeWidth())
        return;
    auto& config = AppContext::get().config();
    config.set("/mobile/penWidth", width);
    config.save();
    emit colorChanged();
}

QString Reader::inkMode() const
{
    auto v = AppContext::get().config().get("/mobile/inkMode", "freehand");
    return gui::inkModeName(gui::inkModeNamed(v.is_string() ? qs(v.get<std::string>()) : QString()));
}

void Reader::setInkMode(const QString& mode)
{
    auto name = gui::inkModeName(gui::inkModeNamed(mode));
    if (name == inkMode())
        return;
    auto& config = AppContext::get().config();
    config.set("/mobile/inkMode", ss(name));
    config.save();
    emit inkModeChanged();
}

std::vector<QPolygonF> Reader::previewStrokes() const
{
    if (stroke_.isEmpty())
        return {};
    auto mode = gui::inkModeNamed(inkMode());
    if (mode == gui::InkMode::Freehand || stroke_.size() < 2 || dragPage_ < 0)
        return {stroke_};
    auto& paper = places_[dragPage_];
    QPointF from = onPage(dragPage_, stroke_.first()), to = onPage(dragPage_, stroke_.last());
    std::vector<QPolygonF> out;
    for (auto& path : gui::inkShape(mode, from, to, strokeWidth())) {
        QPolygonF line;
        for (auto& pt : path)
            line << pt + paper.topLeft();
        out.push_back(line);
    }
    return out;
}

// --- pages ----------------------------------------------------------------------------------------

int Reader::pageAt(qreal y) const
{
    auto it = std::upper_bound(places_.begin(), places_.end(), y, [](qreal v, const QRectF& r) { return v < r.top(); });
    return std::max(0, int(it - places_.begin()) - 1);
}

qreal Reader::pageTop(int page) const
{
    return places_.empty() ? 0 : places_[std::clamp(page, 0, pageCount() - 1)].top();
}

QString Reader::pageLabel(int page) const
{
    return doc_ && page >= 0 && page < pageCount() ? qs(doc_->pageLabel(page)) : QString();
}

int Reader::pageOf(const QString& label) const
{
    if (!doc_ || label.isEmpty())
        return -1;
    for (int i = 0; i < pageCount(); ++i)
        if (pageLabel(i).compare(label, Qt::CaseInsensitive) == 0)
            return i;
    bool ok = false;
    int n = label.toInt(&ok);
    return ok && n >= 1 && n <= pageCount() ? n - 1 : -1;
}

void Reader::show(const QRectF& view, qreal scale, bool settled)
{
    if (!doc_ || view.isEmpty() || scale <= 0)
        return;
    main_.show(view, scale, settled);
    model_.setRange(main_.first(), main_.last());
}

void Reader::setInSight(bool on)
{
    if (on == inSight_)
        return;
    inSight_ = on;
    awayTimer_.stop();
    if (!on) {
        awayTimer_.start();
    } else if (away_ || main_.asleep()) {
        away_ = false;
        main_.wake();
        emit pageChanged(-1);  // (their textures, from what was put away: at once)
    }
    emit inSightChanged();
}

// Whether something is drawn on a page (none: its image is shown as it is, not copied)
bool Reader::marked(int page) const
{
    return std::any_of(anns_.begin(), anns_.end(), [&](auto& a) {
        return a.page == page || (a.page == page - 1 && !a.nextRects.empty());
    });
}

// With the annotations drawn on it
QImage Reader::annotated(QImage image, int page, const QRectF& part)
{
    if (image.isNull() || !marked(page))
        return image;
    QPainter painter(&image);
    const qreal scale = image.width() / (part.isNull() ? places_[page].width() : part.width());
    painter.translate(-part.topLeft() * scale);
    paint(painter, page, scale);
    return image;
}

QImage Reader::pageImage(int page) { return annotated(main_.whole(page), page); }

void Reader::showSmall(int first, int last, int width)
{
    if (!doc_ || places_.empty() || width <= 0)
        return;
    first = std::clamp(first, 0, pageCount() - 1);
    last = std::clamp(last, first, pageCount() - 1);
    smallTimer_.stop();
    smallShown_ = {first, last, width};
    if (!smallRenderer_) {  // (its own thread: it does not hold up the pages read)
        smallRenderer_ = std::make_unique<PageRenderer>(doc_->path(), kSmallCache);
        connect(smallRenderer_.get(), &PageRenderer::rendered, this, [this](const PageRenderer::Request& r, const QImage& image) {
            if (r.look.dark != dark_)
                return;
            small_[r.page] = {HeldImage(image, r.packed), image.width(), r.look};
            emit smallChanged(r.page);
        });
    }
    // Those a screen or two away are kept, no more (a book has a thousand)
    for (auto it = small_.begin(); it != small_.end();)
        it = it->first < first - 30 || it->first > last + 30 ? small_.erase(it) : std::next(it);
    std::deque<PageRenderer::Request> wanted;
    auto want = [&](int page) {
        if (page < 0 || page >= pageCount())
            return;
        auto it = small_.find(page);  // (one of another width: before the device was turned)
        if (it == small_.end() || std::abs(it->second.width - width) > 2 || it->second.look != look_)
            wanted.push_back({page, width / places_[page].width(), {}, look_});
    };
    for (int i = first; i <= last; ++i)
        want(i);
    for (int i = 1; i <= 12; ++i) {
        want(last + i);
        want(first - i);
    }
    smallRenderer_->setQueue(std::move(wanted));
}

void Reader::hideSmall()
{
    if (smallShown_.width > 0)
        smallTimer_.start();
}

QImage Reader::smallImage(int page)
{
    auto it = small_.find(page);
    return it == small_.end() ? QImage() : annotated(it->second.image.take(), page);
}

void Reader::showGlance(const QRectF& view, qreal scale, bool settled)
{
    if (!doc_ || view.isEmpty() || scale <= 0)
        return;
    if (glanceTimer_.isActive() || glanceModel_.last() < glanceModel_.first()) {
        glanceTimer_.stop();
        if (!glance_.isOpen())
            glance_.open(doc_->path(), &places_);
        glance_.setLook(look_);
    }
    glance_.show(view, scale, settled);
    glanceModel_.setRange(glance_.first(), glance_.last());
}

void Reader::hideGlance()
{
    if (!glance_.isOpen())
        return;
    glanceModel_.setRange(0, -1);
    glance_.hide();
    glanceTimer_.start();
}

QImage Reader::glanceImage(int page) { return annotated(glance_.whole(page), page); }

QImage Reader::detailImage(int page, QRectF* place, bool glance)
{
    auto image = (glance ? glance_ : main_).part(page, place);
    return image.isNull() ? image : annotated(std::move(image), page, *place);
}

qint64 Reader::imageBytes() const
{
    qint64 sum = main_.bytes() + glance_.bytes();
    for (auto& [n, small] : small_)
        sum += small.image.bytes();
    return sum;
}

void Reader::redraw(int page)
{
    emit pageChanged(page);
    emit smallChanged(page);
}

QPointF Reader::onPage(int page, QPointF at) const
{
    auto& r = places_[page];
    return {std::clamp(at.x() - r.left(), 0.0, r.width()), std::clamp(at.y() - r.top(), 0.0, r.height())};
}

QRectF Reader::onDocument(int page, const QRectF& r) const
{
    return page >= 0 && page < pageCount() ? r.translated(places_[page].topLeft()) : QRectF();
}

// As the desktop's PdfView draws them.
void Reader::paint(QPainter& p, int page, qreal scale)
{
    p.setRenderHint(QPainter::Antialiasing);
    p.setRenderHint(QPainter::SmoothPixmapTransform);
    auto at = [&](const QRectF& r) { return QRectF(r.topLeft() * scale, r.size() * scale); };
    for (auto& a : anns_) {
        bool onNext = a.page == page - 1 && !a.nextRects.empty();
        if (a.page != page && !onNext)
            continue;
        QColor c = a.color;
        if (a.type == "highlight" || a.type == "underline") {
            for (auto& r : onNext ? a.nextRects : a.rects) {
                QRectF v = at(r);
                if (a.type == "highlight") {
                    QColor light = c;
                    light.setAlphaF(0.42f);
                    p.setCompositionMode(dark_ ? QPainter::CompositionMode_Screen : QPainter::CompositionMode_Multiply);
                    p.fillRect(v, light);
                    p.setCompositionMode(QPainter::CompositionMode_SourceOver);
                } else {
                    p.fillRect(gui::underlinePlace(v, a.width), c);
                }
            }
        } else if (a.type == "note") {
            QRectF v = at(a.bounds);
            qreal fold = v.width() * 0.3;
            QPolygonF sheet{v.topLeft(), v.topRight(), {v.right(), v.bottom() - fold}, {v.right() - fold, v.bottom()},
                            v.bottomLeft()};
            p.setPen(QPen(c.darker(140), std::max(1.0, scale / 2)));
            p.setBrush(c);
            p.drawPolygon(sheet);
            p.setBrush(c.darker(125));
            p.drawPolygon(QPolygonF{{v.right(), v.bottom() - fold}, {v.right() - fold, v.bottom() - fold},
                                    {v.right() - fold, v.bottom()}});
        } else if (a.type == "text") {
            QFont f = QGuiApplication::font();
            f.setPixelSize(std::max(4, int(a.fontSize * scale)));
            gui::drawBoxText(&p, at(a.bounds), a.comment, f, c, 1);
        } else if (a.picture) {
            auto image = pictureOf(a);
            QRectF v = at(a.bounds);
            if (image.isNull()) {
                p.setPen(QPen(QColor(128, 128, 128), 1, Qt::DashLine));
                p.setBrush(QColor(128, 128, 128, 40));
                p.drawRect(v);
                continue;
            }
            QSizeF s = QSizeF(image.size()).scaled(v.size(), Qt::KeepAspectRatio);
            p.drawImage(QRectF(v.center() - QPointF(s.width() / 2, s.height() / 2), s), image);
        } else if (a.type == "image") {
            p.setPen(QPen(c, gui::areaLine(a.width, scale)));
            p.setBrush(Qt::NoBrush);
            p.drawRect(at(a.bounds));
        } else if (a.type == "ink") {
            p.setBrush(Qt::NoBrush);
            p.setPen(QPen(c, std::max(1.0, a.width * scale), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            auto erased = erased_.find(a.key);
            for (auto& path : erased != erased_.end() ? erased->second : a.paths) {
                QPolygonF line;
                for (auto& pt : path)
                    line << pt * scale;
                p.drawPolyline(line);
            }
        }
        if (QRectF b = onNext ? QRectF() : badge(a); !b.isNull())
            gui::drawCommentSign(p, at(b), c);
    }
}

QRectF Reader::badge(const Ann& a) const
{
    if (a.comment.isEmpty() || a.type == "note" || a.type == "text" || a.page < 0 || a.page >= pageCount())
        return {};
    if (auto it = badges_.find(a.key); it != badges_.end())
        return it->second;
    QRectF b = gui::commentSignPlace(doc_.get(), a.page, a.bounds, a.rects, places_[a.page].size());
    for (auto& other : anns_)  // (two about one line: under each other)
        if (auto it = badges_.find(other.key); it != badges_.end() && other.page == a.page && it->second.intersects(b))
            b.moveTop(it->second.bottom() + 1);
    return badges_[a.key] = b;
}

QRectF Reader::columnAt(qreal x, qreal y) const
{
    if (!doc_ || places_.empty())
        return {};
    const int page = pageAt(y);
    const QPointF pt = onPage(page, {x, y});
    try {
        if (const auto c = doc_->text(page).column(toP(pt)); c.width() > 0)
            return onDocument(page, {c.x0, pt.y(), c.width(), 0});
    } catch (const std::exception&) {
    }
    return {};
}

QRectF Reader::textSpan() const
{
    if (!doc_ || places_.empty())
        return {};
    const int pages = pageCount(), looked = std::min(pages, 8);
    std::vector<std::pair<qreal, qreal>> spans;
    for (int n = 0; n < looked; ++n) {
        const int page = looked < 2 ? 0 : int(qint64(n) * (pages - 1) / (looked - 1));
        qreal left = 1e9, right = -1e9;
        try {
            for (auto& l : doc_->text(page).lines)
                if (QRectF r = toQ(l.box); !l.vertical && r.width() > 60) {
                    left = std::min(left, r.left() + places_[page].left());
                    right = std::max(right, r.right() + places_[page].left());
                }
        } catch (const std::exception&) {
        }
        if (right - left > 100)
            spans.emplace_back(left, right);
    }
    if (spans.empty())
        return {};
    // (odd and even pages have their text at other places: both; a page that is unlike all others: not that)
    std::vector<qreal> lefts, rights;
    for (auto& [l, r] : spans) {
        lefts.push_back(l);
        rights.push_back(r);
    }
    std::sort(lefts.begin(), lefts.end());
    std::sort(rights.begin(), rights.end());
    const size_t odd = spans.size() > 4 ? 1 : 0;
    const qreal left = lefts[odd], right = rights[rights.size() - 1 - odd];
    return {left, 0, right - left, 0};
}

QImage Reader::pictureOf(const Ann& a)
{
    auto it = pictures_.find(a.key);
    if (it != pictures_.end())
        return it->second;
    auto& ctx = AppContext::get();
    auto& lib = ctx.library();
    auto picture = lib.annotationPicture(libraryId_, a.data);
    if (!picture)
        return {};
    if (lib.attachmentFileExists(libraryId_, *picture)) {
        QImageReader reader(gui::qpath(lib.attachmentFile(libraryId_, *picture)));
        reader.setDecideFormatFromContent(true);
        reader.setAutoTransform(true);
        return pictures_[a.key] = reader.read();
    }
    auto key = jstr(*picture, "key");
    if (ctx.config().activeTarget() && picturesAsked_.insert(qs(key)).second)
        gui::SyncController::downloadFiles(libraryId_, {key}, this,
                                           [this](const std::map<std::string, std::string>&) { redraw(-1); });
    return {};
}

// --- annotations -----------------------------------------------------------------------------------

Reader::Ann Reader::view(const Json& data) const
{
    Ann v;
    v.key = jqs(data, "key");
    v.data = data;
    v.type = jqs(data, "annotationType");
    v.color = QColor(jqs(data, "annotationColor"));
    if (!v.color.isValid())
        v.color = QColor("#ffd400");
    v.comment = jqs(data, "annotationComment");
    v.external = jbool(data, "annotationIsExternal");
    v.picture = v.type == "image" && !jstr(data, "annotationPicture").empty();
    auto pos = data.value("annotationPosition", Json::object());
    if (pos.is_string())
        pos = Json::parse(pos.get<std::string>(), nullptr, false);
    if (!pos.is_object())
        return v;
    int page = (int)jint(pos, "pageIndex", -1);
    if (page < 0 || page >= pageCount())
        return v;
    auto number = [](const Json& j, const char* key, qreal def) {
        auto it = j.find(key);
        return it != j.end() && it->is_number() ? it->get<double>() : def;
    };
    v.page = page;
    v.width = schema::lineWidthOf(data);
    v.fontSize = number(pos, "fontSize", 12);
    auto rects = [&](const char* name, int on) {
        std::vector<QRectF> out;
        auto it = pos.find(name);
        if (it == pos.end() || !it->is_array() || on >= pageCount())
            return out;
        for (auto& r : *it)
            if (r.is_array() && r.size() == 4 && std::all_of(r.begin(), r.end(), [](auto& n) { return n.is_number(); }))
                out.push_back(toQ(doc_->pdfToPage(on, pdf::Rect{r[0].template get<float>(), r[1].template get<float>(),
                                                                r[2].template get<float>(), r[3].template get<float>()})));
        return out;
    };
    v.rects = rects("rects", page);
    v.nextRects = rects("nextPageRects", page + 1);
    for (auto& r : v.rects)
        v.bounds = v.bounds.isNull() ? r : v.bounds.united(r);
    if (auto it = pos.find("paths"); it != pos.end() && it->is_array())
        for (auto& path : *it) {
            QPolygonF line;
            for (size_t i = 0; path.is_array() && i + 1 < path.size(); i += 2) {
                if (!path[i].is_number() || !path[i + 1].is_number())
                    continue;
                auto pt = doc_->pdfToPage(page, pdf::Point{path[i].get<float>(), path[i + 1].get<float>()});
                line << QPointF(pt.x, pt.y);
            }
            if (line.isEmpty())
                continue;
            auto b = line.boundingRect().adjusted(-v.width, -v.width, v.width, v.width);
            v.bounds = v.bounds.isNull() ? b : v.bounds.united(b);
            v.paths.push_back(std::move(line));
        }
    if (v.type == "note" && !v.rects.empty())
        v.bounds = QRectF(v.rects[0].topLeft(), QSizeF(kNoteSize, kNoteSize));
    if (v.type == "text" && !v.external)  // as high as its text at least
        v.bounds.setHeight(std::max(v.bounds.height(), gui::boxTextHeight(v.comment, QGuiApplication::font(), v.fontSize, v.bounds.width())));
    return v;
}

void Reader::reload()
{
    if (!doc_)
        return;
    auto now = AppContext::get().library().annotations(libraryId_, ss(key_));
    if (now.size() == anns_.size() &&
        std::equal(now.begin(), now.end(), anns_.begin(), [](const Json& a, const Ann& b) { return a == b.data; }))
        return;
    anns_.clear();
    badges_.clear();
    for (auto& a : now)
        anns_.push_back(view(a));
    if (!selected_.isEmpty() && !ann(selected_))
        selected_.clear();
    emit selectedChanged();
    emit annotationsChanged();
    redraw(-1);
}

const Reader::Ann* Reader::ann(const QString& key) const
{
    for (auto& a : anns_)
        if (a.key == key)
            return &a;
    return nullptr;
}

const Reader::Ann* Reader::annotationAt(int page, QPointF pt, qreal reach) const
{
    for (auto& a : anns_)
        if (a.page == page)
            if (QRectF b = badge(a); !b.isNull() && b.adjusted(-reach / 2, -reach / 3, reach / 2, reach / 3).contains(pt))
                return &a;
    const Ann* text = nullptr;
    const Ann* area = nullptr;  // one whose line is near: after what is right there
    qreal nearest = 0;
    for (auto it = anns_.rbegin(); it != anns_.rend(); ++it) {
        auto& a = *it;
        // (an underline by its line, as near as a finger comes; the words over it are the page's)
        auto on = [&](const std::vector<QRectF>& rects) {
            return std::any_of(rects.begin(), rects.end(), [&](const QRectF& r) {
                return a.type == "underline" ? gui::onUnderline(r, pt, a.width, reach) : r.contains(pt);
            });
        };
        if (a.page == page - 1 && !text && on(a.nextRects))
            text = &a;
        if (a.page != page)
            continue;
        if (a.isArea()) {  // (by its line: what is inside is the page's)
            if (!gui::onLine(a.bounds, pt, reach, reach))
                continue;
            const qreal away = gui::awayFromLine(a.bounds, pt);
            if (away <= std::max(reach / 4, gui::areaLine(a.width, 1) / 2))
                return &a;
            if (!area || away < nearest) {
                area = &a;
                nearest = away;
            }
        } else if (a.type == "note" || a.type == "text" || a.type == "image") {
            qreal m = a.type == "note" ? reach : 2;
            if (a.bounds.adjusted(-m, -m, m, m).contains(pt))
                return &a;
        } else if (a.type == "ink") {
            for (auto& path : a.paths)
                for (int i = 1; i < path.size(); ++i)
                    if (toSegment(pt, path[i - 1], path[i]) < a.width + reach / 2)
                        return &a;
        } else if (!text && on(a.rects)) {
            text = &a;
        }
    }
    return text ? text : area;
}

Json Reader::newAnnotation(const char* type, int page, int offset, qreal top) const
{
    return Json{{"key", newKey()},
                {"itemType", "annotation"},
                {"parentItem", ss(key_)},
                {"annotationType", type},
                {"annotationText", ""},
                {"annotationComment", ""},
                {"annotationColor", ss(color())},
                {"annotationPageLabel", doc_->pageLabel(page)},
                {"annotationSortIndex", pdf::sortIndex(page, std::max(0, offset), (float)top)},
                {"tags", Json::array()}};
}

Json Reader::position(int page, const std::vector<QRectF>& rects) const
{
    Json out = Json::array();
    for (auto& r : rects) {
        auto pr = doc_->pageToPdf(page, toP(r));
        out.push_back({r3(pr.x0), r3(pr.y0), r3(pr.x1), r3(pr.y1)});
    }
    return Json{{"pageIndex", page}, {"rects", out}};
}

Json Reader::moved(const Ann& a, const QRectF& to) const
{
    Json data = a.data;
    auto pos = data.value("annotationPosition", Json::object());
    if (pos.is_string())
        pos = Json::parse(pos.get<std::string>(), nullptr, false);
    if (a.type == "ink") {
        QPointF by = to.topLeft() - a.bounds.topLeft();
        Json paths = Json::array();
        for (auto& path : a.paths) {
            Json line = Json::array();
            for (auto& pt : path) {
                auto pp = doc_->pageToPdf(a.page, toP(pt + by));
                line.push_back(r3(pp.x));
                line.push_back(r3(pp.y));
            }
            paths.push_back(line);
        }
        pos["paths"] = paths;
    } else {
        pos["rects"] = position(a.page, {to})["rects"];
    }
    data["annotationPosition"] = pos;
    data["annotationSortIndex"] = pdf::sortIndex(a.page, 0, (float)to.top());
    return data;
}

void Reader::apply(const Edit& e, bool back)
{
    auto& lib = AppContext::get().library();
    auto& from = back ? e.after : e.before;
    auto& to = back ? e.before : e.after;
    changing_ = true;
    try {
        if (to) {
            auto picture = jstr(*to, "annotationPicture");
            if (!from && !picture.empty() && !e.picture.empty() && !lib.item(libraryId_, picture))
                lib.storeAnnotationPicture(libraryId_, ss(key_), e.picture, e.pictureName, picture);
            if (from || lib.item(libraryId_, jstr(*to, "key")))
                lib.saveItem(libraryId_, *to);
            else
                lib.createItem(libraryId_, *to);
        } else if (from) {
            lib.eraseItems(libraryId_, {jstr(*from, "key")});
            pictures_.erase(jqs(*from, "key"));
        }
    } catch (const std::exception& err) {
        emit failed(qs(err.what()));
    }
    changing_ = false;
    reload();
}

void Reader::edit(std::optional<Json> before, std::optional<Json> after, const gui::PictureFile& picture)
{
    if (!editable_)
        return;
    Edit e{std::move(before), std::move(after), picture.bytes.toStdString(), ss(picture.filename), group_};
    if (e.before && e.picture.empty()) {  // deleted: its picture kept, to bring it back
        auto& lib = AppContext::get().library();
        if (auto p = lib.annotationPicture(libraryId_, *e.before); p && lib.attachmentFileExists(libraryId_, *p)) {
            try {
                e.picture = readFile(lib.attachmentFile(libraryId_, *p));
                e.pictureName = jstr(*p, "filename");
            } catch (const std::exception&) {
            }
        }
    }
    apply(e, false);
    edits_.resize(edits_.size() - undone_);
    undone_ = 0;
    edits_.push_back(std::move(e));
    if (edits_.size() > kMaxEdits)
        edits_.erase(edits_.begin());
    emit undoChanged();
}

void Reader::undo()
{
    if (!canUndo())
        return;
    int group = edits_[edits_.size() - 1 - undone_].group;
    while (canUndo() && edits_[edits_.size() - 1 - undone_].group == group)
        apply(edits_[edits_.size() - 1 - undone_++], true);
    emit undoChanged();
}

void Reader::redo()
{
    if (!canRedo())
        return;
    int group = edits_[edits_.size() - undone_].group;
    while (canRedo() && edits_[edits_.size() - undone_].group == group)
        apply(edits_[edits_.size() - undone_--], false);
    emit undoChanged();
}

// --- a finger or pen --------------------------------------------------------------------------------

bool Reader::begin(qreal x, qreal y, qreal reach)
{
    if (!doc_ || places_.empty())
        return false;
    cancel();
    reach_ = reach;
    QPointF at(x, y);
    int page = pageAt(y);
    if (auto* a = tool_ == Select ? ann(selected_) : nullptr; a && a->page >= 0)
        page = a->page;  // (its box may reach beside its page)
    else if (!places_[page].adjusted(-reach, -reach, reach, reach).contains(at))
        return false;
    QPointF pt = onPage(page, at);
    if (tool_ == Select) {
        auto* a = ann(selected_);
        if (!a || a->page != page || a->external || !editable_ || a->type == "highlight" || a->type == "underline")
            return false;
        pt = at - places_[page].topLeft();  // (also beside the page)
        QPointF corner = a->bounds.bottomRight() - pt;
        bool sized = a->type == "text" || a->type == "image";
        if (sized && std::hypot(corner.x(), corner.y()) < reach)
            drag_ = Drag::Resizing;
        else if (a->isArea() ? gui::onLine(a->bounds, pt, reach * 0.75, reach * 0.75)  // (inside, the page is scrolled)
                             : a->bounds.adjusted(-reach / 2, -reach / 2, reach / 2, reach / 2).contains(pt))
            drag_ = Drag::Moving;
        else
            return false;
        dragFrom_ = a->bounds;
        dragFrame_ = onDocument(page, a->bounds);
        emit dragChanged();
    } else if (!editable_) {
        return false;
    } else if (tool_ == Highlight || tool_ == Underline) {
        int c = doc_->text(page).hitTest(toP(pt), true);
        if (c < 0)
            return false;
        drag_ = Drag::Marking;
        selection_ = {page, c, c};
        emit selectionChanged();
    } else if (tool_ == Ink) {
        drag_ = Drag::Ink;
        stroke_ = QPolygonF{at};
        emit strokeChanged();
    } else if (tool_ == Eraser) {
        drag_ = Drag::Erasing;
        dragPage_ = page;
        eraseAt(at);
    } else {
        return false;  // (a tap's: text, note, picture)
    }
    dragPage_ = page;
    dragStart_ = at;
    return true;
}

void Reader::move(qreal x, qreal y)
{
    if (drag_ == Drag::None)
        return;
    QPointF at(x, y), pt = onPage(dragPage_, at);
    auto& paper = places_[dragPage_];
    switch (drag_) {
    case Drag::Marking: {
        int from = doc_->text(dragPage_).hitTest(toP(onPage(dragPage_, dragStart_)), true);
        int c = doc_->text(dragPage_).hitTest(toP(pt), true);
        if (c >= 0 && from >= 0) {
            selection_ = {dragPage_, std::min(from, c), std::max(from, c)};
            emit selectionChanged();
        }
        break;
    }
    case Drag::Ink: {
        QPointF p = pt + paper.topLeft();
        if (gui::inkModeNamed(inkMode()) != gui::InkMode::Freehand) {
            if (stroke_.size() < 2)
                stroke_ << p;
            else
                stroke_.last() = p;
            emit strokeChanged();
        } else if (QPointF d = p - stroke_.back(); std::hypot(d.x(), d.y()) >= 0.4) {
            stroke_ << p;
            emit strokeChanged();
        }
        break;
    }
    case Drag::Erasing: {
        QPointF from = dragStart_;  // (a quick move skips places: all along the way)
        qreal way = std::hypot(at.x() - from.x(), at.y() - from.y());
        for (int i = 1, n = std::max(1, int(way / std::clamp(reach_ * 0.4, 1.0, 5.0))); i <= n; ++i)
            eraseAt(from + (at - from) * i / n);
        dragStart_ = at;
        break;
    }
    case Drag::Moving: {
        QRectF r = dragFrom_.translated(at - dragStart_);
        r.moveLeft(std::clamp(r.left(), 0.0, std::max(0.0, paper.width() - r.width())));
        r.moveTop(std::clamp(r.top(), 0.0, std::max(0.0, paper.height() - r.height())));
        dragFrame_ = onDocument(dragPage_, r);
        emit dragChanged();
        break;
    }
    case Drag::Resizing: {
        auto* a = ann(selected_);
        QSizeF s = QSizeF(dragFrom_.width() + at.x() - dragStart_.x(), dragFrom_.height() + at.y() - dragStart_.y());
        const bool text = a && a->type == "text";
        // (on the page, and beside it no farther than it is)
        s = s.boundedTo({std::max(paper.width(), dragFrom_.right()) - dragFrom_.left(),
                         std::max(paper.height(), dragFrom_.bottom()) - dragFrom_.top()})
                .expandedTo(text ? QSizeF(std::max(20.0, a->fontSize * 1.5), 10) : QSizeF(12, 12));
        if (a && a->picture)
            s = dragFrom_.size().scaled(s, Qt::KeepAspectRatio);
        QRectF r(dragFrom_.topLeft(), s);
        if (text) {  // narrower, it grows as its text needs
            r.setHeight(std::max(r.height(), gui::boxTextHeight(a->comment, QGuiApplication::font(), a->fontSize, r.width())));
            if (qreal most = std::max(paper.height(), dragFrom_.bottom()); r.bottom() > most)
                r.moveTop(std::max(0.0, most - r.height()));
        }
        dragFrame_ = onDocument(dragPage_, r);
        emit dragChanged();
        break;
    }
    case Drag::None: break;
    }
}

void Reader::end()
{
    auto drag = std::exchange(drag_, Drag::None);
    ++group_;
    switch (drag) {
    case Drag::Marking: {
        auto s = selection_;
        clearSelection();
        // a tap or a slip of the finger marks the word
        if (s.to - s.from < 1)
            if (auto [a, b] = doc_->text(s.page).wordNear(toP(onPage(s.page, dragStart_))); a >= 0)
                s = {s.page, a, b};
        mark(s, tool_ == Underline);
        break;
    }
    case Drag::Ink: {
        auto line = std::exchange(stroke_, {});
        auto mode = gui::inkModeNamed(inkMode());
        std::vector<QPolygonF> strokes;
        if (mode == gui::InkMode::Freehand) {
            if (line.size() == 1)
                line << line[0] + QPointF(0.1, 0.1);  // a dot
            QPolygonF page;
            for (auto& p : line)
                page << onPage(dragPage_, p);
            strokes.push_back(page);
        } else if (line.size() >= 2) {
            QPointF from = onPage(dragPage_, line.first()), to = onPage(dragPage_, line.last());
            if (QLineF(from, to).length() >= 2)
                strokes = gui::inkShape(mode, from, to, strokeWidth());
        }
        if (!strokes.empty()) {
            Json paths = Json::array();
            qreal top = strokes[0][0].y();
            for (auto& stroke : strokes) {
                Json path = Json::array();
                for (auto& pt : stroke) {
                    top = std::min(top, pt.y());
                    auto pp = doc_->pageToPdf(dragPage_, toP(pt));
                    path.push_back(r3(pp.x));
                    path.push_back(r3(pp.y));
                }
                paths.push_back(path);
            }
            auto data = newAnnotation("ink", dragPage_, 0, top);
            data["annotationPosition"] = Json{{"pageIndex", dragPage_}, {"paths", paths}};
            schema::setLineWidth(&data, strokeWidth());
            edit(std::nullopt, data);
        }
        emit strokeChanged();
        break;
    }
    case Drag::Erasing: {
        auto erased = erased_;
        for (auto& [key, paths] : erased) {
            auto* a = ann(key);
            if (!a)
                continue;
            Json before = a->data;
            if (paths.empty()) {
                edit(before, std::nullopt);
                continue;
            }
            Ann kept = *a;
            kept.paths = paths;
            edit(before, moved(kept, kept.bounds));
        }
        erased_.clear();
        redraw(dragPage_);
        break;
    }
    case Drag::Moving:
    case Drag::Resizing: {
        auto* a = ann(selected_);
        QRectF to = dragFrame_.translated(-places_[dragPage_].topLeft());
        dragFrame_ = {};
        emit dragChanged();
        QPointF by = to.topLeft() - dragFrom_.topLeft(), grown = to.bottomRight() - dragFrom_.bottomRight();
        if (a && std::max(std::hypot(by.x(), by.y()), std::hypot(grown.x(), grown.y())) >= 1) {
            Json before = a->data;
            edit(before, moved(*a, to));
        }
        break;
    }
    case Drag::None: break;
    }
    dragPage_ = -1;
}

void Reader::cancel()
{
    auto drag = std::exchange(drag_, Drag::None);
    if (drag == Drag::None)
        return;
    if (drag == Drag::Marking)
        clearSelection();
    stroke_.clear();
    bool erased = !erased_.empty();
    erased_.clear();
    dragFrame_ = {};
    emit strokeChanged();
    emit dragChanged();
    if (erased)
        redraw(dragPage_);
    dragPage_ = -1;
}

void Reader::eraseAt(QPointF at)
{
    QPointF pt = onPage(dragPage_, at);
    bool any = false;
    for (auto& a : anns_) {
        if (a.page != dragPage_ || a.type != "ink" || a.external)
            continue;
        auto it = erased_.find(a.key);
        auto& paths = it != erased_.end() ? it->second : a.paths;
        std::vector<QPolygonF> kept;
        bool changed = false;
        qreal reach = reach_ * 0.6 + a.width / 2;  // (as wide on the screen at any zoom)
        for (auto& path : paths) {
            QPolygonF part;
            auto flush = [&] {
                if (part.size() > 1)
                    kept.push_back(part);
                part.clear();
            };
            for (int i = 0; i < path.size(); ++i) {
                bool hit = std::hypot(path[i].x() - pt.x(), path[i].y() - pt.y()) < reach;
                // (between two points far apart, as a straight line has)
                bool cut = !hit && i > 0 && toSegment(pt, path[i - 1], path[i]) < reach;
                if (hit || cut) {
                    changed = true;
                    flush();
                }
                if (!hit)
                    part << path[i];
            }
            flush();
        }
        if (changed) {
            erased_[a.key] = std::move(kept);
            any = true;
        }
    }
    if (any)
        redraw(dragPage_);
}

bool Reader::tap(qreal x, qreal y, qreal reach)
{
    if (!doc_ || places_.empty())
        return false;
    int page = pageAt(y);
    QPointF pt = onPage(page, {x, y});
    if (tool_ == Text || tool_ == Note || tool_ == Picture) {
        if (!editable_)
            return false;
        if (tool_ == Text)
            emit textWanted(x, y);
        else if (tool_ == Note)
            emit noteWanted(x, y);
        else
            emit pictureWanted(x, y);
        return true;
    }
    if (hasSelection()) {
        clearSelection();
        return true;
    }
    if (auto* a = annotationAt(page, pt, reach)) {
        select(a->key);
        return true;
    }
    if (!selected_.isEmpty()) {
        select({});
        return true;
    }
    if (auto link = linkAt(x, y, reach); !link.isEmpty()) {
        emit linkTapped(link);
        return true;
    }
    return false;
}

QVariantMap Reader::linkAt(qreal x, qreal y, qreal reach) const
{
    if (!doc_ || places_.empty())
        return {};
    const int page = pageAt(y);
    const QPointF pt = onPage(page, {x, y});
    // (a citation's number is narrower than a finger)
    std::optional<pdf::Link> at;
    qreal nearest = std::max<qreal>(3, reach);
    for (auto& link : doc_->links(page)) {
        const auto box = toQ(link.rect);
        const qreal away = std::hypot(std::max({box.left() - pt.x(), 0.0, pt.x() - box.right()}),
                                      std::max({box.top() - pt.y(), 0.0, pt.y() - box.bottom()}));
        if (away < nearest || (away == nearest && !at)) {
            nearest = away;
            at = link;
        }
    }
    if (!at)
        return {};
    const QVariant box = onDocument(page, toQ(at->rect));
    if (at->page < 0 || at->page >= pageCount())
        return {{"box", box}, {"url", qs(at->uri)}};
    const auto [left, right] = doc_->textAcross(at->page, at->x, at->y);
    const auto& there = places_[at->page];
    return {{"box", box},
            {"page", at->page},
            {"y", there.top() + (std::isfinite(at->y) ? std::clamp<qreal>(at->y, 0, there.height()) : 0)},
            {"left", there.left() + left},
            {"width", right - left}};
}

void Reader::selectWord(qreal x, qreal y)
{
    if (!doc_ || places_.empty())
        return;
    int page = pageAt(y);
    auto [a, b] = doc_->text(page).wordNear(toP(onPage(page, {x, y})));
    if (a < 0)
        return;
    select({});
    selection_ = word_ = {page, a, b};
    emit selectionChanged();
}

QRectF Reader::selectable() const
{
    if (!hasSelection())
        return {};
    auto area = places_[selection_.page];
    auto rects = doc_->text(selection_.page).rectsOf(selection_.from, selection_.from);
    auto first = rects.empty() ? QRectF() : onDocument(selection_.page, toQ(rects.front()));
    if (auto column = columnAt(first.center().x(), first.center().y()); column.width() > 0) {
        area.setLeft(column.left());
        area.setRight(column.right());
    }
    return area;
}

void Reader::extendSelection(qreal x, qreal y)
{
    if (!hasSelection() || word_.from < 0 || word_.page != selection_.page)
        return;
    int c = doc_->text(word_.page).hitTest(toP(onPage(word_.page, {x, y})), true);
    if (c < 0)
        return;
    Selection s{word_.page, std::min(c, word_.from), std::max(c, word_.to)};
    if (s.from == selection_.from && s.to == selection_.to)
        return;
    selection_ = s;
    emit selectionChanged();
}

void Reader::moveSelectionEnd(bool first, qreal x, qreal y)
{
    if (!hasSelection())
        return;
    int c = doc_->text(selection_.page).hitTest(toP(onPage(selection_.page, {x, y})), true);
    if (c < 0)
        return;
    if (first)
        selection_.from = std::min(c, selection_.to);
    else
        selection_.to = std::max(c, selection_.from);
    emit selectionChanged();
}

// --- selection -------------------------------------------------------------------------------------

QString Reader::selectedText() const
{
    return hasSelection() ? qs(doc_->text(selection_.page).textOf(selection_.from, selection_.to)) : QString();
}

QVariantList Reader::marks() const
{
    QVariantList out;
    if (hasSelection())
        for (auto& r : doc_->text(selection_.page).rectsOf(selection_.from, selection_.to))
            out << onDocument(selection_.page, toQ(r));
    return out;
}

void Reader::mark(const Selection& s, bool underline, const QString& color)
{
    if (s.from < 0 || !editable_)
        return;
    auto& text = doc_->text(s.page);
    std::vector<QRectF> rects;
    qreal top = 1e9;
    for (auto& r : text.rectsOf(s.from, s.to)) {
        rects.push_back(toQ(r));
        top = std::min(top, rects.back().top());
    }
    if (rects.empty())
        return;
    auto data = newAnnotation(underline ? "underline" : "highlight", s.page, s.from, top);
    if (QColor(color).isValid())
        data["annotationColor"] = ss(color);
    data["annotationText"] = text.textOf(s.from, s.to);
    data["annotationPosition"] = position(s.page, rects);
    if (underline)
        schema::setLineWidth(&data, strokeWidth());
    edit(std::nullopt, data);
}

void Reader::markSelection(bool underline, const QString& color)
{
    auto s = selection_;
    clearSelection();
    ++group_;
    mark(s, underline, color);
}

void Reader::copySelection()
{
    auto* a = ann(selected_);
    auto text = hasSelection() ? selectedText() : a ? jqs(a->data, "annotationText") : QString();
    if (!text.isEmpty())
        QGuiApplication::clipboard()->setText(text);
    clearSelection();
}

void Reader::clearSelection()
{
    if (!hasSelection())
        return;
    selection_ = {};
    emit selectionChanged();
}

void Reader::select(const QString& key)
{
    if (key == selected_)
        return;
    selected_ = key;
    clearSelection();
    emit selectedChanged();
}

QVariantMap Reader::selected() const
{
    auto* a = ann(selected_);
    if (!a)
        return {};
    bool box = a->type == "text" || a->type == "image";
    return {{"key", a->key},
            {"type", a->type},
            {"color", a->color.name()},
            {"comment", a->comment},
            {"text", jqs(a->data, "annotationText")},
            {"picture", a->picture},
            {"textSize", a->type == "text" ? a->fontSize : 0},
            {"lineWidth", schema::hasLine(a->data) ? a->width : 0},
            {"editable", editable_ && !a->external},
            {"resizable", box && editable_ && !a->external}};
}

QRectF Reader::selectedFrame() const
{
    auto* a = ann(selected_);
    return a ? onDocument(a->page, a->bounds) : QRectF();
}

void Reader::setSelectedColor(const QString& color)
{
    auto* a = ann(selected_);
    if (!a || a->external || !QColor(color).isValid())
        return;
    Json before = a->data, after = before;
    after["annotationColor"] = ss(color);
    ++group_;
    if (after != before)
        edit(before, after);
}

void Reader::setSelectedLineWidth(qreal width)
{
    auto* a = ann(selected_);
    if (!a || a->external || !schema::hasLine(a->data))
        return;
    Json before = a->data, after = before;
    schema::setLineWidth(&after, width);
    ++group_;
    if (after != before)
        edit(before, after);
}

void Reader::setComment(const QString& key, const QString& text)
{
    auto* a = ann(key);
    if (!a || a->external)
        return;
    Json before = a->data, after = before;
    after["annotationComment"] = ss(text);
    ++group_;
    if (a->type == "text" && text.trimmed().isEmpty())
        edit(before, std::nullopt);  // (an empty text box could not be found again)
    else if (after != before)
        edit(before, after);
}

void Reader::resizeText(bool larger)
{
    auto* a = ann(selected_);
    if (!a || a->type != "text" || a->external || !editable_ || a->page < 0)
        return;
    auto& sizes = gui::boxTextSizes();
    auto next = larger ? std::upper_bound(sizes.begin(), sizes.end(), a->fontSize) : std::lower_bound(sizes.begin(), sizes.end(), a->fontSize);
    if (next == (larger ? sizes.end() : sizes.begin()))
        return;
    const double size = larger ? *next : *std::prev(next);
    const QRectF room = QRectF(QPointF(), places_[a->page].size()).united(a->bounds);
    Json before = a->data;
    Json after = moved(*a, gui::boxForTextSize(a->comment, QGuiApplication::font(), a->bounds, a->fontSize, size, room));
    after["annotationPosition"]["fontSize"] = size;
    ++group_;
    edit(before, after);
}

void Reader::removeAnnotation(const QString& key)
{
    auto* a = ann(key);
    if (!a || a->external)
        return;
    ++group_;
    edit(Json(a->data), std::nullopt);
}

void Reader::addText(qreal x, qreal y, const QString& text, qreal fontSize)
{
    if (!doc_ || text.trimmed().isEmpty())
        return;
    int page = pageAt(y);
    QPointF pt = onPage(page, {x, y});
    auto& paper = places_[page];
    // as wide as it needs, up to the page's edge; as high as its lines
    if (fontSize <= 0) {
        std::vector<Json> boxes;
        for (auto& a : anns_)
            if (a.type == "text")
                boxes.push_back(a.data);
        fontSize = doc_->newTextSize(page, boxes);
    }
    QFont f = QGuiApplication::font();
    f.setPixelSize(int(fontSize * 4));  // (laid out larger, for widths finer than a pixel)
    qreal room = std::max(60.0, paper.width() - pt.x() - 6);
    QFontMetricsF fm(f);
    qreal wide = 0;
    for (auto& line : text.split('\n'))
        wide = std::max(wide, fm.horizontalAdvance(line) / 4 + 4);
    qreal width = std::clamp(wide, 24.0, room);
    qreal height = gui::drawMathText(nullptr, QRectF(0, 0, width * 4, 1e6), text, f, Qt::black, 1) / 4 + 2;
    QRectF r(pt, QSizeF(width, height));
    r.moveLeft(std::max(0.0, std::min(r.left(), paper.width() - r.width())));
    r.moveTop(std::max(0.0, std::min(r.top(), paper.height() - r.height())));
    auto data = newAnnotation("text", page, 0, r.top());
    data["annotationComment"] = ss(text);
    data["annotationPosition"] = position(page, {r});
    data["annotationPosition"]["fontSize"] = fontSize;
    data["annotationPosition"]["rotation"] = 0;
    ++group_;
    edit(std::nullopt, data);
    setTool(Select);
    select(jqs(data, "key"));
}

void Reader::addNote(qreal x, qreal y, const QString& text)
{
    if (!doc_)
        return;
    int page = pageAt(y);
    QPointF pt = onPage(page, {x, y}) - QPointF(kNoteSize / 2, kNoteSize / 2);
    pt = {std::clamp(pt.x(), 0.0, places_[page].width() - kNoteSize),
          std::clamp(pt.y(), 0.0, places_[page].height() - kNoteSize)};
    auto data = newAnnotation("note", page, 0, pt.y());
    data["annotationComment"] = ss(text);
    data["annotationPosition"] = position(page, {QRectF(pt, QSizeF(kNoteSize, kNoteSize))});
    ++group_;
    edit(std::nullopt, data);
    setTool(Select);
}

bool Reader::clipboardHasPicture() const
{
#ifdef Q_OS_IOS
    return clipboardHoldsPicture();
#else
    return !gui::pictureFromMime(QGuiApplication::clipboard()->mimeData()).isNull();
#endif
}

void Reader::pastePicture(qreal x, qreal y)
{
    placePicture(x, y, gui::pictureFromMime(QGuiApplication::clipboard()->mimeData()));
}

void Reader::addPicture(qreal x, qreal y, const QUrl& file)
{
    QString error;
    auto picture = gui::pictureFromFile(file.isLocalFile() ? file.toLocalFile() : file.toString(), &error);
    if (picture.isNull())
        emit failed(tr("This picture cannot be put on the page: %1").arg(error));
    else
        placePicture(x, y, picture);
}

bool Reader::hasPhotoLibrary() const
{
#ifdef Q_OS_IOS
    return true;
#else
    return false;
#endif
}

void Reader::choosePhoto([[maybe_unused]] qreal x, [[maybe_unused]] qreal y)
{
#ifdef Q_OS_IOS
    pickPhoto([self = QPointer<Reader>(this), x, y](const QString& file, const QString& error) {
        if (self && !error.isEmpty())
            emit self->failed(tr("This picture cannot be put on the page: %1").arg(error));
        else if (self)
            self->addPicture(x, y, QUrl::fromLocalFile(file));
        QFile::remove(file);
    });
#endif
}

void Reader::placePicture(qreal x, qreal y, const gui::PictureFile& picture)
{
    if (!doc_ || !editable_ || picture.isNull())
        return;
    int page = pageAt(y);
    QPointF pt = onPage(page, {x, y});
    QSizeF paper = places_[page].size(), size = QSizeF(picture.size) * 0.75;  // (96 pixels an inch)
    if (size.width() > paper.width() / 2 || size.height() > paper.height() / 2)
        size.scale(paper / 2, Qt::KeepAspectRatio);
    if (qreal least = std::min(size.width(), size.height()); least > 0 && least < 8)
        size *= 8 / least;
    QRectF r(pt - QPointF(size.width() / 2, size.height() / 2), size);
    r.moveLeft(std::max(0.0, std::min(r.left(), paper.width() - r.width())));
    r.moveTop(std::max(0.0, std::min(r.top(), paper.height() - r.height())));
    auto data = newAnnotation("image", page, doc_->text(page).hitTest(toP(r.topLeft()), true), r.top());
    data["annotationPosition"] = position(page, {r});
    data["annotationPicture"] = newKey();
    ++group_;
    edit(std::nullopt, data, picture);
    setTool(Select);
    select(jqs(data, "key"));
}

// --- lists -----------------------------------------------------------------------------------------

QVariantList Reader::annotationList() const
{
    std::vector<const Ann*> sorted;
    for (auto& a : anns_)
        if (a.page >= 0)
            sorted.push_back(&a);
    std::stable_sort(sorted.begin(), sorted.end(), [](auto* a, auto* b) {
        return jstr(a->data, "annotationSortIndex") < jstr(b->data, "annotationSortIndex");
    });
    QVariantList out;
    for (auto* a : sorted)
        out << QVariantMap{{"key", a->key},
                           {"type", a->type},
                           {"color", a->color.name()},
                           {"text", jqs(a->data, "annotationText")},
                           {"comment", a->comment},
                           {"picture", a->picture},
                           {"by", jqs(a->data, "createdBy").left(40)},
                           {"page", pageLabel(a->page)},
                           {"y", places_[a->page].top() + a->bounds.top()}};
    return out;
}

QVariantList Reader::outline() const
{
    QVariantList out;
    if (!doc_)
        return out;
    std::function<void(const std::vector<pdf::OutlineEntry>&, int)> add = [&](const auto& entries, int depth) {
        for (auto& e : entries) {
            if (e.page >= 0 && e.page < pageCount())
                out << QVariantMap{{"title", qs(e.title)},
                                   {"depth", depth},
                                   {"page", pageLabel(e.page)},
                                   {"y", pageTop(e.page) + (std::isfinite(e.y) ? e.y : 0)}};
            add(e.children, depth + 1);
        }
    };
    try {
        add(doc_->outline(), 0);
    } catch (const std::exception&) {
    }
    return out;
}

void Reader::share()
{
    if (!doc_ || sharing_)
        return;
    auto& lib = AppContext::get().library();
    auto from = doc_->path();
    // one at a time is kept: the other app has read the last one by then
    auto folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/shared";
    QDir(folder).removeRecursively();
    QDir().mkpath(folder);
    auto file = folder + '/' + gui::qpath(from.filename());
    sharing_ = true;
    QThreadPool::globalInstance()->start([self = QPointer<Reader>(this), from, file,
                                          marked = lib.annotationsToDraw(libraryId_, ss(key_))] {
        QString error;
        try {
            if (marked.empty())
                fs::copy_file(from, gui::fspath(file), fs::copy_options::overwrite_existing);
            else
                pdf::Document::open(from)->exportWithAnnotations(gui::fspath(file), marked);
        } catch (const std::exception& e) {
            error = qs(e.what());
        }
        QMetaObject::invokeMethod(QCoreApplication::instance(), [self, file, error] {
            if (!self)
                return;
            self->sharing_ = false;
            if (!error.isEmpty()) {
                emit self->failed(tr("This PDF cannot be shared: %1").arg(error));
                return;
            }
            emit self->shared(file);
            shareFile(file);
        }, Qt::QueuedConnection);
    });
}

void Reader::find(const QString& text, bool backwards, int from)
{
    if (!doc_ || text.isEmpty() || places_.empty()) {
        clearFind();
        return;
    }
    if (text != findText_ || (int)findCounts_.size() != pageCount()) {
        findText_ = text;
        findCounts_.assign(pageCount(), -1);
        findCounted_ = 0;
        findPage_ = pageAt(main_.view().center().y());
        findHit_ = -1;
    }
    if (from >= 0) {
        findPage_ = from < pageCount() ? from : pageAt(main_.view().center().y());
        findHit_ = -1;
    }
    findBackwards_ = backwards;
    findLeft_ = pageCount();
    if (findCounted_ < pageCount()) {
        findStatus_ = tr("Searching…");
        findSince_.start();
    }
    emit findChanged();
    findTimer_.start(0);
}

// Which of all the places this is, "3/17", once they are counted. A long book takes a moment:
// until then the page it is on.
void Reader::sayFound()
{
    QString says = findStatus_;
    if (std::find(findCounts_.begin(), findCounts_.end(), -1) == findCounts_.end())
        says = QStringLiteral("%1/%2")
                   .arg(std::accumulate(findCounts_.begin(), findCounts_.begin() + findPage_, findHit_ + 1))
                   .arg(std::accumulate(findCounts_.begin(), findCounts_.end(), 0));
    else if (findSince_.elapsed() > 400)
        says = tr("Page %1").arg(pageLabel(findPage_));
    if (says == findStatus_)
        return;
    findStatus_ = says;
    emit findChanged();
}

void Reader::clearFind()
{
    findTimer_.stop();
    findText_.clear();
    findStatus_.clear();
    foundPlace_ = {};
    findCounts_.clear();
    findCounted_ = 0;
    findHit_ = -1;
    findLeft_ = -1;
    emit findChanged();
}

// --- reading aloud ----------------------------------------------------------------------------------

Reader::Voice Reader::voice() const
{
    switch (readAloud_->state()) {
    case gui::ReadAloud::Reading:
        return readAloud_->isGettingReady() ? GettingReady : Speaking;
    case gui::ReadAloud::Paused:
        return Paused;
    default:
        return Silent;
    }
}

void Reader::spoken()
{
    auto onView = [this](const std::vector<gui::ReadAloud::Place>& places) {
        QVariantList out;
        for (auto& place : places)
            if (place.page < pageCount())
                out << onDocument(place.page, place.box);
        return out;
    };
    if (auto sentence = onView(readAloud_->sentence()); sentence != spokenSentence_) {
        spokenSentence_ = sentence;
        emit spokenSentenceChanged();
    }
    if (auto word = onView(readAloud_->word()); word != spokenWord_) {
        spokenWord_ = word;
        const auto column = readAloud_->column();
        spokenColumn_ = column.page >= 0 && column.page < pageCount() ? onDocument(column.page, column.box) : QRectF();
        emit spokenChanged();
    }
    // Behind other apps no more of the document is held than what is read just now takes
    if (doc_ && behind_)
        if (const auto places = readAloud_->word(); !places.empty() && places.front().page != heard_) {
            heard_ = places.front().page;
            doc_->releaseMemory();
            gui::releaseFreedMemory();
        }
}

qreal Reader::speed() const { return readAloud_->speed(); }
bool Reader::ownSpeed() const { return readAloud_->ownSpeed().has_value(); }

void Reader::setSpeed(qreal speed)
{
    readAloud_->setSpeed(speed);
    if (ownSpeed())
        setOwnSpeed(true);
}

void Reader::setOwnSpeed(bool own)
{
    readAloud_->setOwnSpeed(own ? std::optional<double>(readAloud_->speed()) : std::nullopt);
    if (!doc_)
        return;
    auto& lib = AppContext::get().library();
    auto state = lib.readerState(ss(key_));
    if (own)
        state["readAloudSpeed"] = readAloud_->speed();
    else
        state.erase("readAloudSpeed");
    lib.setReaderState(ss(key_), state);
}

void Reader::readAloud(const QRectF& seen)
{
    if (!doc_)
        return;
    const int page = pageAt(seen.top() + seen.height() * 0.3);
    readAloud_->startIn(page, seen.translated(-places_[page].topLeft()));
}

bool Reader::readAloudAt(qreal x, qreal y)
{
    if (!doc_)
        return false;
    const int page = pageAt(y);
    return readAloud_->startAt(page, QPointF(x, y) - places_[page].topLeft());
}

void Reader::readSelectionAloud()
{
    const auto from = selection_;
    clearSelection();
    if (doc_ && from.from >= 0)
        readAloud_->start(from.page, from.from);
}

void Reader::pauseReading() { readAloud_->toggle(); }
void Reader::stepReading(int by) { readAloud_->step(by); }
void Reader::endReading() { readAloud_->stop(); }

} // namespace on::mobile
