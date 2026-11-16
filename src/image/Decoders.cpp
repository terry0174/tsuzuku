#include "image/Decoders.h"

#include "image/decoders/AvifDecoder.h"
#include "image/decoders/JpegDecoder.h"
#include "image/decoders/JpegXlDecoder.h"
#include "image/decoders/PngDecoder.h"
#include "image/decoders/QtDecoder.h"
#include "image/decoders/WebpDecoder.h"

namespace tsuzuku {

const ImageDecoder* FindDecoder(ImageFormat format, DecodeError* error)
{
    static const JpegDecoder jpeg;
    static const PngDecoder png;
    static const WebpDecoder webp;
    static const AvifDecoder avif;
    static const JpegXlDecoder jpeg_xl;
    static const QtDecoder gif(QByteArrayLiteral("gif"));
    static const QtDecoder tiff(QByteArrayLiteral("tiff"));
    static const QtDecoder bmp(QByteArrayLiteral("bmp"));
    DecodeError reason{LoadError::Reason::UnknownFormat,
                       QStringLiteral("not an image format this version knows")};
    switch (format) {
        case ImageFormat::Jpeg:
            return &jpeg;
        case ImageFormat::Png:
            return &png;
        case ImageFormat::WebP:
            return &webp;
        case ImageFormat::Avif:
            return &avif;
        case ImageFormat::JpegXl:
            return &jpeg_xl;
        case ImageFormat::Gif:
            return &gif;
        case ImageFormat::Tiff:
            return &tiff;
        case ImageFormat::Bmp:
            return &bmp;
        case ImageFormat::Heif:
            reason = {LoadError::Reason::UnsupportedFormat,
                      QStringLiteral("HEIC is not supported in this version")};
            break;
        case ImageFormat::Unknown:
            break;
    }
    if (error != nullptr) {
        *error = reason;
    }
    return nullptr;
}

}  // namespace tsuzuku
