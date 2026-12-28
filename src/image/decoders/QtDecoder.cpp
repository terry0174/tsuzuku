#include "image/decoders/QtDecoder.h"

#include <QBuffer>
#include <QImageIOHandler>
#include <QImageReader>

#include <algorithm>
#include <array>
#include <limits>
#include <memory>
#include <utility>

#include "image/decoders/FileStructure.h"

namespace tsuzuku {

namespace {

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

// How many times a GIF animation plays, 0 for forever: its NETSCAPE2.0
// extension counts the repeats after the first time; without it, the
// animation plays once.
int GifPlays(const GifStructure& gif)
{
    return !gif.loops ? 1 : *gif.loops == 0 ? 0 : *gif.loops + 1;
}

// The frames of a GIF animation as Qt's reader composes them on the screen
// (the disposal methods, transparency). Qt decodes a frame cut short as far
// as it goes without an error, so only the whole frames are read.
class GifFrames : public FrameReader {
public:
    // delays: of each whole frame, as the file says (FileStructure); Qt's
    // reader gives 100 ms for 0.
    GifFrames(QByteArrayView data, QList<int> delays, int plays)
        : data_(data), delays_(std::move(delays)), plays_(plays), reader_(Open(data))
    {
    }

    int GetFrameCount() const override { return static_cast<int>(delays_.size()); }
    int GetPlays() const override { return plays_; }

    std::optional<DecodedFrame> Next(DecodeError* error) override
    {
        if (index_ >= delays_.size()) {
            return std::nullopt;
        }
        QImageReader& reader = reader_->Get();
        const QImage image = reader.read();
        if (image.isNull()) {
            SetDecodeError(
                error, LoadError::Reason::Corrupt,
                QStringLiteral("frame %1: %2").arg(index_ + 1).arg(reader.errorString()));
            return std::nullopt;
        }
        DecodedFrame frame;
        frame.image.image = image.convertToFormat(
            image.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
        if (frame.image.image.isNull()) {
            SetDecodeError(error, LoadError::Reason::OutOfMemory,
                           QStringLiteral("cannot convert frame %1").arg(index_ + 1));
            return std::nullopt;
        }
        frame.delay_ms = delays_.at(index_);
        ++index_;
        return frame;
    }

    bool Rewind(DecodeError* error) override
    {
        Q_UNUSED(error);
        reader_ = Open(data_);
        index_ = 0;
        return true;
    }

private:
    static std::unique_ptr<MemoryReader> Open(QByteArrayView data)
    {
        return std::make_unique<MemoryReader>(data, QByteArrayLiteral("gif"));
    }

    QByteArrayView data_;
    QList<int> delays_;
    int plays_;
    std::unique_ptr<MemoryReader> reader_;
    qsizetype index_ = 0;  // of the next frame
};

// When Qt cannot give the size, the header is damaged, or larger than Qt
// reads (BMP: 16384 x 16384).
QString HeaderError(const QImageReader& reader)
{
    return reader.error() == QImageReader::UnknownError
               ? QStringLiteral("Qt cannot read the header")
               : reader.errorString();
}

// The size in the header. A BMP stored top-down has its height negative there,
// which Qt gives as it is, though it reads the image the right way up
// (docs/milestones/M31-bug-fixes.md).
QSize HeaderSize(QImageReader& reader, const QByteArray& format)
{
    QSize size = reader.size();
    if (format == "bmp" && size.height() < 0 && size.height() > std::numeric_limits<int>::min()) {
        size.setHeight(-size.height());
    }
    return size;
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
    const QSize size = HeaderSize(reader, format_);
    if (!size.isValid()) {
        SetDecodeError(error, LoadError::Reason::Corrupt, HeaderError(reader));
        return std::nullopt;
    }
    ImageInfo info;
    info.size = size;  // as stored: Qt turns TIFF images when reading them
    info.orientation = OrientationOf(reader.transformation());
    if (format_ == "gif") {
        // The frames it plays: of a file cut short, the whole ones (M12).
        info.frame_count = std::max(ScanGif(data).whole_frames, 1);
        info.animated = info.frame_count > 1;
    }
    return info;
}

qint64 QtDecoder::DecodeMemory(QByteArrayView data, const ImageInfo& info,
                               const DecodeOptions& options) const
{
    const QSize size = DecodedSize(data, info, options);
    // The image as Qt decodes it, then converted to 4 bytes a pixel: 8 for a
    // TIFF of 16-bit samples, 16 of 32-bit float ones (docs/milestones/
    // M24-core-fixes.md); at least 4 (8-bit formats, indexed ones).
    MemoryReader memory(data, format_);
    const QImage::Format format = memory.Get().imageFormat();
    const int decoded =
        format != QImage::Format_Invalid ? QImage::toPixelFormat(format).bitsPerPixel() / 8 : 4;
    return ImageBytes(size) / 4 * (std::max(decoded, 4) + 4);
}

std::optional<DecodedImage> QtDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                              DecodeError* error) const
{
    MemoryReader memory(data, format_);
    QImageReader& reader = memory.Get();
    const QSize size = HeaderSize(reader, format_);
    if (!size.isValid()) {
        SetDecodeError(error, LoadError::Reason::Corrupt, HeaderError(reader));
        return std::nullopt;
    }
    if (options.max_pixels > 0 && qint64(size.width()) * size.height() > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(size.width()).arg(size.height()));
        return std::nullopt;
    }
    reader.setAutoTransform(true);
    const QImage image = reader.read();
    if (image.isNull()) {
        SetDecodeError(error,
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
        SetDecodeError(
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
        // The frames it plays: of a file cut short, the whole ones. The
        // others: AnimationDecoder (M12).
        decoded.frame_count = std::max(gif.whole_frames, 1);
        if (decoded.frame_count > 1) {
            decoded.plays = GifPlays(gif);
            decoded.delays_ms = gif.delays;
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

std::unique_ptr<FrameReader> QtDecoder::OpenFrames(QByteArrayView data,
                                                   const DecodeOptions& options,
                                                   DecodeError* error) const
{
    if (format_ != "gif") {
        return ImageDecoder::OpenFrames(data, options, error);
    }
    MemoryReader memory(data, format_);
    const QSize size = memory.Get().size();
    if (!size.isValid()) {
        SetDecodeError(error, LoadError::Reason::Corrupt, HeaderError(memory.Get()));
        return nullptr;
    }
    if (options.max_pixels > 0 && qint64(size.width()) * size.height() > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(size.width()).arg(size.height()));
        return nullptr;
    }
    const GifStructure gif = ScanGif(data);
    if (gif.whole_frames == 0) {
        SetDecodeError(error, LoadError::Reason::Corrupt, QStringLiteral("no whole frame"));
        return nullptr;
    }
    return std::make_unique<GifFrames>(data, gif.delays, GifPlays(gif));
}

}  // namespace tsuzuku
