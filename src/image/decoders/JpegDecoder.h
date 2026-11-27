#pragma once

#include "image/ImageDecoder.h"

namespace tsuzuku {

// JPEG through libjpeg-turbo's TurboJPEG API (docs/milestones/M4-image-decoding.md,
// 各格式): baseline and progressive, greyscale, CMYK (Adobe's inverted CMYK),
// ICC profiles and EXIF orientation. A truncated file decodes in part, with a
// warning. Only 8-bit samples: 12-bit and 16-bit (lossless) JPEG are refused.
class JpegDecoder : public ImageDecoder {
public:
    QString GetName() const override;
    std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const override;
    std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                       DecodeError* error) const override;
    // The scaling of Decode(); a progressive JPEG keeps the coefficients of
    // the whole image besides, at any scaling.
    QSize DecodedSize(QByteArrayView data, const ImageInfo& info,
                      const DecodeOptions& options) const override;
    qint64 DecodeMemory(QByteArrayView data, const ImageInfo& info,
                        const DecodeOptions& options) const override;
};

// The segments of a JPEG file before its image data that TurboJPEG does not
// interpret. Found by walking the markers; malformed data ends the walk.
struct JpegMetadata {
    QByteArrayView exif;  // TIFF-structured EXIF data (after "Exif\0\0"); empty if none
    bool adobe = false;   // an APP14 "Adobe" segment: CMYK samples are stored inverted
};

JpegMetadata ScanJpegMetadata(QByteArrayView jpeg);

}  // namespace tsuzuku
