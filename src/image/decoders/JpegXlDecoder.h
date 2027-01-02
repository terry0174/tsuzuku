#pragma once

#include "image/ImageDecoder.h"

namespace tsuzuku {

// JPEG XL through libjxl (docs/milestones/M4-image-decoding.md, 各格式):
// lossless and lossy, recompressed JPEG files, alpha, greyscale, up to 16-bit
// and float samples (to 8 bits). libjxl turns the image upright, and gives
// sRGB for lossy (XYB) images; other images keep their colour space, described
// by an ICC profile for ColorManagement. A truncated file gives what was
// decoded, with a warning; animations give their first frame until M12.
class JpegXlDecoder : public ImageDecoder {
public:
    QString GetName() const override;
    std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const override;
    std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                       DecodeError* error) const override;
    // libjxl's frame, in floats, besides the image.
    qint64 DecodeMemory(QByteArrayView data, const ImageInfo& info,
                        const DecodeOptions& options) const override;
    // Animations, composed and turned upright by libjxl (M12).
    std::unique_ptr<FrameReader> OpenFrames(QByteArrayView data, const DecodeOptions& options,
                                            DecodeError* error) const override;

    // For tests: what libjxl may hold to decode an image, instead of what is
    // worked out from its size (0: that).
    static void SetMemoryLimitForTesting(qint64 bytes);
};

}  // namespace tsuzuku
