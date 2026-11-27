// The large images of the memory measurements (docs/milestones/
// M18.5-memory.md, 量測工具; scripts/make-test-folders.ps1 -Memory): PNG
// pages far larger than a comic's. Their rows repeat a few patterns, so that
// writing them is quick and the files are small; decoding them takes the
// memory of their whole size all the same.

#include <QDir>
#include <QFile>

#include <png.h>

#include <vector>

#include "Cases.h"

namespace tsuzuku::test_images {

namespace {

void WriteToFile(png_structp png, png_bytep data, png_size_t length)
{
    auto* file = static_cast<QFile*>(png_get_io_ptr(png));
    if (file->write(reinterpret_cast<const char*>(data), static_cast<qint64>(length)) !=
        static_cast<qint64>(length)) {
        png_error(png, "cannot write");
    }
}

void FlushFile(png_structp png)
{
    static_cast<QFile*>(png_get_io_ptr(png))->flush();
}

// libpng reports errors with longjmp; MSVC warns about any setjmp in C++.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4611)
#endif

// An RGB PNG of width x height at path, written a row at a time: its rows are
// 64 patterns, each repeated over 7 rows, and seed makes each file different.
bool WritePatternPng(const QString& path, int width, int height, int seed, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        *error = QStringLiteral("cannot write %1: %2").arg(path, file.errorString());
        return false;
    }
    std::vector<std::vector<png_byte>> rows(64, std::vector<png_byte>(size_t(width) * 3));
    for (int r = 0; r < 64; ++r) {
        for (int x = 0; x < width; ++x) {
            const int value = (x * (r + 3) + seed * 37 + r * 11) & 0xFF;
            rows[size_t(r)][size_t(x) * 3] = png_byte(value);
            rows[size_t(r)][size_t(x) * 3 + 1] = png_byte((value * 3 + r) & 0xFF);
            rows[size_t(r)][size_t(x) * 3 + 2] = png_byte((255 - value + seed) & 0xFF);
        }
    }
    png_structp png = png_create_write_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png_create_info_struct(png);
    // libpng's errors jump back here; nothing with a destructor is created
    // after this point.
    if (setjmp(png_jmpbuf(png))) {
        png_destroy_write_struct(&png, &info);
        *error = QStringLiteral("cannot write %1").arg(path);
        return false;
    }
    png_set_write_fn(png, &file, WriteToFile, FlushFile);
    png_set_compression_level(png, 1);  // quick; the repeated rows still compress well
    png_set_filter(png, PNG_FILTER_TYPE_BASE, PNG_FILTER_NONE);
    png_set_IHDR(png, info, static_cast<png_uint_32>(width), static_cast<png_uint_32>(height), 8,
                 PNG_COLOR_TYPE_RGB, PNG_INTERLACE_NONE, PNG_COMPRESSION_TYPE_DEFAULT,
                 PNG_FILTER_TYPE_DEFAULT);
    png_write_info(png, info);
    for (int y = 0; y < height; ++y) {
        png_write_row(png, rows[size_t((y / 7 + seed) % 64)].data());
    }
    png_write_end(png, nullptr);
    png_destroy_write_struct(&png, &info);
    return true;
}

#ifdef _MSC_VER
#pragma warning(pop)
#endif

}  // namespace

bool WriteMemoryImages(const QString& folder, QString* error)
{
    const QDir root(folder);
    if (!root.mkpath(QStringLiteral("large-png")) || !root.mkpath(QStringLiteral("webtoon"))) {
        *error = QStringLiteral("cannot create the folders in %1").arg(folder);
        return false;
    }
    for (int i = 1; i <= 12; ++i) {
        const QString name = QStringLiteral("large-png/%1.png").arg(i, 2, 10, QLatin1Char('0'));
        if (!WritePatternPng(root.filePath(name), 6000, 9000, i, error)) {
            return false;
        }
    }
    return WritePatternPng(root.filePath(QStringLiteral("webtoon/001.png")), 800, 80000, 99, error);
}

}  // namespace tsuzuku::test_images
