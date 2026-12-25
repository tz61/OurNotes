#pragma once

#include <QByteArray>
#include <QImage>

#include <vector>

namespace on::mobile {

// A page's image (RGB32) put away: what is one colour, as the paper of a page of words is, as a length
// of it. In a few milliseconds, and exact.
class PackedImage {
public:
    PackedImage() = default;
    explicit PackedImage(const QImage& image);  // null where it is not half as large, as a photo is not
    bool isNull() const { return words_.empty(); }
    QImage image() const;
    qint64 bytes() const { return qint64(words_.size()) * 4; }

private:
    QSize size_;
    std::vector<quint32> words_;
};

// An image that is held until it is needed again: as it is, put away, or (put away for long, a photo)
// as a JPEG, which is nearly it.
class HeldImage {
public:
    HeldImage() = default;
    HeldImage(QImage image, PackedImage packed) : image_(std::move(image)), packed_(std::move(packed)) {}
    bool isNull() const { return image_.isNull() && packed_.isNull() && jpeg_.isEmpty(); }
    bool isPlain() const { return !image_.isNull() && packed_.isNull(); }
    bool isRough() const { return image_.isNull() && packed_.isNull() && !jpeg_.isEmpty(); }
    QImage take();       // the image itself is let go, if it is put away
    void putAway();      // for long
    qint64 bytes() const { return image_.sizeInBytes() + packed_.bytes() + jpeg_.size(); }

private:
    QImage image_;
    PackedImage packed_;
    QByteArray jpeg_;
};

} // namespace on::mobile
