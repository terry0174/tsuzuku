#include "image/decoders/WebpDecoder.h"

#include <QColor>
#include <QSysInfo>

#include <algorithm>
#include <cstring>

#include <webp/decode.h>
#include <webp/demux.h>

#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

const uint8_t* Bytes(QByteArrayView data)
{
    return reinterpret_cast<const uint8_t*>(data.data());
}

QString StatusText(VP8StatusCode status)
{
    switch (status) {
        case VP8_STATUS_OK:
            return QStringLiteral("no error");
        case VP8_STATUS_OUT_OF_MEMORY:
            return QStringLiteral("out of memory");
        case VP8_STATUS_INVALID_PARAM:
            return QStringLiteral("invalid parameter");
        case VP8_STATUS_BITSTREAM_ERROR:
            return QStringLiteral("bitstream error");
        case VP8_STATUS_UNSUPPORTED_FEATURE:
            return QStringLiteral("unsupported feature");
        case VP8_STATUS_SUSPENDED:
            return QStringLiteral("the data ends early");
        case VP8_STATUS_USER_ABORT:
            return QStringLiteral("aborted");
        case VP8_STATUS_NOT_ENOUGH_DATA:
            return QStringLiteral("not enough data");
    }
    return QStringLiteral("unknown error");
}

LoadError::Reason ReasonFor(VP8StatusCode status)
{
    if (status == VP8_STATUS_OUT_OF_MEMORY) {
        return LoadError::Reason::OutOfMemory;
    }
    if (status == VP8_STATUS_UNSUPPORTED_FEATURE) {
        return LoadError::Reason::UnsupportedFormat;
    }
    return LoadError::Reason::Corrupt;
}

// Premultiplied BGRA is QImage's Format_ARGB32_Premultiplied on little-endian
// machines; premultiplied ARGB on big-endian ones.
WEBP_CSP_MODE PremultipliedMode()
{
    return QSysInfo::ByteOrder == QSysInfo::LittleEndian ? MODE_bgrA : MODE_Argb;
}

// The demuxer for the chunks around the image: ICC profile, frame count. It
// also reads a file cut short (WebPDemuxPartial), whose profile, before the
// image, is then still there.
struct Demuxer {
    explicit Demuxer(QByteArrayView data)
    {
        const WebPData webp{Bytes(data), static_cast<size_t>(data.size())};
        WebPDemuxState state = WEBP_DEMUX_PARSE_ERROR;
        demuxer = WebPDemuxPartial(&webp, &state);
    }
    ~Demuxer() { WebPDemuxDelete(demuxer); }
    Demuxer(const Demuxer&) = delete;
    Demuxer& operator=(const Demuxer&) = delete;

    QByteArray IccProfile() const
    {
        WebPChunkIterator chunk;
        if (demuxer == nullptr || !WebPDemuxGetChunk(demuxer, "ICCP", 1, &chunk)) {
            return {};
        }
        QByteArray profile(reinterpret_cast<const char*>(chunk.chunk.bytes),
                           static_cast<qsizetype>(chunk.chunk.size));
        WebPDemuxReleaseChunkIterator(&chunk);
        return profile;
    }

    int FrameCount() const
    {
        return demuxer == nullptr ? 1
                                  : static_cast<int>(WebPDemuxGetI(demuxer, WEBP_FF_FRAME_COUNT));
    }

    WebPDemuxer* demuxer = nullptr;
};

std::optional<DecodedImage> DecodeFirstFrame(QByteArrayView data, const DecodeOptions& options,
                                             DecodeError* error)
{
    const WebPData webp{Bytes(data), static_cast<size_t>(data.size())};
    WebPAnimDecoderOptions decoder_options;
    if (!WebPAnimDecoderOptionsInit(&decoder_options)) {
        SetDecodeError(error, LoadError::Reason::Other,
                       QStringLiteral("cannot initialize libwebp"));
        return std::nullopt;
    }
    decoder_options.color_mode = PremultipliedMode();
    decoder_options.use_threads = 0;
    WebPAnimDecoder* decoder = WebPAnimDecoderNew(&webp, &decoder_options);
    if (decoder == nullptr) {
        SetDecodeError(error, LoadError::Reason::Corrupt, QStringLiteral("invalid animation"));
        return std::nullopt;
    }
    std::optional<DecodedImage> result;
    WebPAnimInfo info;
    uint8_t* canvas = nullptr;
    int timestamp = 0;
    if (!WebPAnimDecoderGetInfo(decoder, &info)) {
        SetDecodeError(error, LoadError::Reason::Corrupt, QStringLiteral("invalid animation"));
    } else if (options.max_pixels > 0 &&
               qint64(info.canvas_width) * info.canvas_height > options.max_pixels) {
        SetDecodeError(
            error, LoadError::Reason::TooLarge,
            QStringLiteral("%1 x %2 pixels").arg(info.canvas_width).arg(info.canvas_height));
    } else if (!WebPAnimDecoderGetNext(decoder, &canvas, &timestamp)) {
        SetDecodeError(error, LoadError::Reason::Corrupt,
                       QStringLiteral("cannot decode the first frame"));
    } else {
        const auto width = static_cast<int>(info.canvas_width);
        const auto height = static_cast<int>(info.canvas_height);
        QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) {
            SetDecodeError(error, LoadError::Reason::OutOfMemory,
                           QStringLiteral("cannot allocate the canvas"));
        } else {
            for (int y = 0; y < height; ++y) {
                std::memcpy(image.scanLine(y), canvas + qsizetype(y) * width * 4,
                            static_cast<size_t>(width) * 4);
            }
            DecodedImage decoded;
            decoded.image = image;
            decoded.frame_count = std::max(static_cast<int>(info.frame_count), 1);
            if (decoded.frame_count > 1) {  // some tools write animations of one frame
                decoded.warnings << QStringLiteral(
                                        "animation of %1 frames: showing the first frame")
                                        .arg(decoded.frame_count);
            }
            result = decoded;
        }
    }
    WebPAnimDecoderDelete(decoder);
    return result;
}

}  // namespace

