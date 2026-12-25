#include "mobile/packed_image.h"

#include <QBuffer>

#include <algorithm>
#include <utility>

namespace on::mobile {

namespace {

constexpr quint32 kSame = 0x80000000u;  // a length with it: of the one pixel that follows; without, of so many
constexpr int kShortest = 4;            // (a shorter one is no gain)

} // namespace

PackedImage::PackedImage(const QImage& image)
{
    if (image.isNull() || image.depth() != 32 || image.bytesPerLine() != qsizetype(image.width()) * 4)
        return;
    const auto* px = reinterpret_cast<const quint32*>(image.constBits());
    const size_t count = size_t(image.width()) * image.height(), most = count / 2;
    std::vector<quint32> words;
    words.reserve(count / 6);
    size_t from = 0;  // what is not yet written
    auto others = [&](size_t to) {
        if (to > from) {
            words.push_back(quint32(to - from));
            words.insert(words.end(), px + from, px + to);
        }
    };
    for (size_t i = 0; i < count;) {
        size_t end = i + 1;
        while (end < count && px[end] == px[i])
            ++end;
        if (end - i >= size_t(kShortest)) {
            others(i);
            words.push_back(kSame | quint32(end - i));
            words.push_back(px[i]);
            from = end;
            if (words.size() > most)
                return;
        } else if (words.size() + (i - from) > most) {
            return;
        }
        i = end;
    }
    others(count);
    if (words.size() > most)
        return;
    words.shrink_to_fit();
    words_ = std::move(words);
    size_ = image.size();
}

QImage PackedImage::image() const
{
    if (isNull())
        return {};
    QImage image(size_, QImage::Format_RGB32);
    if (image.isNull())
        return {};
    auto* px = reinterpret_cast<quint32*>(image.bits());
    for (size_t i = 0; i < words_.size();) {
        const quint32 length = words_[i++];
        if (length & kSame) {
            px = std::fill_n(px, length & ~kSame, words_[i++]);
        } else {
            px = std::copy_n(words_.data() + i, length, px);
            i += length;
        }
    }
    return image;
}

QImage HeldImage::take()
{
    if (!image_.isNull())
        return packed_.isNull() ? image_ : std::exchange(image_, {});
    if (!packed_.isNull())
        return packed_.image();
    QImage image;
    image.loadFromData(jpeg_, "JPG");
    return image.isNull() ? image : image.convertToFormat(QImage::Format_RGB32);
}

void HeldImage::putAway()
{
    if (!packed_.isNull()) {
        image_ = {};
        return;
    }
    if (image_.isNull())
        return;
    QByteArray bytes;
    QBuffer to(&bytes);
    to.open(QIODevice::WriteOnly);
    if (image_.save(&to, "JPG", 90) && !bytes.isEmpty()) {
        jpeg_ = bytes;
        image_ = {};
    }
}

} // namespace on::mobile
