#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QColorSpace>
#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <memory>
#include <optional>

#include "diagnostics/LoadError.h"
#include "image/Orientation.h"

namespace tsuzuku {

// What the header of an image tells before decoding (docs/project_plan.md,
// 圖片載入器): enough to check the pixel limit and lay out pages.
struct ImageInfo {
    QSize size;  // as stored, before the orientation is applied
    Orientation orientation = Orientation::Normal;
    int frame_count = 1;  // more than 1 for animations
    // What the header says without the frames, from the start of a file
    // too (M13): WebP's and JPEG XL's animation flags, more than one frame
    // of AVIF and GIF (of the frames in the data, for GIF).
    bool animated = false;
};

// The size of an image scaled down to fit in box, keeping its proportions
// (fractions of a pixel dropped, at least 1 x 1); the image's own size when it
// fits already, as images are never enlarged, or when the box is empty.
// Turning the image and the box gives the same size turned, so that a turned
// image can be fitted in the orientation it is stored in. (QSize::scaled
// does not: it may fill the box by stretching a side by a fraction.)
inline QSize FitWithin(QSize image, QSize box)
{
    if (image.isEmpty() || box.isEmpty() ||
        (image.width() <= box.width() && image.height() <= box.height())) {
        return image;
    }
    const qint64 width = image.width();
    const qint64 height = image.height();
    if (box.width() * height <= box.height() * width) {  // the width limits
        return QSize(box.width(), int(std::max<qint64>(1, height * box.width() / width)));
    }
    return QSize(int(std::max<qint64>(1, width * box.height() / height)), box.height());
}

// The bytes of an 8-bit image of size, as Format_RGB32 and
// Format_ARGB32_Premultiplied store it.
inline qint64 ImageBytes(QSize size)
{
    return size.isEmpty() ? 0 : qint64(size.width()) * size.height() * 4;
}

struct DecodeOptions {
    qint64 max_pixels = 0;  // width x height above this is refused; 0 for no limit
    // The box the image is shown in, for a thumbnail, in the orientation the
    // image is stored in. Decoders that can decode smaller (JPEG, WebP) may,
    // but never below FitWithin(stored size, target_size), so that scaling
    // the result down to that size keeps the quality. The pixel limit still
    // applies to the stored size.
    std::optional<QSize> target_size;
    // The threads the decoder may use for this image, where the library
    // decodes with several (AVIF, JPEG XL): 1 for thumbnails, many of which
    // decode at once; more for the pages of the preview mode
    // (docs/milestones/M8-cache-and-timing.md, 解碼器的執行緒).
    int threads = 1;
};

// Why a decoder failed: the reason and the library's message, in English.
struct DecodeError {
    LoadError::Reason reason = LoadError::Reason::Corrupt;
    QString message;
};

// Fills error when the caller asked for it (it may be null): how the decoders
// report a failure.
inline void SetDecodeError(DecodeError* error, LoadError::Reason reason, const QString& message)
{
    if (error != nullptr) {
        *error = DecodeError{reason, message};
    }
}

// An image as decoded, before ImageLoader turns it upright and converts its
// colours (docs/milestones/M4-image-decoding.md, 介面與 project_plan 的差異).
struct DecodedImage {
    // 8 bits per channel: Format_RGB32 or Format_ARGB32_Premultiplied, or
    // Format_CMYK8888 for CMYK JPEG files.
    QImage image;
    Orientation orientation = Orientation::Normal;  // still to apply
    QByteArray icc_profile;                         // still to apply; empty if none
    // Still to apply: from CICP codes (AVIF) or read by Qt (TIFF); invalid if none.
    QColorSpace declared_color_space;
    bool srgb = false;    // the decoder already produced sRGB (libjxl): skip the conversion
    int bit_depth = 8;    // of each channel in the file
    int frame_count = 1;  // of an animation, whose other frames AnimationDecoder decodes
    // Of an animation, as the file says (the image information, M12): how
    // many times it plays, 0 for forever, and how long each frame it plays is
    // shown, in milliseconds (of a GIF cut short, its whole frames).
    int plays = 0;
    QList<int> delays_ms;
    // When the frames' times are not listed (AVIF): how long the animation
    // plays once, as the file says, in milliseconds; 0 if not known.
    int loop_ms = 0;
    QStringList warnings;  // for example a truncated file decoded in part
};

// A frame of an animation as decoded (docs/milestones/M12-animation.md,
// 解碼影格): the whole canvas as the library composed it, still to convert and
// turn upright as image says (as the first frame, by ImageLoader), and how
// long it is shown as the file says.
struct DecodedFrame {
    DecodedImage image;
    int delay_ms = 0;
};

// Reads the frames of an animation one after another (ImageDecoder::
// OpenFrames()). The data it was opened with must outlive it. Use Next() and
// Rewind() from one thread at a time; DecodeAt() from any number at once.
class FrameReader {
public:
    virtual ~FrameReader() = default;

