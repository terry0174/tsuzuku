#include "image/ImageLoader.h"

#include <QColorSpace>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QImageReader>

#include <algorithm>
#include <climits>
#include <new>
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

// As Fail(), for a header read in the background: logged as a debug message.
std::nullopt_t FailQuietly(LoadError failure, LoadError* error)
{
    failure.time = QDateTime::currentDateTime();
    qCDebug(lcImage).noquote() << "Header:" << failure.ToLogString();
    if (error != nullptr) {
        *error = std::move(failure);
    }
    return std::nullopt;
}

// Scales image down to fit in box with Qt's smooth scaling. The size comes
// from original, the image's own size, of which image may be a smaller
// decoding: every format gives a thumbnail of the same size. Never enlarges.
// Sets size to the size wanted and adds the time scaling took to ms; false
// when memory runs out.
bool ScaleToFit(QImage& image, QSize original, QSize box, QSize* size, double* ms)
{
    *size = FitWithin(original, box);
    if (image.width() < size->width() || image.height() < size->height()) {
        *size = FitWithin(image.size(), box);  // the decoder gave less than expected
    }
    if (image.size() == *size) {
        return true;
    }
    QElapsedTimer timer;
    timer.start();
    QImage scaled = image.scaled(*size, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    if (scaled.isNull()) {
        return false;
    }
    scaled.setColorSpace(image.colorSpace());
    image = std::move(scaled);
    *ms += Milliseconds(timer);
    return true;
}

// The box the decoders that decode smaller get, in the orientation the image
// is stored in: a thumbnail's, or the size a page is shown at when it is
// less than half of the image. Not shown larger: then a step that is not a
// halving (5/8, 3/4 of JPEG's) may be slower than decoding the whole image.
std::optional<QSize> StoredBox(const ImageInfo& info, const LoadOptions& options)
{
    if (options.fit_within) {
        return OrientedSize(*options.fit_within, info.orientation);
    }
    if (options.shown_within) {
        const QSize upright = OrientedSize(info.size, info.orientation);
        const QSize box = options.wide_turned && upright.width() > upright.height()
                              ? options.shown_within->transposed()
                              : *options.shown_within;
        const QSize shown = FitWithin(upright, box);
        if (2 * qint64(shown.width()) < upright.width() &&
            2 * qint64(shown.height()) < upright.height()) {
            return OrientedSize(box, info.orientation);
        }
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
    // Qt compares the bytes of the image it allocates: up to 16 per pixel
    // (a TIFF of 32-bit float samples, docs/milestones/M24-core-fixes.md),
    // in megabytes. 0 means no limit, which is kept.
    const qint64 megabytes = (pixels * 16 + (1 << 20) - 1) >> 20;
    const int needed = static_cast<int>(std::min<qint64>(megabytes, INT_MAX));
    const int current = QImageReader::allocationLimit();
    if (current != 0 && needed > current) {
        QImageReader::setAllocationLimit(needed);
    }
}

std::optional<LoadedImage> ImageLoader::Load(const VfsPath& path, LoadError* error) const
{
    return Load(path, LoadOptions{}, error);
}

std::optional<LoadedImage> ImageLoader::Load(const VfsPath& path, const LoadOptions& options,
                                             LoadError* error) const
{
    QElapsedTimer timer;
    timer.start();
    const std::optional<QByteArray> data = Read(path, error);
    if (!data) {
        return std::nullopt;
    }
    const double read_ms = Milliseconds(timer);
    std::optional<LoadedImage> loaded = Decode(path, *data, options, error);
    if (loaded) {
        loaded->read_ms = read_ms;
    }
    return loaded;
}

std::optional<QByteArray> ImageLoader::Read(const VfsPath& path, LoadError* error) const
{
    VfsData data = vfs_.Read(path, kMaxFileSize);
    if (data.error) {
        return Fail(ReadFailure(path, *data.error), error);
    }
    return std::move(data.bytes);
}

std::optional<LoadedImage> ImageLoader::Decode(const VfsPath& path, QByteArrayView data,
                                               LoadError* error) const
{
    return Decode(path, data, LoadOptions{}, error);
}

bool ImageLoader::IsOnlyInTheCloud(const VfsPath& path) const
{
    return vfs_.IsOnlyInTheCloud(path);
}

std::optional<ImageHeader> ImageLoader::ReadHeader(const VfsPath& path, bool animated_too,
                                                   LoadError* error, qint64 read_size) const
{
    VfsData head = vfs_.ReadHead(path, read_size);
    if (head.error) {
        return FailQuietly(ReadFailure(path, *head.error), error);
    }
    QByteArray data = std::move(head.bytes);
    bool whole = data.size() < read_size;  // fewer bytes than asked for: all of them
    std::optional<VfsError> read_error;
    // The whole file, when its start does not tell; false when it cannot be read.
    const auto read_whole = [&]() {
        VfsData all = vfs_.Read(path, kMaxFileSize);
        if (all.error) {
            read_error = all.error;
            return false;
        }
        data = std::move(all.bytes);
        whole = true;
        return true;
    };

    LoadError failure;
    failure.path = path;
    failure.stage = LoadError::Stage::Decode;
    ImageFormat format = SniffFormat(data);
    // Too little to tell; with more, not an image: the rest is not read in
    // vain (M31.5, IMD-07).
    if (format == ImageFormat::Unknown && !whole && data.size() < kMaxSniffBytes) {
        if (!read_whole()) {
            return FailQuietly(ReadFailure(path, *read_error), error);
        }
        format = SniffFormat(data);
    }
    if (data.isEmpty()) {
        failure.reason = LoadError::Reason::Corrupt;
        failure.message = QStringLiteral("the file is empty");
        return FailQuietly(failure, error);
    }
    failure.detected_format = FormatName(format);
    DecodeError decode_error;
    const ImageDecoder* decoder = FindDecoder(format, &decode_error);
    if (decoder == nullptr) {
        failure.reason = decode_error.reason;
        failure.message = decode_error.message;
        return FailQuietly(failure, error);
    }
    failure.decoder = decoder->GetName();
    std::optional<ImageInfo> info = decoder->ReadInfo(data, &decode_error);
    // The header beyond the start, or whether a GIF has a second frame.
    const bool more_needed =
        info ? animated_too && format == ImageFormat::Gif && !info->animated : true;
    if (more_needed && !whole) {
        if (!read_whole()) {
            return FailQuietly(ReadFailure(path, *read_error), error);
        }
        info = decoder->ReadInfo(data, &decode_error);
    }
    if (!info) {
        failure.reason = decode_error.reason;
        failure.message = decode_error.message;
        return FailQuietly(failure, error);
    }
    ImageHeader header;
    header.size = OrientedSize(info->size, info->orientation);
    if (animated_too) {
        // Read in part, by what the header says: WebP's and JPEG XL's frames
        // follow it, in what was not read.
        header.animated = whole ? info->frame_count > 1 : info->animated;
    }
    return header;
}

std::optional<LoadedImage> ImageLoader::Decode(const VfsPath& path, QByteArrayView data,
                                               const LoadOptions& options, LoadError* error) const
{
    LoadError failure;
    std::optional<LoadedImage> image = DecodeOnce(path, data, options, &failure);
    if (!image && failure.reason == LoadError::Reason::OutOfMemory && relieve_) {
        // Memory ran out: once more, once the caches let go (M19).
        relieve_();
        failure = LoadError{};
        image = DecodeOnce(path, data, options, &failure);
    }
    if (!image && error != nullptr) {
        *error = std::move(failure);
    }
    return image;
}

std::optional<LoadedImage> ImageLoader::DecodeOnce(const VfsPath& path, QByteArrayView data,
                                                   const LoadOptions& options,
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
    std::optional<DecodedImage> decoded = decoder->Decode(
        data, DecodeOptions{max_pixels, StoredBox(*info, options), options.threads}, &decode_error);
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
    loaded.plays = decoded->plays;
    loaded.delays_ms = decoded->delays_ms;
    loaded.loop_ms = decoded->loop_ms;
    loaded.warnings = decoded->warnings;
    loaded.decoded_size = OrientedSize(decoded->image.size(), decoded->orientation);
    const auto fail_to_scale = [&failure, &fail](QSize size) {
        failure.stage = LoadError::Stage::Scale;
        return fail(
            LoadError::Reason::OutOfMemory,
            QStringLiteral("cannot scale to %1 x %2 pixels").arg(size.width()).arg(size.height()));
    };
    // A thumbnail is scaled down before its colours are converted and it is
    // turned upright: on the small image both cost little. Not CMYK, which Qt
    // would turn into RGB the simple way, without its profile, to scale it.
    // The decoded image is in the orientation still to apply; FitWithin()
    // gives the same size turned, so it ends as large as if fitted upright.
    double scale_ms = 0.0;
    if (options.fit_within && decoded->image.format() != QImage::Format_CMYK8888) {
        const QSize original =
            OrientedSize(OrientedSize(info->size, info->orientation), decoded->orientation);
        QSize size;
        if (!ScaleToFit(decoded->image, original,
                        OrientedSize(*options.fit_within, decoded->orientation), &size,
                        &scale_ms)) {
            return fail_to_scale(size);
        }
    }
    // The decoded image is moved on, so that changing it does not copy it.
    QImage image;
    if (decoded->srgb) {
        image = std::move(decoded->image);
        image.setColorSpace(QColorSpace::SRgb);
        loaded.color_space = QStringLiteral("sRGB");
        loaded.color_source = LoadedImage::ColorSource::Decoder;
    } else {
        loaded.color_source = !decoded->icc_profile.isEmpty() ? LoadedImage::ColorSource::IccProfile
                              : decoded->declared_color_space.isValid()
                                  ? LoadedImage::ColorSource::Declared
                                  : LoadedImage::ColorSource::None;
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
    if (options.fit_within) {
        // CMYK images, scaled only now; for the others nothing is left to do.
        QSize size;
        if (!ScaleToFit(loaded.image, OrientedSize(info->size, info->orientation),
                        *options.fit_within, &size, &scale_ms)) {
            return fail_to_scale(size);
        }
    }
    loaded.scale_ms = scale_ms;
    loaded.decode_ms = Milliseconds(timer) - scale_ms;

    const QString extension = QFileInfo(path.GetName()).suffix();
    if (!extension.isEmpty() && !MatchesExtension(format, extension)) {
        loaded.warnings
            << QStringLiteral("extension .%1, actually %2").arg(extension, FormatName(format));
    }
    if (!loaded.warnings.isEmpty()) {
        qCWarning(lcImage).noquote()
            << QStringLiteral("Decoded with warnings: %1 [%2, %3] %4")
                   .arg(path.ToDisplayString(), FormatName(format), loaded.decoder,
                        loaded.warnings.join(QStringLiteral("; ")));
    }
    return loaded;
}

qint64 ImageLoader::EstimateMemory(QByteArrayView data, const LoadOptions& options) const
{
    const qint64 file = data.size();
    const ImageDecoder* decoder = FindDecoder(SniffFormat(data), nullptr);
    if (decoder == nullptr) {
        return file;
    }
    const std::optional<ImageInfo> info = decoder->ReadInfo(data, nullptr);
    const qint64 max_pixels = max_pixels_;
    if (!info || qint64(info->size.width()) * info->size.height() > max_pixels) {
        return file;
    }
    const DecodeOptions decode{max_pixels, StoredBox(*info, options), options.threads};
    // A thumbnail is scaled down first (Decode()): the copies are small.
    const QSize copy = options.fit_within ? FitWithin(OrientedSize(info->size, info->orientation),
                                                      *options.fit_within)
                                          : decoder->DecodedSize(data, *info, decode);
    return file + decoder->DecodeMemory(data, *info, decode) + ImageBytes(copy);
}

LoadError ImageLoader::Unexpected(const VfsPath& path, LoadError::Stage stage,
                                  const std::exception* exception)
{
    LoadError error;
    error.path = path;
    error.stage = stage;
    error.reason = dynamic_cast<const std::bad_alloc*>(exception) != nullptr
                       ? LoadError::Reason::OutOfMemory
                       : LoadError::Reason::Other;
    error.message = exception != nullptr ? QString::fromLocal8Bit(exception->what())
                                         : QStringLiteral("unknown exception");
    error.time = QDateTime::currentDateTime();
    qCWarning(lcImage).noquote() << error.ToLogString();
    return error;
}

LoadError ImageLoader::ReadFailure(const VfsPath& path, const VfsError& read_error)
{
    LoadError failure;
    failure.path = path;
    failure.stage = LoadError::Stage::Read;
    switch (read_error.kind) {
        case VfsError::Kind::TooLarge:
            failure.reason = LoadError::Reason::TooLarge;
            break;
        case VfsError::Kind::OutOfMemory:  // an archive's decompressor (M18.5)
            failure.reason = LoadError::Reason::OutOfMemory;
            break;
        default:
            failure.reason = LoadError::Reason::ReadFailed;
            break;
    }
    failure.read_error = read_error;
    return failure;
}

}  // namespace tsuzuku
