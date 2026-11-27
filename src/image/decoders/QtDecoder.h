#pragma once

#include <QByteArray>

#include "image/ImageDecoder.h"

namespace tsuzuku {

// GIF, BMP and TIFF through Qt's image readers (docs/milestones/M4-image-decoding.md,
// 各格式): GIF gives its first frame until M12, a multi-page TIFF its first
// page; Qt turns TIFF images upright and reads their ICC profiles. Qt's
// allocation limit is global (QImageReader::setAllocationLimit), so it is set
// by the owner of the pixel limit, ImageLoader; this decoder checks the pixel
// limit against the header before reading.
class QtDecoder : public ImageDecoder {
public:
    // format: Qt's name of the format: "gif", "bmp" or "tiff".
    explicit QtDecoder(QByteArray format);

    QString GetName() const override;
    std::optional<ImageInfo> ReadInfo(QByteArrayView data, DecodeError* error) const override;
    std::optional<DecodedImage> Decode(QByteArrayView data, const DecodeOptions& options,
                                       DecodeError* error) const override;
    // What Qt reads into, then the copy converted to the image's format.
    qint64 DecodeMemory(QByteArrayView data, const ImageInfo& info,
                        const DecodeOptions& options) const override;
    // GIF animations, composed by Qt; up to the last whole frame of a file
    // cut short (FileStructure). Other formats have none.
    std::unique_ptr<FrameReader> OpenFrames(QByteArrayView data, const DecodeOptions& options,
                                            DecodeError* error) const override;

private:
    QByteArray format_;
};

}  // namespace tsuzuku
