#pragma once

#include <QQuickAsyncImageProvider>
#include <QThreadPool>

#include <map>
#include <mutex>
#include <memory>

#include "core/util.h"

namespace on::mobile {

// The first page of a PDF, small, for lists: rendered once on a thread of its own and kept
// as a JPEG in `dir`.
class Covers : public QQuickAsyncImageProvider {
public:
    explicit Covers(fs::path dir);
    ~Covers() override;
    // The picture's address for QML; empty if the file is not here. Another file in its place
    // has another.
    static QString url(const QString& key, const fs::path& pdf);
    QQuickImageResponse* requestImageResponse(const QString& id, const QSize& requested) override;

private:
    fs::path dir_;
    QThreadPool pool_;
};

} // namespace on::mobile
