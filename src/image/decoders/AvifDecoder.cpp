#include "image/decoders/AvifDecoder.h"

#include <QSysInfo>

#include <algorithm>
#include <memory>

#include <avif/avif.h>

#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

struct DecoderDeleter {
    void operator()(avifDecoder* decoder) const { avifDecoderDestroy(decoder); }
};
using Decoder = std::unique_ptr<avifDecoder, DecoderDeleter>;

// The error of a libavif result, with the decoder's diagnostic if any.
void FailWith(DecodeError* error, avifResult result, const avifDecoder* decoder)
{
    QString message = QString::fromUtf8(avifResultToString(result));
    if (decoder != nullptr && decoder->diag.error[0] != '\0') {
        message += QStringLiteral(": ") + QString::fromUtf8(decoder->diag.error);
    }
    LoadError::Reason reason = LoadError::Reason::Corrupt;
    if (result == AVIF_RESULT_OUT_OF_MEMORY) {
        reason = LoadError::Reason::OutOfMemory;
    } else if (result == AVIF_RESULT_NOT_IMPLEMENTED || result == AVIF_RESULT_NO_CODEC_AVAILABLE) {
        reason = LoadError::Reason::UnsupportedFormat;
    }
    SetDecodeError(error, reason, message);
}

// Reads the boxes; no pixels are decoded yet, so the size can be checked
// first. dav1d decodes with up to threads threads.
Decoder Parse(QByteArrayView data, int threads, DecodeError* error)
{
    Decoder decoder(avifDecoderCreate());
    if (!decoder) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot create the decoder"));
        return nullptr;
    }
    decoder->maxThreads = std::max(1, threads);
    // Accept files that miss boxes the specification requires but decoders do
    // not need (pixi, for example), as browsers do.
    decoder->strictFlags = AVIF_STRICT_DISABLED;
    decoder->ignoreExif = AVIF_TRUE;
    decoder->ignoreXMP = AVIF_TRUE;
    avifResult result =
        avifDecoderSetIOMemory(decoder.get(), reinterpret_cast<const uint8_t*>(data.data()),
                               static_cast<size_t>(data.size()));
    if (result == AVIF_RESULT_OK) {
        result = avifDecoderParse(decoder.get());
    }
    if (result != AVIF_RESULT_OK) {
        FailWith(error, result, decoder.get());
        return nullptr;
    }
    return decoder;
}

// irot turns anticlockwise in quarter turns, then imir mirrors (axis 0: top and
// bottom exchanged, as EXIF 4; axis 1: left and right, as EXIF 2): the same
// transforms as these EXIF orientations.
Orientation OrientationOf(const avifImage* image)
{
    static constexpr int kExif[4][3] = {
        // no mirror, axis 0, axis 1
        {1, 4, 2},  // no turn
        {8, 5, 7},  // 90 degrees anticlockwise
        {3, 2, 4},  // 180 degrees
        {6, 7, 5},  // 270 degrees anticlockwise: 90 clockwise
    };
    const int angle =
        (image->transformFlags & AVIF_TRANSFORM_IROT) != 0 ? image->irot.angle % 4 : 0;
    const int mirror =
        (image->transformFlags & AVIF_TRANSFORM_IMIR) != 0 ? 1 + (image->imir.axis & 1) : 0;
    return static_cast<Orientation>(kExif[angle][mirror]);
}

