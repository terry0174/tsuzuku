#pragma once

#include "image/ImageDecoder.h"

namespace tsuzuku {

// WebP through libwebp (docs/milestones/M4-image-decoding.md, 各格式): lossy
// and lossless, alpha, ICC profiles (ICCP chunk). Still images are decoded
// incrementally, so a file cut short keeps the rows decoded, with a warning.
// Animations give their first frame until M12.
class WebpDecoder : public ImageDecoder {
public:
    QString GetName() const override;
    std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const override;
    std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                       DecodeError* error) const override;
    // Animated WebP files, composed by libwebp's animation decoder.
    std::unique_ptr<FrameReader> OpenFrames(QByteArrayView data, const DecodeOptions& options,
                                            DecodeError* error) const override;
};

}  // namespace tsuzuku
