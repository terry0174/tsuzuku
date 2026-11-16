#pragma once

#include "image/ImageDecoder.h"

namespace tsuzuku {

// PNG through libpng (docs/milestones/M4-image-decoding.md, 各格式): every
// colour type and bit depth (16-bit samples are rounded to 8 bits), palettes
// with transparency, interlacing and ICC profiles (iCCP). A file cut short
// keeps the rows read, with a warning. gAMA and cHRM chunks are not applied,
// like most viewers; neither is EXIF orientation (eXIf).
class PngDecoder : public ImageDecoder {
public:
    QString GetName() const override;
    std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const override;
    std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                       DecodeError* error) const override;
};

}  // namespace tsuzuku
