#include "image/decoders/JpegDecoder.h"

#include <QColor>
#include <QSysInfo>

#include <climits>
#include <cstring>
#include <memory>

#include <turbojpeg.h>

#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

// More progressive scans than this is a denial-of-service file
// (libjpeg-turbo's own suggestion for untrusted input).
constexpr int kScanLimit = 500;

struct HandleDeleter {
    void operator()(void* handle) const { tj3Destroy(handle); }
};
using Handle = std::unique_ptr<void, HandleDeleter>;

const unsigned char* Bytes(QByteArrayView data)
{
    return reinterpret_cast<const unsigned char*>(data.data());
}

QString ErrorText(tjhandle handle)
{
    return QString::fromUtf8(tj3GetErrorStr(handle));
}

struct Header {
    int width = 0;
    int height = 0;
    int colorspace = TJCS_RGB;
    int precision = 8;
    bool lossless = false;  // lossless JPEG (SOF3), which cannot be decoded smaller
    bool progressive = false;
    int subsampling = TJSAMP_UNKNOWN;
};

std::optional<Header> ReadHeader(tjhandle handle, QByteArrayView data, DecodeError* error)
{
    // libjpeg-turbo fails also when reading the header met only a warning
    // (for example bytes too many before a marker), the header read all the
    // same. Such a file is read on, as other viewers do (M22: it was
    // "corrupt"); decoding it reports the warning again.
    if (tj3DecompressHeader(handle, Bytes(data), static_cast<size_t>(data.size())) != 0 &&
        tj3GetErrorCode(handle) != TJERR_WARNING) {
        SetDecodeError(error, LoadError::Reason::Corrupt, ErrorText(handle));
        return std::nullopt;
    }
    Header header{tj3Get(handle, TJPARAM_JPEGWIDTH),     tj3Get(handle, TJPARAM_JPEGHEIGHT),
                  tj3Get(handle, TJPARAM_COLORSPACE),    tj3Get(handle, TJPARAM_PRECISION),
                  tj3Get(handle, TJPARAM_LOSSLESS) == 1, tj3Get(handle, TJPARAM_PROGRESSIVE) == 1,
                  tj3Get(handle, TJPARAM_SUBSAMP)};
    if (header.width <= 0 || header.height <= 0) {
        SetDecodeError(error, LoadError::Reason::Corrupt, QStringLiteral("invalid image size"));
        return std::nullopt;
    }
    // After a warning, a failure is reported as the warning too. One that
    // left no color space (two components, which libjpeg-turbo cannot
    // decode) is corrupt, as without the warning (M22's review: decoded as an
    // image all gray).
    if (header.colorspace == TJCS_DEFAULT) {
        SetDecodeError(error, LoadError::Reason::Corrupt, ErrorText(handle));
        return std::nullopt;
    }
    return header;
}

// The smallest scaling factor of libjpeg-turbo whose result still covers the
// image fitted in box (FitWithin), so that scaling it down to that size keeps
// the quality; no scaling when the image fits already. The result has the
// size of TJSCALED(), which rounds up: a factor of at least box / image in
// either dimension covers the fitted size in both.
tjscalingfactor ScalingFor(const Header& header, QSize box)
{
    tjscalingfactor best = TJUNSCALED;
    if (box.isEmpty() || header.lossless ||
        (header.width <= box.width() && header.height <= box.height())) {
        return best;
    }
    int count = 0;
    const tjscalingfactor* factors = tj3GetScalingFactors(&count);
    for (int i = 0; factors != nullptr && i < count; ++i) {
        const tjscalingfactor factor = factors[i];
        const bool covers =
            qint64(factor.num) * header.width >= qint64(box.width()) * factor.denom ||
            qint64(factor.num) * header.height >= qint64(box.height()) * factor.denom;
        const bool smaller = qint64(factor.num) * best.denom < qint64(best.num) * factor.denom;
        if (covers && smaller) {
            best = factor;
        }
    }
    return best;
}

// The size a JPEG of header decodes to for box (ScalingFor()), as stored.
QSize ScaledSize(const Header& header, QSize box)
{
    const tjscalingfactor scaling = ScalingFor(header, box);
    return QSize(TJSCALED(header.width, scaling), TJSCALED(header.height, scaling));
}

Handle MakeDecompressor(DecodeError* error)
{
    Handle handle(tj3Init(TJINIT_DECOMPRESS));
    if (!handle) {
        SetDecodeError(error, LoadError::Reason::Other,
                       QStringLiteral("cannot initialize TurboJPEG"));
    }
    return handle;
}

}  // namespace

