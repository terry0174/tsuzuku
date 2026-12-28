#include "image/decoders/AvifDecoder.h"

#include <QSysInfo>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <utility>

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
    } else if (result == AVIF_RESULT_BMFF_PARSE_FAILED &&
               message.contains(QLatin1String("dimensions are too large"))) {
        // More pixels than libavif decodes, whatever the pixel limit: not
        // supported, saying how many it does (M31.5, IMD-06).
        reason = LoadError::Reason::UnsupportedFormat;
        message = QStringLiteral("AVIF images of more than %1 pixels are not decoded (%2)")
                      .arg(AVIF_DEFAULT_IMAGE_SIZE_LIMIT)
                      .arg(message);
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
    // Edges of any length (a long strip), the pixels within libavif's limit
    // and the pixel limit (M31.5, IMD-06: "damaged" past 32768).
    decoder->imageDimensionLimit = 0;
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

// Whether the canvas of the parsed decoder has more pixels than max_pixels
// (0: no limit); error says so.
bool IsTooLarge(const avifDecoder* decoder, qint64 max_pixels, DecodeError* error)
{
    const avifImage* header = decoder->image;
    if (max_pixels > 0 && qint64(header->width) * header->height > max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(header->width).arg(header->height));
        return true;
    }
    return false;
}

// The image the decoder has decoded last (avifDecoderNextImage()), in 8 bits
// per channel, with its orientation and colour space still to apply.
std::optional<DecodedImage> Convert(avifDecoder* decoder, DecodeError* error)
{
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
    const avifResult result = avifImageYUVToRGB(frame, &rgb);
    if (result != AVIF_RESULT_OK) {
        FailWith(error, result, decoder);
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
    return decoded;
}

// How many times an image sequence plays, 0 for forever: the file counts
// the repeats after the first time; unknown is taken as forever.
int AvifPlays(const avifDecoder* decoder)
{
    const int repeats = decoder->repetitionCount;
    return repeats < 0 ? 0 : repeats + 1;
}

// A duration of the file, in seconds, in milliseconds (rounded): at most
// what an int holds, none for a damaged one.
int Milliseconds(double seconds)
{
    const double ms = std::round(seconds * 1000.0);
    if (!(ms > 0.0)) {
        return 0;
    }
    return static_cast<int>(std::min(ms, static_cast<double>(std::numeric_limits<int>::max())));
}

// The frames of an image sequence, each with its duration (rounded to the
// millisecond).
class AvifFrames : public FrameReader {
public:
    explicit AvifFrames(Decoder decoder) : decoder_(std::move(decoder)) {}

    int GetFrameCount() const override { return decoder_->imageCount; }
    int GetPlays() const override { return AvifPlays(decoder_.get()); }

    std::optional<DecodedFrame> Next(DecodeError* error) override
    {
        const avifResult result = avifDecoderNextImage(decoder_.get());
        if (result == AVIF_RESULT_NO_IMAGES_REMAINING) {
            return std::nullopt;
        }
        if (result != AVIF_RESULT_OK) {
            FailWith(error, result, decoder_.get());
            return std::nullopt;
        }
        std::optional<DecodedImage> image = Convert(decoder_.get(), error);
        if (!image) {
            return std::nullopt;
        }
        DecodedFrame frame;
        frame.image = std::move(*image);
        frame.delay_ms = Milliseconds(decoder_->imageTiming.duration);
        return frame;
    }

    bool Rewind(DecodeError* error) override
    {
        const avifResult result = avifDecoderReset(decoder_.get());
        if (result != AVIF_RESULT_OK) {
            FailWith(error, result, decoder_.get());
            return false;
        }
        return true;
    }

private:
    Decoder decoder_;
};

// dav1d's limit for the image as decoded, as the pixel limit is for the size
// the file says, which the image is then scaled to (docs/milestones/
// M31-bug-fixes.md). Set once the boxes are read: libavif refuses larger
// items as unsupported while it reads them.
void LimitDecodedSize(avifDecoder* decoder, qint64 max_pixels)
{
    if (max_pixels > 0) {
        decoder->imageSizeLimit =
            static_cast<uint32_t>(std::min<qint64>(max_pixels, AVIF_DEFAULT_IMAGE_SIZE_LIMIT));
    }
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
    info.animated = decoder->imageCount > 1;
    return info;
}

qint64 AvifDecoder::DecodeMemory(QByteArrayView data, const ImageInfo& info,
                                 const DecodeOptions& options) const
{
    // Three planes of up to 16 bits a sample besides the 8-bit image: one
    // and a half times as much.
    const qint64 image = ImageBytes(DecodedSize(data, info, options));
    return image + image * 3 / 2;
}

std::optional<DecodedImage> AvifDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                                DecodeError* error) const
{
    const Decoder decoder = Parse(data, options.threads, error);
    if (!decoder || IsTooLarge(decoder.get(), options.max_pixels, error)) {
        return std::nullopt;
    }
    LimitDecodedSize(decoder.get(), options.max_pixels);
    const avifResult result = avifDecoderNextImage(decoder.get());
    if (result != AVIF_RESULT_OK) {
        FailWith(error, result, decoder.get());
        return std::nullopt;
    }
    // The first frame; the others: OpenFrames().
    std::optional<DecodedImage> decoded = Convert(decoder.get(), error);
    if (decoded && decoded->frame_count > 1) {
        decoded->plays = AvifPlays(decoder.get());
        // The track's length, not the frames' times: libavif works each out
        // from the table of times, adding up those before it.
        decoded->loop_ms = Milliseconds(decoder->duration);
    }
    return decoded;
}

std::unique_ptr<FrameReader> AvifDecoder::OpenFrames(QByteArrayView data,
                                                     const DecodeOptions& options,
                                                     DecodeError* error) const
{
    Decoder decoder = Parse(data, options.threads, error);
    if (!decoder || IsTooLarge(decoder.get(), options.max_pixels, error)) {
        return nullptr;
    }
    LimitDecodedSize(decoder.get(), options.max_pixels);
    return std::make_unique<AvifFrames>(std::move(decoder));
}

}  // namespace tsuzuku
