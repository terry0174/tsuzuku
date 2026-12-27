#include "image/decoders/PngDecoder.h"

#include <QSysInfo>

#include <QByteArray>
#include <QColor>

#include <algorithm>
#include <csetjmp>
#include <cstring>
#include <vector>

#include <png.h>

#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

// libpng reports errors with longjmp. Everything the error path needs lives in
// this struct, outside the functions that call setjmp, so that no C++ object
// is skipped by the jump; those functions only use pointers.
// libpng's warnings kept: the first different ones, the others counted
// (docs/milestones/M31-bug-fixes.md); a file gives one for each of its
// broken chunks.
constexpr qsizetype kMaxWarnings = 10;

struct PngReader {
    QByteArrayView data;
    qsizetype position = 0;
    char error[256] = {};
    QStringList* warnings = nullptr;
    int more_warnings = 0;  // beyond kMaxWarnings, or the same again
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

    // Decoding smaller (docs/milestones/M18.5-memory.md, 工作項目 3): each
    // factor x factor block of the file is a pixel of the image, out_width
    // wide; the byte of alpha in the 4 of a pixel.
    int factor = 1;
    int out_width = 0;
    int alpha_index = 3;

    ~PngReader() { png_destroy_read_struct(&png, &info, nullptr); }
};

// Whether the header says interlaced (Adam7), which is decoded whole: the
// signature (8 bytes), then IHDR, its length and type (8), width and height
// (8), bit depth, colour type, compression, filter, interlace.
bool IsInterlaced(QByteArrayView data)
{
    return data.size() > 28 && data[28] != 0;
}

// The most an image of stored size is decoded smaller to be fitted in box:
// 8, 4 or 2, the largest that still covers the fitted size, so that scaling
// down to it keeps the quality (as JPEG's); 1 for not at all.
int ReductionFor(QSize stored, QSize box)
{
    const QSize fitted = FitWithin(stored, box);
    for (const int factor : {8, 4, 2}) {
        if ((stored.width() + factor - 1) / factor >= fitted.width() &&
            (stored.height() + factor - 1) / factor >= fitted.height()) {
            return factor;
        }
    }
    return 1;
}

QSize Reduced(QSize stored, int factor)
{
    return QSize((stored.width() + factor - 1) / factor, (stored.height() + factor - 1) / factor);
}

// Adds a row of the file as libpng gives it (4 bytes a pixel) to sums: for
// each pixel of the smaller image, the 4 sums of the reader.factor columns
// it covers. Premultiplied with transparency, as Qt scales images down, so
// that the colour of what is transparent does not show.
void AddRow(const PngReader& reader, const uchar* row, quint32* sums)
{
    const int width = int(reader.width);
    const uchar* pixel = row;
    for (int x = 0; x < reader.out_width; ++x) {
        quint32* sum = sums + qsizetype(x) * 4;
        const int columns = std::min(reader.factor, width - x * reader.factor);
        for (int column = 0; column < columns; ++column, pixel += 4) {
            if (reader.has_alpha) {
                const quint32 alpha = pixel[reader.alpha_index];
                for (int channel = 0; channel < 4; ++channel) {
                    sum[channel] += channel == reader.alpha_index
                                        ? alpha
                                        : (quint32(pixel[channel]) * alpha + 127) / 255;
                }
            } else {
                for (int channel = 0; channel < 4; ++channel) {
                    sum[channel] += pixel[channel];
                }
            }
        }
    }
}

// Writes the averages of sums, of blocks rows rows high, into out (a row of
// the smaller image), and clears sums for the next blocks.
void WriteRow(const PngReader& reader, int rows, quint32* sums, uchar* out)
{
    const int width = int(reader.width);
    for (int x = 0; x < reader.out_width; ++x) {
        const int columns = std::min(reader.factor, width - x * reader.factor);
        const quint32 count = quint32(columns) * quint32(rows);
        quint32* sum = sums + qsizetype(x) * 4;
        uchar* pixel = out + qsizetype(x) * 4;
        for (int channel = 0; channel < 4; ++channel) {
            pixel[channel] = uchar((sum[channel] + count / 2) / count);
            sum[channel] = 0;
        }
    }
}

