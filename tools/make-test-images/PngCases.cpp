// The PNG images of the test set, written with libpng.

#include <QColorSpace>
#include <QList>

#include <csetjmp>
#include <vector>

#include <png.h>
#include <zlib.h>

#include "Generator.h"
#include "Transforms.h"

namespace tsuzuku::test_images {

namespace {

struct PngOptions {
    int color_type = PNG_COLOR_TYPE_RGB;
    int bit_depth = 8;
    bool interlaced = false;
    QByteArray icc_profile;
    int idat_size = 0;  // the size of each IDAT chunk; 0 for libpng's default
};

void WriteToBuffer(png_structp png, png_bytep data, png_size_t length)
{
    static_cast<QByteArray*>(png_get_io_ptr(png))
        ->append(reinterpret_cast<const char*>(data), static_cast<qsizetype>(length));
}

void Flush(png_structp /*png*/) {}

// libpng reports errors with longjmp; MSVC warns about any setjmp in C++.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4611)
#endif

// Encodes rows of samples already in the layout of color_type and bit_depth
// (16-bit samples big-endian, as PNG stores them).
QByteArray Encode(int width, int height, const std::vector<std::vector<png_byte>>& rows,
                  const PngOptions& options, const QList<png_color>& palette = {},
                  const QList<png_byte>& palette_alpha = {})
{
    QByteArray bytes;
    std::vector<png_bytep> pointers;
    for (const auto& row : rows) {
        pointers.push_back(const_cast<png_bytep>(row.data()));
    }
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png_create_info_struct(png);
    // libpng's errors jump back here; nothing with a destructor is created
    // after this point.
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        bytes.clear();
        return bytes;
    }
    png_set_write_fn(png, &bytes, WriteToBuffer, Flush);
    if (options.idat_size > 0) {
        png_set_compression_buffer_size(png, static_cast<size_t>(options.idat_size));
    }
    png_set_IHDR(png, info, static_cast<png_uint_32>(width), static_cast<png_uint_32>(height),
                 options.bit_depth, options.color_type,
                 options.interlaced ? PNG_INTERLACE_ADAM7 : PNG_INTERLACE_NONE,
                 PNG_COMPRESSION_TYPE_DEFAULT, PNG_FILTER_TYPE_DEFAULT);
    if (!palette.isEmpty()) {
        png_set_PLTE(png, info, palette.data(), static_cast<int>(palette.size()));
    }
    if (!palette_alpha.isEmpty()) {
        png_set_tRNS(png, info, palette_alpha.data(), static_cast<int>(palette_alpha.size()),
                     nullptr);
    }
    if (!options.icc_profile.isEmpty()) {
        png_set_iCCP(png, info, "ICC", PNG_COMPRESSION_TYPE_BASE,
                     reinterpret_cast<png_const_bytep>(options.icc_profile.constData()),
                     static_cast<png_uint_32>(options.icc_profile.size()));
    }
    png_set_rows(png, info, pointers.data());
    png_write_png(png, info, PNG_TRANSFORM_IDENTITY, nullptr);
    png_destroy_write_struct(&png, &info);
    return bytes;
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif

// The samples of an image in a PNG colour type, 8 or 16 bits.
std::vector<std::vector<png_byte>> Samples(const QImage& image, int color_type, int bit_depth)
{
    std::vector<std::vector<png_byte>> rows;
    for (int y = 0; y < image.height(); ++y) {
        std::vector<png_byte> row;
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = image.pixel(x, y);
            QList<int> channels;
            if (color_type == PNG_COLOR_TYPE_GRAY) {
                channels = {qRed(pixel)};
            } else {
                channels = {qRed(pixel), qGreen(pixel), qBlue(pixel)};
                if (color_type == PNG_COLOR_TYPE_RGB_ALPHA) {
                    channels << qAlpha(pixel);
                }
            }
            for (const int value : channels) {
                if (bit_depth == 16) {
                    // v * 257 is exactly v again in 8 bits.
                    const int wide = value * 257;
                    row.push_back(static_cast<png_byte>(wide >> 8));
                    row.push_back(static_cast<png_byte>(wide & 0xFF));
                } else {
                    row.push_back(static_cast<png_byte>(value));
                }
            }
        }
        rows.push_back(row);
    }
    return rows;
}

// The pattern as palette indexes 0-3, one per quadrant.
std::vector<std::vector<png_byte>> Indexes(const QImage& image)
{
    std::vector<std::vector<png_byte>> rows;
    for (int y = 0; y < image.height(); ++y) {
        std::vector<png_byte> row;
        for (int x = 0; x < image.width(); ++x) {
            row.push_back(static_cast<png_byte>((y < image.height() / 2 ? 0 : 2) +
                                                (x < image.width() / 2 ? 0 : 1)));
        }
        rows.push_back(row);
    }
    return rows;
}

// Flips one byte of the first IDAT chunk's data: its CRC no longer matches.
QByteArray WithBadCrc(QByteArray png)
{
    const qsizetype idat = png.indexOf("IDAT");
    if (idat < 0 || idat + 10 > png.size()) {
        return {};
    }
    png[idat + 6] = static_cast<char>(png[idat + 6] ^ 0x5A);
    return png;
}

// A valid IHDR for 100000 x 100000 pixels, then a tiny image data chunk.
QByteArray WithHugeSize(QByteArray png)
{
    const qsizetype ihdr = png.indexOf("IHDR");
    if (ihdr < 0) {
        return {};
    }
    const QByteArray size("\x00\x01\x86\xA0", 4);  // 100000
    png.replace(ihdr + 4, 4, size);
    png.replace(ihdr + 8, 4, size);
    // The CRC covers the chunk type and data.
    const quint32 crc = static_cast<quint32>(
        crc32(0, reinterpret_cast<const Bytef*>(png.constData() + ihdr), 4 + 13));
    for (int i = 0; i < 4; ++i) {
        png[ihdr + 17 + i] = static_cast<char>((crc >> (24 - 8 * i)) & 0xFF);
    }
    return png;
}

QByteArray CutInImageData(const QByteArray& png)
{
    const qsizetype idat = png.indexOf("IDAT");
    if (idat < 0) {
        return {};
    }
    return png.left(idat + (png.size() - idat) / 2);
}

}  // namespace

