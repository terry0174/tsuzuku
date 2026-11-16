#include "image/decoders/PngDecoder.h"

#include <QSysInfo>

#include <QByteArray>
#include <QColor>

#include <csetjmp>
#include <cstring>

#include <png.h>

#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

// libpng reports errors with longjmp. Everything the error path needs lives in
// this struct, outside the functions that call setjmp, so that no C++ object
// is skipped by the jump; those functions only use pointers.
struct PngReader {
    QByteArrayView data;
    qsizetype position = 0;
    char error[256] = {};
    QStringList* warnings = nullptr;
    png_structp png = nullptr;
    png_infop info = nullptr;

    // From the header.
    png_uint_32 width = 0;
    png_uint_32 height = 0;
    int bit_depth = 0;
    int color_type = 0;
    int passes = 1;
    bool has_alpha = false;
    png_bytep icc_profile = nullptr;  // owned by libpng
    png_uint_32 icc_length = 0;

    int rows_read = 0;  // complete rows (of all passes)

    ~PngReader() { png_destroy_read_struct(&png, &info, nullptr); }
};

void OnError(png_structp png, png_const_charp message)
{
    auto* reader = static_cast<PngReader*>(png_get_error_ptr(png));
    qstrncpy(reader->error, message, sizeof(reader->error));
    png_longjmp(png, 1);
}

void OnWarning(png_structp png, png_const_charp message)
{
    auto* reader = static_cast<PngReader*>(png_get_error_ptr(png));
    if (reader->warnings != nullptr) {
        reader->warnings->append(QString::fromUtf8(message));
    }
}

void ReadData(png_structp png, png_bytep out, size_t length)
{
    auto* reader = static_cast<PngReader*>(png_get_io_ptr(png));
    if (static_cast<qsizetype>(length) > reader->data.size() - reader->position) {
        png_error(png, "the file is truncated");
    }
    std::memcpy(out, reader->data.data() + reader->position, length);
    reader->position += static_cast<qsizetype>(length);
}

// libpng reports errors with longjmp: its documented way, also from C++. The
// two functions that call setjmp hold no objects with destructors, so the
// jump skips none; MSVC warns about any setjmp in C++ code all the same.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4611)
#endif

// Reads the header and sets up the conversion to 8-bit BGRA. False on error.
bool ReadHeader(PngReader* reader, bool with_transforms)
{
    if (setjmp(png_jmpbuf(reader->png))) {
        return false;
    }
    png_set_read_fn(reader->png, reader, ReadData);
    png_read_info(reader->png, reader->info);
    png_get_IHDR(reader->png, reader->info, &reader->width, &reader->height, &reader->bit_depth,
                 &reader->color_type, nullptr, nullptr, nullptr);
    reader->has_alpha = (reader->color_type & PNG_COLOR_MASK_ALPHA) != 0 ||
                        png_get_valid(reader->png, reader->info, PNG_INFO_tRNS) != 0;
    if (!with_transforms) {
        return true;
    }

    png_charp name = nullptr;
    int compression = 0;
    png_get_iCCP(reader->png, reader->info, &name, &compression, &reader->icc_profile,
                 &reader->icc_length);

    png_set_expand(reader->png);    // palette to RGB, low bit depths to 8, tRNS to alpha
    png_set_scale_16(reader->png);  // 16 bits to 8, rounded
    png_set_gray_to_rgb(reader->png);
    if (QSysInfo::ByteOrder == QSysInfo::LittleEndian) {
        png_set_bgr(reader->png);  // QImage's 0xAARRGGBB is B, G, R, A in memory
        png_set_filler(reader->png, 0xFF, PNG_FILLER_AFTER);
    } else {
        png_set_swap_alpha(reader->png);
        png_set_filler(reader->png, 0xFF, PNG_FILLER_BEFORE);
    }
    reader->passes = png_set_interlace_handling(reader->png);
    png_read_update_info(reader->png, reader->info);
    return true;
}

