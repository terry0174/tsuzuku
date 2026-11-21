#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QColorSpace>
#include <QImage>
#include <QSize>
#include <QString>
#include <QStringList>

#include <algorithm>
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
    bool srgb = false;     // the decoder already produced sRGB (libjxl): skip the conversion
    int bit_depth = 8;     // of each channel in the file
    int frame_count = 1;   // of an animation, whose other frames AnimationDecoder decodes
    QStringList warnings;  // for example a truncated file decoded in part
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
};

}  // namespace tsuzuku
