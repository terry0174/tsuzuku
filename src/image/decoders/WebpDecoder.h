#pragma once

#include "image/ImageDecoder.h"

namespace tsuzuku {

// WebP through libwebp (docs/milestones/M4-image-decoding.md, 各格式): lossy
// and lossless, alpha, ICC profiles (ICCP chunk). Still images are decoded
// incrementally, so a file cut short keeps the rows decoded, with a warning.
// Animations give their first frame until M12.
class WebpDecoder : public ImageDecoder {
public:
    // The frames of animations of at most this many frames are looked at
    // ahead: their times (DecodedImage::delays_ms), and whether each can be
    // decoded on its own (FrameReader::HasIndependentFrames()). libwebp finds
    // each frame from the first (docs/milestones/M22-critical-fixes.md).
    static constexpr int kMaxFramesScanned = 5000;

    QString GetName() const override;
    std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const override;
    std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                       DecodeError* error) const override;
    // A still image decodes straight to the size fitted in the target; the
    // first frame of an animation to the canvas, the animation decoder
    // keeping a canvas of its own.
    QSize DecodedSize(QByteArrayView data, const ImageInfo& info,
                      const DecodeOptions& options) const override;
    qint64 DecodeMemory(QByteArrayView data, const ImageInfo& info,
                        const DecodeOptions& options) const override;
    // Animated WebP files, composed by libwebp's animation decoder.
    std::unique_ptr<FrameReader> OpenFrames(QByteArrayView data, const DecodeOptions& options,
                                            DecodeError* error) const override;
};

}  // namespace tsuzuku
