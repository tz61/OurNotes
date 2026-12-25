#include "mobile/covers.h"

#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QQuickTextureFactory>
#include <QRunnable>

#include <algorithm>
#include <atomic>

#include "gui/common.h"
#include "pdf/document.h"

namespace on::mobile {

namespace {

constexpr int kWidth = 360;  // pixels: a cover on an item's page, on a phone's screen

struct Known {
    std::mutex mutex;
    std::map<QString, fs::path> files;  // by id
};
Known& known()
{
    static Known k;
    return k;
}

class Response : public QQuickImageResponse, public QRunnable {
public:
    // what: "<id>?<radius>x<height>", in thousandths of the width it is shown at
    // width: the pixels it is shown with; 0: all it has
    Response(fs::path dir, const QString& what, int width) : dir_(std::move(dir)), id_(what.section('?', 0, 0)), width_(width)
    {
        auto shape = what.section('?', 1).split('x');
        radius_ = shape.value(0).toDouble() / 1000;
        height_ = shape.value(1).toDouble() / 1000;
        setAutoDelete(false);
    }
    QQuickTextureFactory* textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(image_); }
    void cancel() override { cancelled_ = true; }  // (scrolled past)
    void run() override
    {
        if (!cancelled_)
            image_ = cut(load());
        emit finished();
    }

private:
    // As it is shown: the top of the page, with round corners
    QImage cut(QImage page) const
    {
        if (page.isNull() || height_ <= 0)
            return page;
        auto shown = [&] {
            QSizeF size(page.width(), page.width() * height_);
            return size.height() > page.height() ? QSizeF(page.height() / height_, page.height()) : size;
        };
        auto size = shown();
        if (width_ > 0 && width_ < size.width()) {  // (in a list it is a third as wide: no more is held than is seen)
            page = page.scaledToWidth(std::max(1, qRound(page.width() * width_ / size.width())), Qt::SmoothTransformation);
            size = shown();
        }
        QImage out(size.toSize(), QImage::Format_ARGB32_Premultiplied);
        out.fill(Qt::transparent);
        QPainter p(&out);
        p.setRenderHint(QPainter::Antialiasing);
        QBrush paper(page);
        paper.setTransform(QTransform::fromTranslate((size.width() - page.width()) / 2, 0));
        p.setPen(Qt::NoPen);
        p.setBrush(paper);
        p.drawRoundedRect(QRectF(out.rect()), radius_ * out.width(), radius_ * out.width());
        p.end();
        return out.copy();  // (one that was painted on keeps what painted it)
    }
    QImage load()
    {
        auto kept = dir_ / gui::fspath(id_ + ".jpg");
        QImage image;
        if (image.load(gui::qpath(kept)))
            return image;
        fs::path pdf;
        {
            std::lock_guard lock(known().mutex);
            if (auto it = known().files.find(id_); it != known().files.end())
                pdf = it->second;
        }
        if (pdf.empty())
            return {};
        try {
            auto doc = pdf::Document::open(pdf);
            if (doc->needsPassword() || !doc->pageCount())
                return {};
            auto size = doc->pageSize(0);
            // (a poster's or a slide's first page: no wider, and no more than a page's height)
            auto page = doc->render(0, std::clamp(kWidth / std::max(1.0f, size.width), 0.05f, 4.0f));
            image = QImage(page.pixels.data(), page.width, page.height, page.stride, QImage::Format_RGB888)
                        .convertToFormat(QImage::Format_RGB32);
        } catch (const std::exception&) {
            return {};
        }
        std::error_code ec;
        fs::create_directories(dir_, ec);
        // (those of the file's earlier versions)
        auto key = gui::ss(id_.section('-', 0, 0));
        for (auto& e : fs::directory_iterator(dir_, ec))
            if (pathString(e.path().filename()).rfind(key + "-", 0) == 0)
                fs::remove(e.path(), ec);
        image.save(gui::qpath(kept), "JPEG", 85);
        return image;
    }

    fs::path dir_;
    QString id_;
    int width_ = 0;
    double radius_ = 0, height_ = 0;
    QImage image_;
    std::atomic<bool> cancelled_{false};
};

} // namespace

Covers::Covers(fs::path dir) : dir_(std::move(dir))
{
    pool_.setMaxThreadCount(1);
    pool_.setThreadPriority(QThread::LowPriority);
}

Covers::~Covers()
{
    pool_.clear();
    pool_.waitForDone();
}

QString Covers::url(const QString& key, const fs::path& pdf)
{
    std::error_code ec;
    if (pdf.empty() || !fs::is_regular_file(pdf, ec))
        return {};
    auto time = (qulonglong)fs::last_write_time(pdf, ec).time_since_epoch().count();
    auto size = (qulonglong)fs::file_size(pdf, ec);
    auto id = QString("%1-%2%3").arg(key, QString::number(time, 36), QString::number(size, 36));
    {
        std::lock_guard lock(known().mutex);
        known().files[id] = pdf;
    }
    return "image://cover/" + id;
}

QQuickImageResponse* Covers::requestImageResponse(const QString& id, const QSize& size)
{
    auto* r = new Response(dir_, id, size.width());
    // (the last asked for first: what is on the screen now, not what was scrolled past)
    static std::atomic<int> asked{0};
    pool_.start(r, ++asked);
    return r;
}

} // namespace on::mobile