// Ends the blocks a file cut short ends in, the rows missing in them taken
// as the colour the image was filled with (as when decoded whole): row is
// overwritten. Nothing to do when the file ends between two blocks.
void EndBlocks(const PngReader& reader, uchar* row, quint32* sums, QImage* image)
{
    const int factor = reader.factor;
    const int read = reader.rows_read % factor;
    if (read == 0) {
        return;
    }
    const int block = reader.rows_read / factor;
    const int rows = std::min(factor, int(reader.height) - block * factor);
    // Neutral grey, or transparent (premultiplied, all 0).
    for (png_uint_32 x = 0; x < reader.width; ++x) {
        for (int channel = 0; channel < 4; ++channel) {
            row[qsizetype(x) * 4 + channel] = reader.has_alpha                ? 0
                                              : channel == reader.alpha_index ? 255
                                                                              : 128;
        }
    }
    for (int missing = read; missing < rows; ++missing) {
        AddRow(reader, row, sums);
    }
    WriteRow(reader, rows, sums, image->bits() + qsizetype(block) * image->bytesPerLine());
}

void OnError(png_structp png, png_const_charp message)
{
    auto* reader = static_cast<PngReader*>(png_get_error_ptr(png));
    qstrncpy(reader->error, message, sizeof(reader->error));
    png_longjmp(png, 1);
}

