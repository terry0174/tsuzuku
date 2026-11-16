#pragma once

#include "image/ImageDecoder.h"

namespace tsuzuku {

// AVIF through libavif and dav1d (docs/milestones/M4-image-decoding.md, 各格式):
// 8 to 12-bit samples (to 8 bits), alpha, rotation and mirroring (irot, imir),
// ICC profiles and CICP colour spaces. HDR (PQ, HLG) is shown without tone
// mapping, with a warning; image sequences give their first frame until M12.
// libavif cannot decode part of a truncated file.
class AvifDecoder : public ImageDecoder {
public:
    QString GetName() const override;
    std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const override;
    std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                       DecodeError* error) const override;
};

}  // namespace tsuzuku
