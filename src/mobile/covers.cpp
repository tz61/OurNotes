#include "mobile/covers.h"

#include <QImage>
#include <QQuickTextureFactory>
#include <QRunnable>

#include <atomic>

#include "gui/cover_image.h"

namespace on::mobile {

namespace {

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
        if (!cancelled_) {
            fs::path pdf;
            {
                std::lock_guard lock(known().mutex);
                if (auto it = known().files.find(id_); it != known().files.end())
                    pdf = it->second;
            }
            image_ = gui::coverCut(gui::coverImage(dir_, id_, pdf), height_, radius_, width_);
        }
        emit finished();
    }

private:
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
    auto id = gui::coverId(key, pdf);
    if (id.isEmpty())
        return {};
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