void OnWarning(png_structp png, png_const_charp message)
{
    auto* reader = static_cast<PngReader*>(png_get_error_ptr(png));
    if (reader->warnings == nullptr) {
        return;
    }
    const QString warning = QString::fromUtf8(message);
    if (reader->warnings->size() < kMaxWarnings && !reader->warnings->contains(warning)) {
        reader->warnings->append(warning);
    } else {
        ++reader->more_warnings;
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

// Reads the rows (not interlaced) one by one into row, and averages each
// block of reader->factor of them into a row of pixels; rows_read counts
// them. False on error, with the rows of the blocks cut short in sums.
bool ReadRowsReduced(PngReader* reader, uchar* row, quint32* sums, uchar* pixels,
                     qsizetype bytes_per_line)
{
    if (setjmp(png_jmpbuf(reader->png))) {
        return false;
    }
    const png_uint_32 factor = png_uint_32(reader->factor);
    for (png_uint_32 y = 0; y < reader->height; ++y) {
        png_read_row(reader->png, row, nullptr);
        ++reader->rows_read;
        AddRow(*reader, row, sums);
        if ((y + 1) % factor == 0 || y + 1 == reader->height) {
            WriteRow(*reader, int(y % factor) + 1, sums,
                     pixels + qsizetype(y / factor) * bytes_per_line);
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
    // Texts and suggested palettes are not used: dropped unread, instead of
    // decompressed and kept (docs/milestones/M31-bug-fixes.md).
    static constexpr png_byte kUnused[] = "tEXt\0zTXt\0iTXt\0sPLT";
    png_set_keep_unknown_chunks(reader->png, PNG_HANDLE_CHUNK_NEVER, kUnused, 4);
    reader->info = png_create_info_struct(reader->png);
    return reader->info != nullptr;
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
        SetDecodeError(error, LoadError::Reason::Other, QStringLiteral("cannot initialize libpng"));
        return std::nullopt;
    }
    if (!ReadHeader(&reader, false)) {
        SetDecodeError(error, LoadError::Reason::Corrupt, QString::fromUtf8(reader.error));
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
        SetDecodeError(error, LoadError::Reason::Other, QStringLiteral("cannot initialize libpng"));
        return std::nullopt;
    }
    if (!ReadHeader(&reader, true)) {
        SetDecodeError(error, LoadError::Reason::Corrupt, QString::fromUtf8(reader.error));
        return std::nullopt;
    }
    const qint64 pixels = qint64(reader.width) * reader.height;
    if (options.max_pixels > 0 && pixels > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(reader.width).arg(reader.height));
        return std::nullopt;
    }
    const QSize stored(static_cast<int>(reader.width), static_cast<int>(reader.height));
    // Adam7's passes each go over the whole image: interlaced, decoded whole.
    if (options.target_size && reader.passes == 1) {
        reader.factor = ReductionFor(stored, *options.target_size);
    }
    const QSize size = Reduced(stored, reader.factor);
    // Averaged premultiplied while read; or premultiplied once read whole.
    const QImage::Format format = !reader.has_alpha   ? QImage::Format_RGB32
                                  : reader.factor > 1 ? QImage::Format_ARGB32_Premultiplied
                                                      : QImage::Format_ARGB32;
    QImage image(size, format);
    if (image.isNull()) {
        SetDecodeError(
            error, LoadError::Reason::OutOfMemory,
            QStringLiteral("cannot allocate %1 x %2 pixels").arg(size.width()).arg(size.height()));
        return std::nullopt;
    }
    // Rows a file cut short does not reach stay neutral grey, or transparent.
    image.fill(reader.has_alpha ? QColor(Qt::transparent) : QColor(128, 128, 128));
    bool read = false;
    if (reader.factor > 1) {
        reader.out_width = size.width();
        reader.alpha_index = QSysInfo::ByteOrder == QSysInfo::LittleEndian ? 3 : 0;
        std::vector<uchar> row(
            std::max<size_t>(png_get_rowbytes(reader.png, reader.info), size_t(reader.width) * 4));
        std::vector<quint32> sums(size_t(size.width()) * 4);
        read =
            ReadRowsReduced(&reader, row.data(), sums.data(), image.bits(), image.bytesPerLine());
        if (!read) {
            EndBlocks(reader, row.data(), sums.data(), &image);
        }
    } else {
        read = ReadRows(&reader, image.bits(), image.bytesPerLine());
    }
    if (!read) {
        if (reader.rows_read == 0) {
            SetDecodeError(error, LoadError::Reason::Corrupt, QString::fromUtf8(reader.error));
            return std::nullopt;
        }
        // Like a browser: show what was read, and say why the rest is missing.
        decoded.warnings << QStringLiteral("truncated after %1 of %2 rows: %3")
                                .arg(reader.rows_read)
                                .arg(qint64(reader.height) * reader.passes)
                                .arg(QString::fromUtf8(reader.error));
    }
    if (reader.more_warnings > 0) {
        decoded.warnings << QStringLiteral("%1 more warnings").arg(reader.more_warnings);
    }
    if (reader.icc_profile != nullptr) {
        decoded.icc_profile = QByteArray(reinterpret_cast<const char*>(reader.icc_profile),
                                         static_cast<qsizetype>(reader.icc_length));
    }
    if (image.format() == QImage::Format_ARGB32) {
        image.convertTo(QImage::Format_ARGB32_Premultiplied);  // in place: no copy
    }
    decoded.image = std::move(image);
    decoded.bit_depth = reader.bit_depth;
    return decoded;
}

QSize PngDecoder::DecodedSize(QByteArrayView data, const ImageInfo& info,
                              const DecodeOptions& options) const
{
    if (!options.target_size || IsInterlaced(data)) {
        return info.size;
    }
    return Reduced(info.size, ReductionFor(info.size, *options.target_size));
}

qint64 PngDecoder::DecodeMemory(QByteArrayView data, const ImageInfo& info,
                                const DecodeOptions& options) const
{
    const QSize size = DecodedSize(data, info, options);
    if (size == info.size) {
        return ImageBytes(size);
    }
    // A row of the file as libpng gives it, and the sums of a row of blocks.
    return ImageBytes(size) + qint64(info.size.width()) * 4 +
           qint64(size.width()) * 4 * qint64(sizeof(quint32));
}

}  // namespace tsuzuku
