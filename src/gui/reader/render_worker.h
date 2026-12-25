#pragma once

#include <QImage>
#include <QObject>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include "gui/page_colors.h"
#include "core/util.h"

namespace on::gui {

// Renders pages on a background thread with its own MuPDF document.
// The request queue is replaced wholesale, so scrolling quickly never renders
// pages that are no longer needed.
class RenderWorker : public QObject {
    Q_OBJECT
public:
    struct Request {
        int page = 0;
        double scale = 1;  // device pixels per point
        quint64 generation = 0;
        bool thumbnail = false;
        PageLook look;
        QRect part = {};  // of the page's image, in its pixels; null: all of it
    };

    explicit RenderWorker(const fs::path& path, QObject* parent = nullptr);
    ~RenderWorker() override;

    void setQueue(std::deque<Request> requests);
    // Appended, e.g. thumbnails; a page asked for again replaces its waiting request.
    void addRequests(const std::deque<Request>& requests);
    // Those taken from the queue whose images have not come yet, and that one has: each signal below
    // but photosFound answers one, in their order. (Not to be asked for again.)
    std::vector<Request> onTheWay() const;
    void arrived();

signals:
    void rendered(int page, double scale, quint64 generation, bool thumbnail, const on::gui::PageLook& look, const QImage& image,
                  const QList<QRectF>& photos);  // photos: where they are (page points)
    void partRendered(int page, double scale, const QRect& part, const on::gui::PageLook& look, const QImage& image,
                      const QList<QRectF>& photos);
    // Where they are on a page that was told without them, as it is shown as it is.
    void photosFound(int page, const QList<QRectF>& photos);

private:
    void run();

    fs::path path_;
    std::thread thread_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::deque<Request> queue_;
    std::deque<Request> background_;
    std::deque<Request> away_;  // see onTheWay()
    bool stop_ = false;
};

} // namespace on::gui
