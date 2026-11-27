#pragma once

#include "image/ImageDecoder.h"

namespace tsuzuku {

// PNG through libpng (docs/milestones/M4-image-decoding.md, 各格式): every
// colour type and bit depth (16-bit samples are rounded to 8 bits), palettes
// with transparency, interlacing and ICC profiles (iCCP). A file cut short
// keeps the rows read, with a warning. gAMA and cHRM chunks are not applied,
// like most viewers; neither is EXIF orientation (eXIf).
//
// For a target size (thumbnails, pages shown less than half as large), a
// file that is not interlaced is decoded smaller (docs/milestones/
// M18.5-memory.md, 工作項目 3): its rows are averaged in blocks of 2, 4 or 8
// as libpng reads them, never below the fitted size, so that the whole image
// is never in memory.
class PngDecoder : public ImageDecoder {
public:
    QString GetName() const override;
    std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const override;
    std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                       DecodeError* error) const override;
    QSize DecodedSize(QByteArrayView data, const ImageInfo& info,
                      const DecodeOptions& options) const override;
    qint64 DecodeMemory(QByteArrayView data, const ImageInfo& info,
                        const DecodeOptions& options) const override;
};

}  // namespace tsuzuku
