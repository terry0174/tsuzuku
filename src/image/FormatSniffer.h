#pragma once

#include <QByteArrayView>
#include <QString>
#include <QStringView>

namespace tsuzuku {

// The image formats told apart by their headers (docs/project_plan.md, 支援格式).
enum class ImageFormat {
    Unknown,
    Jpeg,
    Png,
    Gif,
    WebP,
    Avif,
    JpegXl,
    Tiff,
    Bmp,
    Heif,  // recognized to say that it is not supported
};

// The format of an image from its first bytes (magic numbers); the file name
// extension is not used. Short or unrecognized data is Unknown.
ImageFormat SniffFormat(QByteArrayView data);
// The most SniffFormat() looks at: a box header of 16 bytes, its brand and
// version, and 64 compatible brands (AVIF, HEIF). Data this long or longer
// that it does not recognize is none of the formats.
inline constexpr qsizetype kMaxSniffBytes = 16 + 8 + 4 * 64;

// The name shown to the user and in the log, e.g. "JPEG XL"; empty for Unknown.
QString FormatName(ImageFormat format);

// Whether a file name extension (without the dot, any case) is one of the
// usual ones for format, e.g. "jpg" or "jfif" for JPEG.
bool MatchesExtension(ImageFormat format, QStringView extension);

}  // namespace tsuzuku
