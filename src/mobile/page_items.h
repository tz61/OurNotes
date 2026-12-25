#pragma once

#include <QQuickItem>
#include <QtQmlIntegration/qqmlintegration.h>

#include "mobile/reader.h"

namespace on::mobile {

// A page of the Reader: its image, stretched while zooming until the one rendered at the new
// size is there, and over it the part shown, sharper, when zoomed far in.
class PageItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(on::mobile::Reader* reader READ reader WRITE setReader NOTIFY readerChanged)
    Q_PROPERTY(int page READ page WRITE setPage NOTIFY pageChanged)
    Q_PROPERTY(bool small MEMBER small_ NOTIFY readerChanged)  // of an overview (see Reader::showSmall)
    Q_PROPERTY(bool glance MEMBER glance_ NOTIFY readerChanged)  // where a link leads (Reader::showGlance)
public:
    explicit PageItem(QQuickItem* parent = nullptr);
    static qint64 textureBytes();  // of all pages' textures (4 bytes a pixel), as long as they are there
    Reader* reader() const { return reader_; }
    void setReader(Reader* reader);
    int page() const { return page_; }
    void setPage(int page);

signals:
    void readerChanged();
    void pageChanged();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
    void geometryChange(const QRectF& now, const QRectF& before) override;

private:
    QPointer<Reader> reader_;
    int page_ = -1;
    bool changed_ = true, small_ = false, glance_ = false;
};

// The line being drawn, over the pages; `zoom` in pixels per point, `origin` where the
// document's first point is.
class StrokeItem : public QQuickItem {
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(on::mobile::Reader* reader READ reader WRITE setReader NOTIFY changed)
    Q_PROPERTY(qreal zoom MEMBER zoom_ NOTIFY changed)
    Q_PROPERTY(QPointF origin MEMBER origin_ NOTIFY changed)
public:
    explicit StrokeItem(QQuickItem* parent = nullptr);
    Reader* reader() const { return reader_; }
    void setReader(Reader* reader);

signals:
    void changed();

protected:
    QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;

private:
    QPointer<Reader> reader_;
    qreal zoom_ = 1;
    QPointF origin_;
};

} // namespace on::mobile
