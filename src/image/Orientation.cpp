#include "image/Orientation.h"

#include <QTransform>

namespace tsuzuku {

namespace {

constexpr quint16 kOrientationTag = 0x0112;
constexpr quint16 kShortType = 3;
constexpr qsizetype kEntrySize = 12;

// Reads integers in the byte order of the EXIF data, or nothing past its end.
class ExifReader {
public:
    ExifReader(QByteArrayView data, bool big_endian) : data_(data), big_endian_(big_endian) {}

    std::optional<quint16> Read16(qsizetype offset) const
    {
        if (offset < 0 || offset > data_.size() - 2) {
            return std::nullopt;
        }
        const auto b0 = static_cast<quint16>(static_cast<unsigned char>(data_[offset]));
        const auto b1 = static_cast<quint16>(static_cast<unsigned char>(data_[offset + 1]));
        return big_endian_ ? static_cast<quint16>((b0 << 8) | b1)
                           : static_cast<quint16>((b1 << 8) | b0);
    }

    std::optional<quint32> Read32(qsizetype offset) const
    {
        const std::optional<quint16> first = Read16(offset);
        const std::optional<quint16> second = Read16(offset + 2);
        if (!first || !second) {
            return std::nullopt;
        }
        return big_endian_ ? (quint32(*first) << 16) | *second : (quint32(*second) << 16) | *first;
    }

private:
    QByteArrayView data_;
    bool big_endian_;
};

}  // namespace

QImage ApplyOrientation(const QImage& image, Orientation orientation)
{
    switch (orientation) {
        case Orientation::Normal:
            return image;
        case Orientation::FlipHorizontal:
            return image.flipped(Qt::Horizontal);
        case Orientation::Rotate180:
            return image.flipped(Qt::Horizontal | Qt::Vertical);
        case Orientation::FlipVertical:
            return image.flipped(Qt::Vertical);
        case Orientation::Transpose:
            return image.transformed(QTransform().rotate(90)).flipped(Qt::Horizontal);
        case Orientation::Rotate90:
            return image.transformed(QTransform().rotate(90));
        case Orientation::Transverse:
            return image.transformed(QTransform().rotate(90)).flipped(Qt::Vertical);
        case Orientation::Rotate270:
            return image.transformed(QTransform().rotate(270));
    }
    return image;
}

QSize OrientedSize(QSize size, Orientation orientation)
{
    switch (orientation) {
        case Orientation::Transpose:
        case Orientation::Rotate90:
        case Orientation::Transverse:
        case Orientation::Rotate270:
            return size.transposed();
        case Orientation::Normal:
        case Orientation::FlipHorizontal:
        case Orientation::Rotate180:
        case Orientation::FlipVertical:
            break;
    }
    return size;
}

std::optional<Orientation> ReadExifOrientation(QByteArrayView exif)
{
    if (exif.size() < 8) {
        return std::nullopt;
    }
    bool big_endian = false;
    if (exif.startsWith("MM")) {
        big_endian = true;
    } else if (!exif.startsWith("II")) {
        return std::nullopt;
    }
    const ExifReader reader(exif, big_endian);
    if (reader.Read16(2) != 42) {
        return std::nullopt;
    }
    const std::optional<quint32> ifd = reader.Read32(4);
    if (!ifd || *ifd > static_cast<quint64>(exif.size())) {
        return std::nullopt;
    }
    const auto ifd_offset = static_cast<qsizetype>(*ifd);
    const std::optional<quint16> count = reader.Read16(ifd_offset);
    if (!count || ifd_offset + 2 + qsizetype(*count) * kEntrySize > exif.size()) {
        return std::nullopt;  // claims more entries than the data holds
    }
    for (qsizetype i = 0; i < *count; ++i) {
        const qsizetype entry = ifd_offset + 2 + i * kEntrySize;
        if (reader.Read16(entry) != kOrientationTag) {
            continue;
        }
        if (reader.Read16(entry + 2) != kShortType || reader.Read32(entry + 4) != 1u) {
            return std::nullopt;
        }
        const std::optional<quint16> value = reader.Read16(entry + 8);
        if (!value || *value < 1 || *value > 8) {
            return std::nullopt;
        }
        return static_cast<Orientation>(*value);
    }
    return std::nullopt;
}

}  // namespace tsuzuku
