#include "image/FormatSniffer.h"

#include <QList>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <span>

namespace tsuzuku {

namespace {

bool StartsWith(QByteArrayView data, QByteArrayView prefix)
{
    return data.startsWith(prefix);
}

bool HasAt(QByteArrayView data, qsizetype offset, QByteArrayView bytes)
{
    return data.size() >= offset + bytes.size() && data.sliced(offset, bytes.size()) == bytes;
}

quint32 ReadBigEndian32(QByteArrayView data, qsizetype offset)
{
    quint32 value = 0;
    for (qsizetype i = 0; i < 4; ++i) {
        value = (value << 8) | static_cast<unsigned char>(data[offset + i]);
    }
    return value;
}

quint32 ReadLittleEndian32(QByteArrayView data, qsizetype offset)
{
    quint32 value = 0;
    for (qsizetype i = 3; i >= 0; --i) {
        value = (value << 8) | static_cast<unsigned char>(data[offset + i]);
    }
    return value;
}

// AVIF and HEIF are ISO base media files: an ftyp box lists the major brand
// and the compatible brands.
ImageFormat SniffFtyp(QByteArrayView data)
{
    if (!HasAt(data, 4, "ftyp")) {
        return ImageFormat::Unknown;
    }
    // The box size, then the type; size 1: a 64-bit size follows the type,
    // size 0: the box runs to the end of the file.
    const quint32 size = ReadBigEndian32(data, 0);
    qsizetype header = 8;
    qint64 box_end = size;
    if (size == 1) {
        header = 16;
        if (data.size() < header) {
            return ImageFormat::Unknown;
        }
        const quint64 large = (quint64(ReadBigEndian32(data, 8)) << 32) | ReadBigEndian32(data, 12);
        box_end = large > quint64(data.size()) ? data.size() : static_cast<qint64>(large);
    } else if (size == 0) {
        box_end = data.size();
    }
    // The major brand and the minor version, then the compatible brands that
    // fit in both the box and the data; files have a few, so 64 are enough.
    const qsizetype brands_start = header + 8;
    if (data.size() < brands_start) {
        return ImageFormat::Unknown;
    }
    constexpr qsizetype kMaxBrands = 64;
    const qsizetype end = std::min<qint64>(
        {data.size(), std::max<qint64>(box_end, brands_start), brands_start + 4 * kMaxBrands});
    QList<QByteArrayView> brands{data.sliced(header, 4)};
    for (qsizetype offset = brands_start; offset + 4 <= end; offset += 4) {
        brands.append(data.sliced(offset, 4));
    }
    const auto has_any = [&brands](std::initializer_list<const char*> names) {
        for (const QByteArrayView brand : brands) {
            for (const char* name : names) {
                if (brand == QByteArrayView(name, 4)) {
                    return true;
                }
            }
        }
        return false;
    };
    // AVIF first: AVIF files are also HEIF files (mif1).
    if (has_any({"avif", "avis"})) {
        return ImageFormat::Avif;
    }
    if (has_any({"heic", "heix", "hevc", "hevx", "heim", "heis", "hevm", "hevs", "mif1", "msf1"})) {
        return ImageFormat::Heif;
    }
    return ImageFormat::Unknown;
}

bool IsBmp(QByteArrayView data)
{
    // "BM" alone appears in text: also check the size of the DIB header.
    if (!StartsWith(data, "BM") || data.size() < 18) {
        return false;
    }
    const quint32 dib_size = ReadLittleEndian32(data, 14);
    for (const quint32 known : {12u, 40u, 52u, 56u, 64u, 108u, 124u}) {
        if (dib_size == known) {
            return true;
        }
    }
    return false;
}

}  // namespace

ImageFormat SniffFormat(QByteArrayView data)
{
    if (StartsWith(data, "\xFF\xD8\xFF")) {
        return ImageFormat::Jpeg;
    }
    if (StartsWith(data, "\x89PNG\r\n\x1A\n")) {
        return ImageFormat::Png;
    }
    if (StartsWith(data, "GIF87a") || StartsWith(data, "GIF89a")) {
        return ImageFormat::Gif;
    }
    if (StartsWith(data, "RIFF") && HasAt(data, 8, "WEBP")) {
        return ImageFormat::WebP;
    }
    if (StartsWith(data, QByteArrayView("\xFF\x0A", 2)) ||
        StartsWith(data, QByteArrayView("\x00\x00\x00\x0CJXL \x0D\x0A\x87\x0A", 12))) {
        return ImageFormat::JpegXl;
    }
    if (StartsWith(data, QByteArrayView("II*\x00", 4)) ||
        StartsWith(data, QByteArrayView("MM\x00*", 4)) ||
        StartsWith(data, QByteArrayView("II+\x00", 4)) ||
        StartsWith(data, QByteArrayView("MM\x00+", 4))) {
        return ImageFormat::Tiff;
    }
    if (IsBmp(data)) {
        return ImageFormat::Bmp;
    }
    return SniffFtyp(data);
}

QString FormatName(ImageFormat format)
{
    switch (format) {
        case ImageFormat::Jpeg:
            return QStringLiteral("JPEG");
        case ImageFormat::Png:
            return QStringLiteral("PNG");
        case ImageFormat::Gif:
            return QStringLiteral("GIF");
        case ImageFormat::WebP:
            return QStringLiteral("WebP");
        case ImageFormat::Avif:
            return QStringLiteral("AVIF");
        case ImageFormat::JpegXl:
            return QStringLiteral("JPEG XL");
        case ImageFormat::Tiff:
            return QStringLiteral("TIFF");
        case ImageFormat::Bmp:
            return QStringLiteral("BMP");
        case ImageFormat::Heif:
            return QStringLiteral("HEIC");
        case ImageFormat::Unknown:
            break;
    }
    return {};
}

bool MatchesExtension(ImageFormat format, QStringView extension)
{
    static constexpr std::array<const char16_t*, 4> kJpeg{u"jpg", u"jpeg", u"jpe", u"jfif"};
    static constexpr std::array<const char16_t*, 1> kPng{u"png"};
    static constexpr std::array<const char16_t*, 1> kGif{u"gif"};
    static constexpr std::array<const char16_t*, 1> kWebP{u"webp"};
    static constexpr std::array<const char16_t*, 2> kAvif{u"avif", u"avifs"};
    static constexpr std::array<const char16_t*, 1> kJpegXl{u"jxl"};
    static constexpr std::array<const char16_t*, 2> kTiff{u"tif", u"tiff"};
    static constexpr std::array<const char16_t*, 2> kBmp{u"bmp", u"dib"};
    static constexpr std::array<const char16_t*, 3> kHeif{u"heic", u"heif", u"hif"};

    std::span<const char16_t* const> names;
    switch (format) {
        case ImageFormat::Jpeg:
            names = kJpeg;
            break;
        case ImageFormat::Png:
            names = kPng;
            break;
        case ImageFormat::Gif:
            names = kGif;
            break;
        case ImageFormat::WebP:
            names = kWebP;
            break;
        case ImageFormat::Avif:
            names = kAvif;
            break;
        case ImageFormat::JpegXl:
            names = kJpegXl;
            break;
        case ImageFormat::Tiff:
            names = kTiff;
            break;
        case ImageFormat::Bmp:
            names = kBmp;
            break;
        case ImageFormat::Heif:
            names = kHeif;
            break;
        case ImageFormat::Unknown:
            return false;
    }
    for (const char16_t* name : names) {
        if (extension.compare(QStringView(name), Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

}  // namespace tsuzuku