bool AddPngCases(Generator& generator)
{
    const QImage rgb = MakePattern(PatternKind::Rgb);
    const QImage rgba = MakePattern(PatternKind::Rgba);
    const QImage gray = MakePattern(PatternKind::Gray);
    const int w = rgb.width();
    const int h = rgb.height();
    const QString rgb_reference = Generator::ReferenceFor(PatternKind::Rgb);
    const QString rgba_reference = Generator::ReferenceFor(PatternKind::Rgba);

    QList<png_color> palette;
    QList<png_byte> palette_alpha;
    for (const QColor& color : QuadrantColors(PatternKind::Rgba)) {
        palette.append(png_color{static_cast<png_byte>(color.red()),
                                 static_cast<png_byte>(color.green()),
                                 static_cast<png_byte>(color.blue())});
        palette_alpha.append(static_cast<png_byte>(color.alpha()));
    }

    const QByteArray plain = Encode(w, h, Samples(rgb, PNG_COLOR_TYPE_RGB, 8), {});
    const QImage p3 = StoredInColorSpace(rgb, QColorSpace(QColorSpace::DisplayP3));
    // The options of each case, named: GCC warns about designated initializers
    // that leave members out (-Wmissing-field-initializers).
    PngOptions rgba_8;
    rgba_8.color_type = PNG_COLOR_TYPE_RGB_ALPHA;
    PngOptions grey;
    grey.color_type = PNG_COLOR_TYPE_GRAY;
    PngOptions indexed;
    indexed.color_type = PNG_COLOR_TYPE_PALETTE;
    PngOptions rgb_16;
    rgb_16.bit_depth = 16;
    PngOptions rgba_16 = rgba_8;
    rgba_16.bit_depth = 16;
    PngOptions interlaced;
    interlaced.interlaced = true;
    PngOptions display_p3;
    display_p3.icc_profile = QColorSpace(QColorSpace::DisplayP3).iccProfile();
    PngOptions small_chunks;  // as large files are: a cut keeps the first rows whole
    small_chunks.idat_size = 32;

    struct Item {
        Case test_case;
        QByteArray bytes;
    };
    const QList<Item> items{
        {{"png/rgb.png", rgb_reference, "exact", {}, {}, "8-bit RGB"}, plain},
        {{"png/rgba.png", rgba_reference, "exact", {}, {}, "8-bit RGB with alpha"},
         Encode(w, h, Samples(rgba, PNG_COLOR_TYPE_RGB_ALPHA, 8), rgba_8)},
        {{"png/gray.png",
          Generator::ReferenceFor(PatternKind::Gray),
          "exact",
          {},
          {},
          "8-bit grey"},
         Encode(w, h, Samples(gray.convertToFormat(QImage::Format_RGB32), PNG_COLOR_TYPE_GRAY, 8),
                grey)},
        {{"png/palette.png", rgb_reference, "exact", {}, {}, "4-colour palette"},
         Encode(w, h, Indexes(rgb), indexed, palette)},
        {{"png/palette-transparent.png",
          rgba_reference,
          "exact",
          {},
          {},
          "palette with alpha (tRNS)"},
         Encode(w, h, Indexes(rgb), indexed, palette, palette_alpha)},
        {{"png/16bit.png", rgb_reference, "exact", {}, {}, "16-bit RGB"},
         Encode(w, h, Samples(rgb, PNG_COLOR_TYPE_RGB, 16), rgb_16)},
        {{"png/16bit-rgba.png", rgba_reference, "exact", {}, {}, "16-bit RGB with alpha"},
         Encode(w, h, Samples(rgba, PNG_COLOR_TYPE_RGB_ALPHA, 16), rgba_16)},
        {{"png/interlaced.png", rgb_reference, "exact", {}, {}, "Adam7 interlaced"},
         Encode(w, h, Samples(rgb, PNG_COLOR_TYPE_RGB, 8), interlaced)},
        {{"png/icc-display-p3.png",
          rgb_reference,
          "exact",
          {},
          {},
          "Display P3 colours with its profile"},
         Encode(w, h, Samples(p3, PNG_COLOR_TYPE_RGB, 8), display_p3)},
        {{"broken/png-truncated.png",
          rgb_reference,
          "partial",
          "truncated",
          {},
          "cut in the image data: the rows read are kept, with a warning"},
         CutInImageData(Encode(w, h, Samples(rgb, PNG_COLOR_TYPE_RGB, 8), small_chunks))},
        {{"broken/png-crc.png",
          {},
          {},
          {},
          "corrupt",
          "a byte of the image data changed: CRC error"},
         WithBadCrc(plain)},
        {{"broken/png-huge.png", {}, {}, {}, "too_large", "the header says 100000 x 100000"},
         WithHugeSize(plain)},
        // Read by ImageLoader: a warning about the extension (item 12).
        {{"other/png-named.jpg", rgb_reference, "exact", "extension", {}, "a PNG file named .jpg"},
         plain},
    };
    for (const Item& item : items) {
        if (item.bytes.isEmpty() || !generator.Add(item.test_case, item.bytes)) {
            return false;
        }
    }
    return true;
}

}  // namespace tsuzuku::test_images