// Reads the rows into pixels; rows_read counts them. False on error.
bool ReadRows(PngReader* reader, uchar* pixels, qsizetype bytes_per_line)
{
    if (setjmp(png_jmpbuf(reader->png))) {
        return false;
    }
    for (int pass = 0; pass < reader->passes; ++pass) {
        for (png_uint_32 y = 0; y < reader->height; ++y) {
            png_read_row(reader->png, pixels + qsizetype(y) * bytes_per_line, nullptr);
            ++reader->rows_read;
        }
    }
    return true;
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif

bool Create(PngReader* reader)
{
    reader->png = png_create_read_struct(PNG_LIBPNG_VER_STRING, reader, OnError, OnWarning);
    if (reader->png == nullptr) {
        return false;
    }
    reader->info = png_create_info_struct(reader->png);
    return reader->info != nullptr;
}

void Fail(DecodeError* error, LoadError::Reason reason, const QString& message)
{
    if (error != nullptr) {
        *error = DecodeError{reason, message};
    }
}

}  // namespace

QString PngDecoder::GetName() const
{
    return QStringLiteral("libpng ") + LibpngVersion();
}

std::optional<ImageInfo> PngDecoder::ReadInfo(QByteArrayView data, DecodeError* error) const
{
    PngReader reader;
    reader.data = data;
    if (!Create(&reader)) {
        Fail(error, LoadError::Reason::Other, QStringLiteral("cannot initialize libpng"));
        return std::nullopt;
    }
    if (!ReadHeader(&reader, false)) {
        Fail(error, LoadError::Reason::Corrupt, QString::fromUtf8(reader.error));
        return std::nullopt;
    }
    ImageInfo info;
    info.size = QSize(static_cast<int>(reader.width), static_cast<int>(reader.height));
    return info;
}

std::optional<DecodedImage> PngDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                               DecodeError* error) const
{
    DecodedImage decoded;
    PngReader reader;
    reader.data = data;
    reader.warnings = &decoded.warnings;
    if (!Create(&reader)) {
        Fail(error, LoadError::Reason::Other, QStringLiteral("cannot initialize libpng"));
        return std::nullopt;
    }
    if (!ReadHeader(&reader, true)) {
        Fail(error, LoadError::Reason::Corrupt, QString::fromUtf8(reader.error));
        return std::nullopt;
    }
    const qint64 pixels = qint64(reader.width) * reader.height;
    if (options.max_pixels > 0 && pixels > options.max_pixels) {
        Fail(error, LoadError::Reason::TooLarge,
             QStringLiteral("%1 x %2 pixels").arg(reader.width).arg(reader.height));
        return std::nullopt;
    }
    QImage image(static_cast<int>(reader.width), static_cast<int>(reader.height),
                 reader.has_alpha ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    if (image.isNull()) {
        Fail(error, LoadError::Reason::OutOfMemory,
             QStringLiteral("cannot allocate %1 x %2 pixels").arg(reader.width).arg(reader.height));
        return std::nullopt;
    }
    // Rows a file cut short does not reach stay neutral grey, or transparent.
    image.fill(reader.has_alpha ? QColor(Qt::transparent) : QColor(128, 128, 128));
    if (!ReadRows(&reader, image.bits(), image.bytesPerLine())) {
        if (reader.rows_read == 0) {
            Fail(error, LoadError::Reason::Corrupt, QString::fromUtf8(reader.error));
            return std::nullopt;
        }
        // Like a browser: show what was read, and say why the rest is missing.
        decoded.warnings << QStringLiteral("truncated after %1 of %2 rows: %3")
                                .arg(reader.rows_read)
                                .arg(qint64(reader.height) * reader.passes)
                                .arg(QString::fromUtf8(reader.error));
    }
    if (reader.icc_profile != nullptr) {
        decoded.icc_profile = QByteArray(reinterpret_cast<const char*>(reader.icc_profile),
                                         static_cast<qsizetype>(reader.icc_length));
    }
    decoded.image =
        reader.has_alpha ? image.convertToFormat(QImage::Format_ARGB32_Premultiplied) : image;
    decoded.bit_depth = reader.bit_depth;
    return decoded;
}

}  // namespace tsuzuku
