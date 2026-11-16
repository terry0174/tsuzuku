#include "image/decoders/QtDecoder.h"

#include <QBuffer>
#include <QImageIOHandler>
#include <QImageReader>

#include <algorithm>
#include <array>
#include <memory>
#include <utility>

#include "image/decoders/FileStructure.h"

namespace tsuzuku {

namespace {

void Fail(DecodeError* error, LoadError::Reason reason, const QString& message)
{
    if (error != nullptr) {
        *error = DecodeError{reason, message};
    }
}

// A reader of data in memory, for this format only: FormatSniffer already
// knows the format, so data the format's reader rejects is damaged.
class MemoryReader {
public:
    MemoryReader(QByteArrayView data, const QByteArray& format)
        : bytes_(QByteArray::fromRawData(data.data(), data.size())), buffer_(&bytes_)
    {
        buffer_.open(QIODevice::ReadOnly);
        reader_ = std::make_unique<QImageReader>(&buffer_, format);
        reader_->setAutoDetectImageFormat(false);
    }

    QImageReader& Get() { return *reader_; }

private:
    QByteArray bytes_;  // not owning: data outlives the reader
    QBuffer buffer_;
    std::unique_ptr<QImageReader> reader_;
};

// The EXIF orientation of Qt's transformation (the inverse of the table in
// Qt's own image handlers).
Orientation OrientationOf(QImageIOHandler::Transformations transformation)
{
    using T = QImageIOHandler::Transformation;
    static constexpr std::array<std::pair<T, Orientation>, 7> kTable{{
        {QImageIOHandler::TransformationMirror, Orientation::FlipHorizontal},
        {QImageIOHandler::TransformationRotate180, Orientation::Rotate180},
        {QImageIOHandler::TransformationFlip, Orientation::FlipVertical},
        {QImageIOHandler::TransformationFlipAndRotate90, Orientation::Transpose},
        {QImageIOHandler::TransformationRotate90, Orientation::Rotate90},
        {QImageIOHandler::TransformationMirrorAndRotate90, Orientation::Transverse},
        {QImageIOHandler::TransformationRotate270, Orientation::Rotate270},
    }};
    for (const auto& [qt, orientation] : kTable) {
        if (transformation == qt) {
            return orientation;
        }
    }
    return Orientation::Normal;
}

int BitDepthOf(QImage::Format format)
{
    switch (format) {
        case QImage::Format_Mono:
        case QImage::Format_MonoLSB:
            return 1;
        case QImage::Format_RGBX64:
        case QImage::Format_RGBA64:
        case QImage::Format_RGBA64_Premultiplied:
        case QImage::Format_Grayscale16:
        case QImage::Format_RGBX16FPx4:
        case QImage::Format_RGBA16FPx4:
        case QImage::Format_RGBA16FPx4_Premultiplied:
            return 16;
        case QImage::Format_RGBX32FPx4:
        case QImage::Format_RGBA32FPx4:
        case QImage::Format_RGBA32FPx4_Premultiplied:
            return 32;
        default:
            return 8;
    }
}

// When Qt cannot give the size, the header is damaged, or larger than Qt
// reads (BMP: 16384 x 16384).
QString HeaderError(const QImageReader& reader)
{
    return reader.error() == QImageReader::UnknownError
               ? QStringLiteral("Qt cannot read the header")
               : reader.errorString();
}

}  // namespace

QtDecoder::QtDecoder(QByteArray format) : format_(std::move(format)) {}

QString QtDecoder::GetName() const
{
    return QStringLiteral("Qt %1").arg(QString::fromLatin1(qVersion()));
}

std::optional<ImageInfo> QtDecoder::ReadInfo(QByteArrayView data, DecodeError* error) const
{
    MemoryReader memory(data, format_);
    QImageReader& reader = memory.Get();
    const QSize size = reader.size();
    if (!size.isValid()) {
        Fail(error, LoadError::Reason::Corrupt, HeaderError(reader));
        return std::nullopt;
    }
    ImageInfo info;
    info.size = size;  // as stored: Qt turns TIFF images when reading them
    info.orientation = OrientationOf(reader.transformation());
    if (format_ == "gif") {
        info.frame_count = std::max(ScanGif(data).frames, 1);
    }
    return info;
}

std::optional<DecodedImage> QtDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                              DecodeError* error) const
{
    MemoryReader memory(data, format_);
    QImageReader& reader = memory.Get();
    const QSize size = reader.size();
    if (!size.isValid()) {
        Fail(error, LoadError::Reason::Corrupt, HeaderError(reader));
        return std::nullopt;
    }
    if (options.max_pixels > 0 && qint64(size.width()) * size.height() > options.max_pixels) {
        Fail(error, LoadError::Reason::TooLarge,
             QStringLiteral("%1 x %2 pixels").arg(size.width()).arg(size.height()));
        return std::nullopt;
    }
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull()) {
        Fail(error,
             reader.error() == QImageReader::DeviceError ? LoadError::Reason::ReadFailed
                                                         : LoadError::Reason::Corrupt,
             reader.errorString());
        return std::nullopt;
    }

    DecodedImage decoded;
    decoded.bit_depth = BitDepthOf(image.format());
    if (image.format() == QImage::Format_CMYK8888) {
        decoded.image = image;  // ColorManagement converts it, with its profile if any
    } else {
        decoded.image = image.convertToFormat(
            image.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    }
    if (decoded.image.isNull()) {
        Fail(
            error, LoadError::Reason::OutOfMemory,
            QStringLiteral("cannot convert %1 x %2 pixels").arg(image.width()).arg(image.height()));
        return std::nullopt;
    }
    // Qt reads the ICC profile of TIFF images into their colour space.
    if (image.colorSpace().isValid()) {
        decoded.declared_color_space = image.colorSpace();
    }

    bool truncated = false;
    if (format_ == "gif") {
        const GifStructure gif = ScanGif(data);
        truncated = gif.truncated;
        decoded.frame_count = std::max(gif.frames, 1);
        if (gif.frames > 1) {
            decoded.warnings << QStringLiteral("animation of %1 frames: showing the first frame")
                                    .arg(gif.frames);
        }
    } else if (format_ == "bmp") {
        const std::optional<qint64> end = BmpPixelsEnd(data);
        truncated = end.has_value() && data.size() < *end;
    } else if (const int pages = CountTiffPages(data); pages > 1) {
        // Pages are not frames: one page is shown, and frame_count stays 1.
        decoded.warnings << QStringLiteral("%1 pages: showing the first page").arg(pages);
    }
    if (truncated) {
        decoded.warnings << QStringLiteral("truncated: shown as far as it was decoded");
    }
    return decoded;
}

}  // namespace tsuzuku