    // The frames it gives: of a GIF cut short, those before the cut.
    virtual int GetFrameCount() const = 0;
    // How many times the animation plays as the file says; 0 for forever.
    virtual int GetPlays() const = 0;

    // The next frame; nothing after the last, with error untouched, or when
    // it cannot be decoded, with error filled.
    virtual std::optional<DecodedFrame> Next(DecodeError* error) = 0;
    // Back to before the first frame.
    virtual bool Rewind(DecodeError* error) = 0;

    // Whether every frame can be decoded without the frames before it
    // (docs/milestones/M12-animation.md, 同時解碼), so that DecodeAt() gives
    // any of them: here not, as with most animations.
    virtual bool HasIndependentFrames() const { return false; }
    // Frame index (from 0) on its own, as Next() gives it there; nothing,
    // with error filled, when the frames are not independent, there is no
    // such frame, or it cannot be decoded. From any thread, also while
    // another uses Next().
    virtual std::optional<DecodedFrame> DecodeAt(int index, DecodeError* error) const
    {
        Q_UNUSED(index);
        SetDecodeError(error, LoadError::Reason::UnsupportedFormat,
                       QStringLiteral("the frames are decoded in order only"));
        return std::nullopt;
    }
};

// Decodes one format from memory (docs/project_plan.md, 圖片載入器). Decoders
// keep no state between calls, so one decoder can be used from several threads.
class ImageDecoder {
public:
    virtual ~ImageDecoder() = default;

    // The library and its version, e.g. "libjpeg-turbo 3.2.1".
    virtual QString GetName() const = 0;

    // Reads only the header. Nothing, with error filled, when the data cannot
    // be read as this format.
    virtual std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const = 0;

    // Decodes the image (the first frame of an animation: AnimationDecoder
    // decodes the others, M12). Images with more pixels than
    // options.max_pixels are refused before memory is allocated.
    virtual std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                               DecodeError* error) const = 0;

    // For the decoding memory budget (docs/milestones/M18.5-memory.md,
    // 解碼的記憶體預算), from the header; info is what ReadInfo() gave for
    // data. The size Decode() decodes data to with options, as stored
    // (before the orientation): the stored size, or a smaller one where the
    // decoder decodes smaller for options.target_size (JPEG, WebP).
    virtual QSize DecodedSize(QByteArrayView data, const ImageInfo& info,
                              const DecodeOptions& options) const
    {
        Q_UNUSED(data);
        Q_UNUSED(options);
        return info.size;
    }

    // What Decode() allocates at the most, in bytes: the image it decodes
    // into, and what the library keeps besides while it decodes.
    virtual qint64 DecodeMemory(QByteArrayView data, const ImageInfo& info,
                                const DecodeOptions& options) const
    {
        return ImageBytes(DecodedSize(data, info, options));
    }

    // Opens data as an animation, to read its frames one after another
    // (M12): nothing, with error filled, for formats without animations
    // (UnsupportedFormat, as here) and data that cannot be read as one. A
    // canvas with more pixels than options.max_pixels is refused (TooLarge);
    // options.threads as for Decode(), options.target_size unused.
    virtual std::unique_ptr<FrameReader> OpenFrames(QByteArrayView data,
                                                    const DecodeOptions& options,
                                                    DecodeError* error) const
    {
        Q_UNUSED(data);
        Q_UNUSED(options);
        SetDecodeError(error, LoadError::Reason::UnsupportedFormat,
                       QStringLiteral("%1 has no animations").arg(GetName()));
        return nullptr;
    }
};

}  // namespace tsuzuku