QString JpegDecoder::GetName() const
{
    return QStringLiteral("libjpeg-turbo ") + LibjpegTurboVersion();
}

std::optional<ImageInfo> JpegDecoder::ReadInfo(QByteArrayView data, DecodeError* error) const
{
    const Handle handle = MakeDecompressor(error);
    if (!handle) {
        return std::nullopt;
    }
    const std::optional<Header> header = ReadHeader(handle.get(), data, error);
    if (!header) {
        return std::nullopt;
    }
    ImageInfo info;
    info.size = QSize(header->width, header->height);
    info.orientation =
        ReadExifOrientation(ScanJpegMetadata(data).exif).value_or(Orientation::Normal);
    return info;
}

QSize JpegDecoder::DecodedSize(QByteArrayView data, const ImageInfo& info,
                               const DecodeOptions& options) const
{
    if (!options.target_size) {
        return info.size;
    }
    const Handle handle = MakeDecompressor(nullptr);
    const std::optional<Header> header =
        handle ? ReadHeader(handle.get(), data, nullptr) : std::nullopt;
    return header ? ScaledSize(*header, *options.target_size) : info.size;
}

qint64 JpegDecoder::DecodeMemory(QByteArrayView data, const ImageInfo& info,
                                 const DecodeOptions& options) const
{
    // The header read once, for the size and the coefficients (M18.5's
    // review: DecodedSize() read it again).
    const Handle handle = MakeDecompressor(nullptr);
    const std::optional<Header> header =
        handle ? ReadHeader(handle.get(), data, nullptr) : std::nullopt;
    if (!header) {
        return ImageBytes(info.size);
    }
    const qint64 image =
        ImageBytes(options.target_size ? ScaledSize(*header, *options.target_size) : info.size);
    if (!header->progressive) {
        return image;  // a baseline JPEG decodes a few rows at a time
    }
    // The coefficients of the whole image, 2 bytes each, for every sample.
    double samples = 3.0;  // 4:4:4, or not known
    if (header->colorspace == TJCS_CMYK || header->colorspace == TJCS_YCCK) {
        samples = 4.0;
    } else if (header->subsampling == TJSAMP_GRAY) {
        samples = 1.0;
    } else if (header->subsampling == TJSAMP_420 || header->subsampling == TJSAMP_411 ||
               header->subsampling == TJSAMP_441) {
        samples = 1.5;
    } else if (header->subsampling == TJSAMP_422 || header->subsampling == TJSAMP_440) {
        samples = 2.0;
    }
    const qint64 pixels = qint64(header->width) * header->height;
    return image + qint64(double(pixels) * samples * 2.0);
}

