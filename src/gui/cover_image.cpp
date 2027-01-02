#include "gui/cover_image.h"

#include <QPainter>

#include <algorithm>

#include "gui/common.h"
#include "pdf/document.h"

namespace on::gui {

namespace {

constexpr int kWidth = 360;  // pixels: a cover on an item's page, on a phone's screen
const char* const kPages = "Pages";

} // namespace

QString coverId(const QString& key, const fs::path& pdf)
{
    std::error_code ec;
    if (pdf.empty() || !fs::is_regular_file(pdf, ec))
        return {};
    auto time = (qulonglong)fs::last_write_time(pdf, ec).time_since_epoch().count();
    auto size = (qulonglong)fs::file_size(pdf, ec);
    return QString("%1-%2%3").arg(key, QString::number(time, 36), QString::number(size, 36));
}

QImage coverImage(const fs::path& dir, const QString& id, const fs::path& pdf)
{
    auto kept = dir / fspath(id + ".jpg");
    QImage image;
    if (image.load(qpath(kept)))
        return image;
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
        image.setText(kPages, QString::number(doc->pageCount()));
    } catch (const std::exception&) {
        return {};
    }
    std::error_code ec;
    fs::create_directories(dir, ec);
    // (those of the file's earlier versions)
    auto key = ss(id.section('-', 0, 0));
    for (auto& e : fs::directory_iterator(dir, ec))
        if (pathString(e.path().filename()).rfind(key + "-", 0) == 0)
            fs::remove(e.path(), ec);
    image.save(qpath(kept), "JPEG", 85);
    return image;
}

int coverPages(const QImage& cover) { return cover.text(kPages).trimmed().toInt(); }

QImage coverCut(QImage page, double height, double radius, int width)
{
    if (page.isNull() || height <= 0)
        return page;
    auto shown = [&] {
        QSizeF size(page.width(), page.width() * height);
        return size.height() > page.height() ? QSizeF(page.height() / height, page.height()) : size;
    };
    auto size = shown();
    if (width > 0 && width < size.width()) {  // (in a list it is a third as wide: no more is held than is seen)
        page = page.scaledToWidth(std::max(1, qRound(page.width() * width / size.width())), Qt::SmoothTransformation);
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
    p.drawRoundedRect(QRectF(out.rect()), radius * out.width(), radius * out.width());
    p.end();
    return out.copy();  // (one that was painted on keeps what painted it)
}

} // namespace on::gui