// The colour space CICP codes declare, when it is not sRGB; warning says when
// it cannot be shown correctly.
QColorSpace DeclaredColorSpace(const avifImage* image, QString* warning)
{
    QColorSpace::Primaries primaries = QColorSpace::Primaries::SRgb;
    switch (image->colorPrimaries) {
        case AVIF_COLOR_PRIMARIES_BT709:
        case AVIF_COLOR_PRIMARIES_UNSPECIFIED:
            break;
        case AVIF_COLOR_PRIMARIES_SMPTE432:
            primaries = QColorSpace::Primaries::DciP3D65;
            break;
        case AVIF_COLOR_PRIMARIES_BT2020:
            primaries = QColorSpace::Primaries::Bt2020;
            break;
        default:
            *warning = QStringLiteral("colour primaries %1 are not converted")
                           .arg(static_cast<int>(image->colorPrimaries));
            return {};
    }
    QColorSpace::TransferFunction transfer = QColorSpace::TransferFunction::SRgb;
    switch (image->transferCharacteristics) {
        case AVIF_TRANSFER_CHARACTERISTICS_SRGB:
        case AVIF_TRANSFER_CHARACTERISTICS_UNSPECIFIED:
            break;
        case AVIF_TRANSFER_CHARACTERISTICS_BT709:
        case AVIF_TRANSFER_CHARACTERISTICS_BT601:
        case AVIF_TRANSFER_CHARACTERISTICS_BT2020_10BIT:
        case AVIF_TRANSFER_CHARACTERISTICS_BT2020_12BIT:
            transfer = QColorSpace::TransferFunction::Bt2020;  // the same curve
            break;
        case AVIF_TRANSFER_CHARACTERISTICS_LINEAR:
            transfer = QColorSpace::TransferFunction::Linear;
            break;
        case AVIF_TRANSFER_CHARACTERISTICS_SMPTE2084:
        case AVIF_TRANSFER_CHARACTERISTICS_HLG:
            *warning = QStringLiteral("HDR image shown without tone mapping");
            return {};
        default:
            *warning = QStringLiteral("transfer characteristics %1 are not converted")
                           .arg(static_cast<int>(image->transferCharacteristics));
            return {};
    }
    if (primaries == QColorSpace::Primaries::SRgb &&
        transfer == QColorSpace::TransferFunction::SRgb) {
        return {};  // sRGB: nothing to convert
    }
    return QColorSpace(primaries, transfer);
}

}  // namespace

QString AvifDecoder::GetName() const
{
    return QStringLiteral("libavif ") + LibavifVersion();
}

std::optional<ImageInfo> AvifDecoder::ReadInfo(QByteArrayView data, DecodeError* error) const
{
    const Decoder decoder = Parse(data, 1, error);
    if (!decoder) {
        return std::nullopt;
    }
    ImageInfo info;
    info.size =
        QSize(static_cast<int>(decoder->image->width), static_cast<int>(decoder->image->height));
    info.orientation = OrientationOf(decoder->image);
    info.frame_count = decoder->imageCount;
    return info;
}

std::optional<DecodedImage> AvifDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                                DecodeError* error) const
{
    const Decoder decoder = Parse(data, options.threads, error);
    if (!decoder) {
        return std::nullopt;
    }
    const avifImage* header = decoder->image;
    const qint64 pixels = qint64(header->width) * header->height;
    if (options.max_pixels > 0 && pixels > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(header->width).arg(header->height));
        return std::nullopt;
    }
    avifResult result = avifDecoderNextImage(decoder.get());
    if (result != AVIF_RESULT_OK) {
        FailWith(error, result, decoder.get());
        return std::nullopt;
    }
    const avifImage* frame = decoder->image;
    const bool alpha = decoder->alphaPresent != AVIF_FALSE;
    QImage image(static_cast<int>(frame->width), static_cast<int>(frame->height),
                 alpha ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    if (image.isNull()) {
        SetDecodeError(
            error, LoadError::Reason::OutOfMemory,
            QStringLiteral("cannot allocate %1 x %2 pixels").arg(frame->width).arg(frame->height));
        return std::nullopt;
    }
    avifRGBImage rgb;
    avifRGBImageSetDefaults(&rgb, frame);
    // QImage's 0xAARRGGBB: B, G, R, A in memory on little-endian machines.
    rgb.format =
        QSysInfo::ByteOrder == QSysInfo::LittleEndian ? AVIF_RGB_FORMAT_BGRA : AVIF_RGB_FORMAT_ARGB;
    rgb.depth = 8;
    rgb.alphaPremultiplied = alpha ? AVIF_TRUE : AVIF_FALSE;
    rgb.pixels = image.bits();
    rgb.rowBytes = static_cast<uint32_t>(image.bytesPerLine());
    result = avifImageYUVToRGB(frame, &rgb);
    if (result != AVIF_RESULT_OK) {
        FailWith(error, result, decoder.get());
        return std::nullopt;
    }

    DecodedImage decoded;
    decoded.image = image;
    decoded.orientation = OrientationOf(frame);
    decoded.bit_depth = static_cast<int>(frame->depth);
    decoded.frame_count = decoder->imageCount;
    if (frame->icc.size > 0) {
        decoded.icc_profile = QByteArray(reinterpret_cast<const char*>(frame->icc.data),
                                         static_cast<qsizetype>(frame->icc.size));
    } else {
        QString warning;
        decoded.declared_color_space = DeclaredColorSpace(frame, &warning);
        if (!warning.isEmpty()) {
            decoded.warnings << warning;
        }
    }
    if (decoder->imageCount > 1) {
        decoded.warnings << QStringLiteral("image sequence of %1 frames: showing the first frame")
                                .arg(decoder->imageCount);
    }
    return decoded;
}

}  // namespace tsuzuku