QString WebpDecoder::GetName() const
{
    return QStringLiteral("libwebp ") + LibwebpVersion();
}

std::optional<ImageInfo> WebpDecoder::ReadInfo(QByteArrayView data, DecodeError* error) const
{
    WebPBitstreamFeatures features;
    const VP8StatusCode status =
        WebPGetFeatures(Bytes(data), static_cast<size_t>(data.size()), &features);
    if (status != VP8_STATUS_OK) {
        SetDecodeError(error, ReasonFor(status), StatusText(status));
        return std::nullopt;
    }
    ImageInfo info;
    info.size = QSize(features.width, features.height);
    info.frame_count = features.has_animation ? Demuxer(data).FrameCount() : 1;
    return info;
}

std::optional<DecodedImage> WebpDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                                DecodeError* error) const
{
    WebPBitstreamFeatures features;
    const VP8StatusCode status =
        WebPGetFeatures(Bytes(data), static_cast<size_t>(data.size()), &features);
    if (status != VP8_STATUS_OK) {
        SetDecodeError(error, ReasonFor(status), StatusText(status));
        return std::nullopt;
    }
    // For an animation, the size is the canvas of the VP8X chunk, which
    // libwebp's animation decoder allocates as a whole at once: check first.
    if (options.max_pixels > 0 && qint64(features.width) * features.height > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(features.width).arg(features.height));
        return std::nullopt;
    }
    if (features.has_animation) {
        std::optional<DecodedImage> decoded = DecodeFirstFrame(data, options, error);
        if (decoded) {
            decoded->icc_profile = Demuxer(data).IccProfile();
        }
        return decoded;
    }
    QImage image(features.width, features.height, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot allocate %1 x %2 pixels")
                           .arg(features.width)
                           .arg(features.height));
        return std::nullopt;
    }
    // Rows a file cut short does not reach: transparent, or opaque grey (as
    // PNG) without alpha, so that the Format_RGB32 image below stays opaque.
    image.fill(features.has_alpha ? QColor(Qt::transparent) : QColor(128, 128, 128));
    // Decoded incrementally, straight into the image: a file cut short still
    // gives the rows before the cut.
    WebPIDecoder* decoder =
        WebPINewRGB(PremultipliedMode(), image.bits(), static_cast<size_t>(image.sizeInBytes()),
                    static_cast<int>(image.bytesPerLine()));
    if (decoder == nullptr) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot start the decoder"));
        return std::nullopt;
    }
    const VP8StatusCode update =
        WebPIUpdate(decoder, Bytes(data), static_cast<size_t>(data.size()));
    int last_y = 0;
    const bool has_rows = WebPIDecGetRGB(decoder, &last_y, nullptr, nullptr, nullptr) != nullptr;
    WebPIDelete(decoder);

    DecodedImage decoded;
    if (update == VP8_STATUS_SUSPENDED && has_rows && last_y > 0) {
        decoded.warnings
            << QStringLiteral("truncated after %1 of %2 rows").arg(last_y).arg(features.height);
    } else if (update != VP8_STATUS_OK) {
        SetDecodeError(error, ReasonFor(update), StatusText(update));
        return std::nullopt;
    }
    // Without alpha every pixel is opaque: the same bytes as Format_RGB32.
    if (!features.has_alpha && !image.reinterpretAsFormat(QImage::Format_RGB32)) {
        image = image.convertToFormat(QImage::Format_RGB32);
    }
    decoded.image = image;
    decoded.icc_profile = Demuxer(data).IccProfile();
    return decoded;
}

}  // namespace tsuzuku