std::optional<DecodedImage> JpegDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                                DecodeError* error) const
{
    const Handle handle = MakeDecompressor(error);
    if (!handle) {
        return std::nullopt;
    }
    tj3Set(handle.get(), TJPARAM_SAVEMARKERS, 2);  // extract the ICC profile
    tj3Set(handle.get(), TJPARAM_SCANLIMIT, kScanLimit);
    if (options.max_pixels > 0) {
        tj3Set(handle.get(), TJPARAM_MAXPIXELS,
               static_cast<int>(qMin<qint64>(options.max_pixels, INT_MAX)));
    }
    const std::optional<Header> header = ReadHeader(handle.get(), data, error);
    if (!header) {
        return std::nullopt;
    }
    if (header->precision != 8) {
        SetDecodeError(error, LoadError::Reason::UnsupportedFormat,
                       QStringLiteral("%1-bit JPEG is not supported").arg(header->precision));
        return std::nullopt;
    }
    if (options.max_pixels > 0 && qint64(header->width) * header->height > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(header->width).arg(header->height));
        return std::nullopt;
    }

    // Decoding smaller for a thumbnail is done by the IDCT, which also saves
    // most of its work. Lossless JPEG ignores the factor (ScalingFor() gives
    // none): the image is always allocated for what libjpeg-turbo writes.
    const tjscalingfactor scaling =
        options.target_size ? ScalingFor(*header, *options.target_size) : TJUNSCALED;
    if (tj3SetScalingFactor(handle.get(), scaling) != 0) {
        SetDecodeError(error, LoadError::Reason::Other, ErrorText(handle.get()));
        return std::nullopt;
    }
    const int width = TJSCALED(header->width, scaling);
    const int height = TJSCALED(header->height, scaling);

    const bool cmyk = header->colorspace == TJCS_CMYK || header->colorspace == TJCS_YCCK;
    const JpegMetadata metadata = ScanJpegMetadata(data);
    // Photoshop stores CMYK inverted (0 is full ink) and marks it with this
    // segment: inverted back once decoded.
    const bool inverted = cmyk && metadata.adobe;
    QImage image(width, height, cmyk ? QImage::Format_CMYK8888 : QImage::Format_RGB32);
    if (image.isNull()) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot allocate %1 x %2 pixels").arg(width).arg(height));
        return std::nullopt;
    }
    // Gray where nothing is written, as the other decoders do (M22: the
    // memory as it was showed). A truncated file stops writing with a
    // warning; so does an error after a warning, which libjpeg-turbo 3.2
    // reports as the warning: a progressive image has written nothing then.
    if (cmyk) {
        // The bytes C, M, Y, K of that gray (as Qt converts it), inverted
        // with the rest when the image is. QImage::fill() with a color
        // paints, which QPainter cannot on CMYK (M22's review: the memory as
        // it was showed, with QPainter's warnings).
        const uchar gray[4] = {uchar(inverted ? 255 : 0), uchar(inverted ? 255 : 0),
                               uchar(inverted ? 255 : 0), uchar(inverted ? 128 : 127)};
        quint32 pixel = 0;
        std::memcpy(&pixel, gray, sizeof(pixel));
        image.fill(pixel);
    } else {
        image.fill(QColor(128, 128, 128));
    }
    // Format_RGB32 is 0xffRRGGBB in native byte order: BGRA bytes on little-endian
    // machines. TurboJPEG fills the alpha byte with 255.
    const int pixel_format =
        cmyk ? TJPF_CMYK : (QSysInfo::ByteOrder == QSysInfo::LittleEndian ? TJPF_BGRA : TJPF_ARGB);
    DecodedImage decoded;
    if (tj3Decompress8(handle.get(), Bytes(data), static_cast<size_t>(data.size()), image.bits(),
                       static_cast<int>(image.bytesPerLine()), pixel_format) != 0) {
        if (tj3GetErrorCode(handle.get()) != TJERR_WARNING) {
            SetDecodeError(error, LoadError::Reason::Corrupt, ErrorText(handle.get()));
            return std::nullopt;
        }
        // For example "Premature end of JPEG file": what could be decoded is kept.
        decoded.warnings << ErrorText(handle.get());
    }

    if (inverted) {
        for (int y = 0; y < image.height(); ++y) {
            uchar* row = image.scanLine(y);
            for (qsizetype i = 0; i < 4 * qsizetype(image.width()); ++i) {
                row[i] = static_cast<uchar>(255 - row[i]);
            }
        }
    }
    unsigned char* icc = nullptr;
    size_t icc_size = 0;
    if (tj3GetICCProfile(handle.get(), &icc, &icc_size) == 0 && icc != nullptr) {
        decoded.icc_profile =
            QByteArray(reinterpret_cast<const char*>(icc), static_cast<qsizetype>(icc_size));
    }
    tj3Free(icc);

    decoded.image = image;
    decoded.orientation = ReadExifOrientation(metadata.exif).value_or(Orientation::Normal);
    return decoded;
}

JpegMetadata ScanJpegMetadata(QByteArrayView jpeg)
{
    JpegMetadata metadata;
    const auto byte = [jpeg](qsizetype i) {
        return static_cast<unsigned char>(jpeg[i]);
    };
    if (jpeg.size() < 4 || byte(0) != 0xFF || byte(1) != 0xD8) {
        return metadata;
    }
    qsizetype position = 2;
    while (position + 4 <= jpeg.size()) {
        if (byte(position) != 0xFF) {
            break;  // not a marker: malformed
        }
        const unsigned char marker = byte(position + 1);
        if (marker == 0xFF) {
            ++position;  // fill byte before a marker
            continue;
        }
        if (marker == 0xDA || marker == 0xD9) {
            break;  // start of scan, or end of image: no more metadata
        }
        const qsizetype length = (qsizetype(byte(position + 2)) << 8) | byte(position + 3);
        if (length < 2 || position + 2 + length > jpeg.size()) {
            break;
        }
        const QByteArrayView payload = jpeg.sliced(position + 4, length - 2);
        if (marker == 0xE1 && metadata.exif.isEmpty() &&
            payload.startsWith(QByteArrayView("Exif\0\0", 6))) {
            metadata.exif = payload.sliced(6);
        } else if (marker == 0xEE && payload.startsWith("Adobe")) {
            metadata.adobe = true;
        }
        position += 2 + length;
    }
    return metadata;
}

}  // namespace tsuzuku
