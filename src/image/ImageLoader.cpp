#include "image/ImageLoader.h"

#include <QColorSpace>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>

#include <algorithm>
#include <climits>
#include <utility>

#include "diagnostics/LogCategories.h"
#include "image/ColorManagement.h"
#include "image/Decoders.h"
#include "image/ImageDecoder.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

double Milliseconds(const QElapsedTimer& timer)
{
    return static_cast<double>(timer.nsecsElapsed()) / 1e6;
}

// Fills error (if any) and logs the failure.
std::nullopt_t Fail(LoadError failure, LoadError* error)
{
    failure.time = QDateTime::currentDateTime();
    qCWarning(lcImage).noquote() << failure.ToLogString();
    if (error != nullptr) {
        *error = std::move(failure);
    }
    return std::nullopt;
}

}  // namespace

ImageLoader::ImageLoader(Vfs& vfs) : vfs_(vfs)
{
    SetMaxPixels(kDefaultMaxPixels);
}

void ImageLoader::SetMaxPixels(qint64 max_pixels)
{
    const qint64 pixels = std::clamp<qint64>(max_pixels, 1, kLargestMaxPixels);
    max_pixels_ = pixels;
    // Qt compares the bytes of the image it allocates: up to 8 per pixel
    // (16-bit TIFF), in megabytes. 0 means no limit, which is kept.
    const qint64 megabytes = (pixels * 8 + (1 << 20) - 1) >> 20;
    const int needed = static_cast<int>(std::min<qint64>(megabytes, INT_MAX));
    const int current = QImageReader::allocationLimit();
    if (current != 0 && needed > current) {
        QImageReader::setAllocationLimit(needed);
    }
}

std::optional<LoadedImage> ImageLoader::Load(const VfsPath& path, LoadError* error) const
{
    QElapsedTimer timer;
    timer.start();
    const VfsData data = vfs_.Read(path, kMaxFileSize);
    if (data.error) {
        LoadError failure;
        failure.path = path;
        failure.stage = LoadError::Stage::Read;
        failure.reason = data.error->kind == VfsError::Kind::TooLarge
                             ? LoadError::Reason::TooLarge
                             : LoadError::Reason::ReadFailed;
        failure.read_error = data.error;
        return Fail(failure, error);
    }
    const double read_ms = Milliseconds(timer);
    std::optional<LoadedImage> loaded = Decode(path, data.bytes, error);
    if (loaded) {
        loaded->read_ms = read_ms;
    }
    return loaded;
}

std::optional<LoadedImage> ImageLoader::Decode(const VfsPath& path, QByteArrayView data,
                                               LoadError* error) const
{
    QElapsedTimer timer;
    timer.start();
    LoadError failure;
    failure.path = path;
    failure.stage = LoadError::Stage::Decode;
    const auto fail = [&failure, error](LoadError::Reason reason, const QString& message) {
        failure.reason = reason;
        failure.message = message;
        return Fail(failure, error);
    };
    if (data.isEmpty()) {
        return fail(LoadError::Reason::Corrupt, QStringLiteral("the file is empty"));
    }

    const ImageFormat format = SniffFormat(data);
    failure.detected_format = FormatName(format);
    DecodeError decode_error;
    const ImageDecoder* decoder = FindDecoder(format, &decode_error);
    if (decoder == nullptr) {
        return fail(decode_error.reason, decode_error.message);
    }
    failure.decoder = decoder->GetName();
    const std::optional<ImageInfo> info = decoder->ReadInfo(data, &decode_error);
    if (!info) {
        return fail(decode_error.reason, decode_error.message);
    }
    const qint64 max_pixels = max_pixels_;
    if (qint64(info->size.width()) * info->size.height() > max_pixels) {
        return fail(LoadError::Reason::TooLarge,
                    QStringLiteral("%1 x %2 pixels, more than the limit of %3 megapixels")
                        .arg(info->size.width())
                        .arg(info->size.height())
                        .arg(static_cast<double>(max_pixels) / 1e6));
    }
    std::optional<DecodedImage> decoded =
        decoder->Decode(data, DecodeOptions{max_pixels, std::nullopt}, &decode_error);
    if (!decoded) {
        return fail(decode_error.reason, decode_error.message);
    }

    LoadedImage loaded;
    loaded.format = format;
    loaded.decoder = failure.decoder;
    loaded.stored_size = info->size;
    loaded.orientation = info->orientation;
    loaded.bit_depth = decoded->bit_depth;
    loaded.frame_count = decoded->frame_count;
    loaded.warnings = decoded->warnings;
    // The decoded image is moved on, so that changing it does not copy it.
    QImage image;
    if (decoded->srgb) {
        image = std::move(decoded->image);
        image.setColorSpace(QColorSpace::SRgb);
        loaded.color_space = QStringLiteral("sRGB");
    } else {
        ColorConversion conversion = ConvertToSrgb(std::move(decoded->image), decoded->icc_profile,
                                                   decoded->declared_color_space);
        image = std::move(conversion.image);
        loaded.color_space = conversion.description;
        loaded.color_converted = conversion.converted;
        if (!conversion.warning.isEmpty()) {
            loaded.warnings << conversion.warning;
        }
    }
    // Some libraries turn the image themselves (libjxl, Qt for TIFF): what is
    // left to apply, not the file's orientation.
    const Orientation to_apply = decoded->orientation;
    decoded.reset();  // the decoded pixels are not needed any more
    loaded.image = image.isNull() ? image : ApplyOrientation(image, to_apply);
    if (loaded.image.isNull()) {
        return fail(LoadError::Reason::OutOfMemory, QStringLiteral("cannot convert %1 x %2 pixels")
                                                        .arg(info->size.width())
                                                        .arg(info->size.height()));
    }

    const QString extension = QFileInfo(path.GetName()).suffix();
    if (!extension.isEmpty() && !MatchesExtension(format, extension)) {
        loaded.warnings
            << QStringLiteral("extension .%1, actually %2").arg(extension, FormatName(format));
    }
    loaded.decode_ms = Milliseconds(timer);
    if (!loaded.warnings.isEmpty()) {
        qCWarning(lcImage).noquote()
            << QStringLiteral("Decoded with warnings: %1 [%2, %3] %4")
                   .arg(path.ToDisplayString(), FormatName(format), loaded.decoder,
                        loaded.warnings.join(QStringLiteral("; ")));
    }
    return loaded;
}

}  // namespace tsuzuku
