// The GIF, BMP and TIFF images of the test set, which the program decodes with
// Qt. Qt writes the 24-bit and palette BMP files and the single-page TIFF
// files; it cannot write GIF, 32-bit BMP with alpha or multi-page TIFF, so
// those are written here from the format specifications.

#include <QBuffer>
#include <QColorSpace>
#include <QImageIOHandler>
#include <QImageWriter>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QTransform>

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <utility>

#include <QDir>

#include "Cases.h"
#include "Generator.h"
#include "Pattern.h"
#include "Transforms.h"

namespace tsuzuku::test_images {

namespace {

void AppendLe16(QByteArray& bytes, int value)
{
    bytes.append(static_cast<char>(value & 0xFF));
    bytes.append(static_cast<char>((value >> 8) & 0xFF));
}

void AppendLe32(QByteArray& bytes, qint64 value)
{
    AppendLe16(bytes, static_cast<int>(value & 0xFFFF));
    AppendLe16(bytes, static_cast<int>((value >> 16) & 0xFFFF));
}

void PutLe32(QByteArray& bytes, qsizetype at, qint64 value)
{
    for (int i = 0; i < 4; ++i) {
        bytes[at + i] = static_cast<char>((value >> (8 * i)) & 0xFF);
    }
}

// --- GIF (GIF89a specification) ---

// Codes of varying width, least significant bit first.
class BitWriter {
public:
    void Write(int code, int width)
    {
        buffer_ |= static_cast<uint32_t>(code) << bits_;
        bits_ += width;
        while (bits_ >= 8) {
            bytes_.append(static_cast<char>(buffer_ & 0xFF));
            buffer_ >>= 8;
            bits_ -= 8;
        }
    }

    QByteArray Finish()
    {
        if (bits_ > 0) {
            bytes_.append(static_cast<char>(buffer_ & 0xFF));
        }
        return bytes_;
    }

private:
    QByteArray bytes_;
    uint32_t buffer_ = 0;
    int bits_ = 0;
};

// LZW as GIF uses it: a clear code first, codes widen as the table grows (up
// to 12 bits), and the table starts again when full.
QByteArray Lzw(const QByteArray& indices, int min_code_size)
{
    const int clear = 1 << min_code_size;
    const int end = clear + 1;
    int width = min_code_size + 1;
    int last = end;  // the last code in the table
    std::map<std::pair<int, int>, int> table;
    BitWriter out;
    out.Write(clear, width);
    int prefix = -1;
    for (const char c : indices) {
        const int index = static_cast<uint8_t>(c);
        if (prefix < 0) {
            prefix = index;
            continue;
        }
        if (const auto found = table.find({prefix, index}); found != table.end()) {
            prefix = found->second;
            continue;
        }
        out.Write(prefix, width);
        table[{prefix, index}] = ++last;
        if (last == (1 << width) && width < 12) {
            ++width;
        }
        if (last == 4095) {
            out.Write(clear, width);
            table.clear();
            width = min_code_size + 1;
            last = end;
        }
        prefix = index;
    }
    out.Write(prefix, width);
    // The decoder adds a code on reading the last one, and widens like this.
    if (last + 1 == (1 << width) && width < 12) {
        ++width;
    }
    out.Write(end, width);
    return out.Finish();
}

// Data in sub-blocks of at most 255 bytes, then an empty one.
QByteArray SubBlocks(const QByteArray& data)
{
    QByteArray blocks;
    for (qsizetype at = 0; at < data.size(); at += 255) {
        const QByteArray block = data.mid(at, 255);
        blocks.append(static_cast<char>(block.size()));
        blocks.append(block);
    }
    blocks.append('\0');
    return blocks;
}

// A GIF file with a global colour table of the four pattern colours; the
// colour with alpha 0, if any, is the transparent one. More than one frame:
// an animation that loops, half a second per frame.
QByteArray Gif(const QList<QImage>& frames, const std::array<QColor, 4>& palette)
{
    int transparent = -1;
    for (int i = 0; i < 4; ++i) {
        if (palette[i].alpha() == 0) {
            transparent = i;
        }
    }
    const QImage& first = frames.first();
    QByteArray gif("GIF89a");
    AppendLe16(gif, first.width());
    AppendLe16(gif, first.height());
    gif.append(static_cast<char>(0xF1));  // a global table of 4 colours, 8 bits per primary
    gif.append('\0');                     // background colour
    gif.append('\0');                     // pixel aspect ratio
    for (const QColor& color : palette) {
        gif.append(static_cast<char>(color.red()));
        gif.append(static_cast<char>(color.green()));
        gif.append(static_cast<char>(color.blue()));
    }
    if (frames.size() > 1) {
        gif.append(
            "\x21\xFF\x0B"
            "NETSCAPE2.0"
            "\x03\x01\x00\x00\x00",
            19);  // loop forever
    }
    for (const QImage& frame : frames) {
        if (frames.size() > 1 || transparent >= 0) {
            gif.append("\x21\xF9\x04", 3);  // graphic control extension
            gif.append(static_cast<char>(transparent >= 0 ? 0x01 : 0x00));
            AppendLe16(gif, frames.size() > 1 ? 50 : 0);  // in 1/100 seconds
            gif.append(static_cast<char>(std::max(transparent, 0)));
            gif.append('\0');
        }
        gif.append(',');  // image descriptor: the whole screen, no local table
        AppendLe16(gif, 0);
        AppendLe16(gif, 0);
        AppendLe16(gif, frame.width());
        AppendLe16(gif, frame.height());
        gif.append('\0');
        QByteArray indices;
        for (int y = 0; y < frame.height(); ++y) {
            for (int x = 0; x < frame.width(); ++x) {
                const QRgb pixel = frame.pixel(x, y);
                int index = 0;
                while (index < 3 && palette[index].rgba() != pixel) {
                    ++index;
                }
                indices.append(static_cast<char>(index));
            }
        }
        gif.append('\x02');  // LZW minimum code size
        gif.append(SubBlocks(Lzw(indices, 2)));
    }
    gif.append(';');  // trailer
    return gif;
}

// A frame of an animated GIF: its pixels, colours of the palette (the
// transparent one where what is under it shows), where on the screen, how
// long in 1/100 seconds, and what becomes of its area once it has been shown
// (the disposal method): 1 left as it is, 2 cleared to the background (the
// transparent colour here), 3 put back as it was before the frame.
struct GifFrame {
    QImage pixels;
    QPoint at;
    int delay_cs = 0;
    int disposal = 1;
};

// An animated GIF of screen size with a global table of palette, whose colour
// with alpha 0 is the transparent one, used by every frame, and the
// background. loops: the count of the NETSCAPE2.0 extension (0 for
// forever); without it, the animation plays once.
QByteArray AnimatedGif(QSize screen, const QList<GifFrame>& frames,
                       const std::array<QColor, 4>& palette, std::optional<int> loops)
{
    int transparent = 0;
    for (int i = 0; i < 4; ++i) {
        if (palette[i].alpha() == 0) {
            transparent = i;
        }
    }
    QByteArray gif("GIF89a");
    AppendLe16(gif, screen.width());
    AppendLe16(gif, screen.height());
    gif.append(static_cast<char>(0xF1));         // a global table of 4 colours, 8 bits per primary
    gif.append(static_cast<char>(transparent));  // background colour
    gif.append('\0');                            // pixel aspect ratio
    for (const QColor& color : palette) {
        gif.append(static_cast<char>(color.red()));
        gif.append(static_cast<char>(color.green()));
        gif.append(static_cast<char>(color.blue()));
    }
    if (loops) {
        gif.append(
            "\x21\xFF\x0B"
            "NETSCAPE2.0"
            "\x03\x01",
            16);
        AppendLe16(gif, *loops);
        gif.append('\0');
    }
    for (const GifFrame& frame : frames) {
        gif.append("\x21\xF9\x04", 3);                                // graphic control extension
        gif.append(static_cast<char>((frame.disposal << 2) | 0x01));  // with the transparent colour
        AppendLe16(gif, frame.delay_cs);
        gif.append(static_cast<char>(transparent));
        gif.append('\0');
        gif.append(',');  // image descriptor: no local table
        AppendLe16(gif, frame.at.x());
        AppendLe16(gif, frame.at.y());
        AppendLe16(gif, frame.pixels.width());
        AppendLe16(gif, frame.pixels.height());
        gif.append('\0');
        QByteArray indices;
        for (int y = 0; y < frame.pixels.height(); ++y) {
            for (int x = 0; x < frame.pixels.width(); ++x) {
                const QRgb pixel = frame.pixels.pixel(x, y);
                int index = 0;
                while (index < 3 && (qAlpha(pixel) == 0 ? index != transparent
                                                        : palette[index].rgba() != pixel)) {
                    ++index;
                }
                indices.append(static_cast<char>(index));
            }
        }
        gif.append('\x02');  // LZW minimum code size
        gif.append(SubBlocks(Lzw(indices, 2)));
    }
    gif.append(';');  // trailer
    return gif;
}

// The frames of an animated GIF as browsers show them: each drawn on the
// screen, transparent to begin with, over what the frame before left after
// its disposal.
QList<QImage> ComposeGif(QSize screen, const QList<GifFrame>& frames)
{
    QImage canvas(screen, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);
    canvas.setColorSpace(QColorSpace::SRgb);
    QList<QImage> shown;
    for (const GifFrame& frame : frames) {
        const QImage before = canvas.copy();
        for (int y = 0; y < frame.pixels.height(); ++y) {
            for (int x = 0; x < frame.pixels.width(); ++x) {
                const QRgb pixel = frame.pixels.pixel(x, y);
                if (qAlpha(pixel) != 0) {
                    canvas.setPixel(frame.at + QPoint(x, y), pixel);
                }
            }
        }
        shown.append(canvas.copy());
        if (frame.disposal == 2) {
            const QRect area(frame.at, frame.pixels.size());
            for (int y = area.top(); y <= area.bottom(); ++y) {
                for (int x = area.left(); x <= area.right(); ++x) {
                    canvas.setPixel(x, y, qRgba(0, 0, 0, 0));
                }
            }
        } else if (frame.disposal == 3) {
            canvas = before;
        }
    }
    return shown;
}

// --- BMP ---

// A 32-bit BMP file with alpha: a BITMAPV5HEADER with bit fields, as Windows
// writes them. Rows from the bottom up, B, G, R, A in each pixel.
QByteArray Bmp32(const QImage& image)
{
    const int width = image.width();
    const int height = image.height();
    const qint64 pixels_size = qint64(width) * height * 4;
    QByteArray bmp("BM");
    AppendLe32(bmp, 14 + 124 + pixels_size);
    AppendLe32(bmp, 0);
    AppendLe32(bmp, 14 + 124);  // where the pixels start
    AppendLe32(bmp, 124);       // BITMAPV5HEADER
    AppendLe32(bmp, width);
    AppendLe32(bmp, height);
    AppendLe16(bmp, 1);   // planes
    AppendLe16(bmp, 32);  // bits per pixel
    AppendLe32(bmp, 3);   // BI_BITFIELDS
    AppendLe32(bmp, pixels_size);
    AppendLe32(bmp, 2835);  // 72 dpi
    AppendLe32(bmp, 2835);
    AppendLe32(bmp, 0);  // colours used
    AppendLe32(bmp, 0);  // important colours
    AppendLe32(bmp, 0x00FF0000);
    AppendLe32(bmp, 0x0000FF00);
    AppendLe32(bmp, 0x000000FF);
    AppendLe32(bmp, 0xFF000000);
    AppendLe32(bmp, 0x73524742);            // LCS_sRGB
    bmp.append(QByteArray(36 + 12, '\0'));  // end points and gamma, unused with sRGB
    AppendLe32(bmp, 4);                     // LCS_GM_IMAGES
    AppendLe32(bmp, 0);                     // no profile
    AppendLe32(bmp, 0);
    AppendLe32(bmp, 0);
    for (int y = height - 1; y >= 0; --y) {
        for (int x = 0; x < width; ++x) {
            AppendLe32(bmp, image.pixel(x, y));  // 0xAARRGGBB, not premultiplied
        }
    }
    return bmp;
}

// The width and height of a BMP file changed, as a damaged or hostile header.
QByteArray WithBmpSize(QByteArray bmp, int width, int height)
{
    PutLe32(bmp, 18, width);
    PutLe32(bmp, 22, height);
    return bmp;
}

// --- TIFF (TIFF 6.0 specification) ---

// A TIFF file of uncompressed 8-bit RGB pages, little-endian.
QByteArray MultiPageTiff(const QList<QImage>& pages)
{
    QByteArray tiff("II\x2A\x00", 4);
    AppendLe32(tiff, 0);
    qsizetype link = 4;  // where the offset of the next directory goes
    for (const QImage& page : pages) {
        const qsizetype pixels = tiff.size();
        for (int y = 0; y < page.height(); ++y) {
            for (int x = 0; x < page.width(); ++x) {
                const QRgb pixel = page.pixel(x, y);
                tiff.append(static_cast<char>(qRed(pixel)));
                tiff.append(static_cast<char>(qGreen(pixel)));
                tiff.append(static_cast<char>(qBlue(pixel)));
            }
        }
        const qsizetype bits = tiff.size();
        for (int i = 0; i < 3; ++i) {
            AppendLe16(tiff, 8);
        }
        PutLe32(tiff, link, tiff.size());  // directories start on a word boundary: sizes are even
        struct Entry {
            int tag;
            int type;  // 3: SHORT, 4: LONG
            int count;
            qint64 value;
        };
        const Entry entries[] = {
            {256, 4, 1, page.width()},
            {257, 4, 1, page.height()},
            {258, 3, 3, bits},  // bits per sample: 8, 8, 8
            {259, 3, 1, 1},     // no compression
            {262, 3, 1, 2},     // RGB
            {273, 4, 1, pixels},
            {277, 3, 1, 3},  // samples per pixel
            {278, 4, 1, page.height()},
            {279, 4, 1, qint64(page.width()) * page.height() * 3},
        };
        AppendLe16(tiff, static_cast<int>(std::size(entries)));
        for (const Entry& entry : entries) {
            AppendLe16(tiff, entry.tag);
            AppendLe16(tiff, entry.type);
            AppendLe32(tiff, entry.count);
            if (entry.type == 3 && entry.count == 1) {
                AppendLe16(tiff, static_cast<int>(entry.value));  // left in the value field
                AppendLe16(tiff, 0);
            } else {
                AppendLe32(tiff, entry.value);
            }
        }
        link = tiff.size();
        AppendLe32(tiff, 0);  // no next directory, until one is added
    }
    return tiff;
}

// --- Written by Qt ---

QByteArray WriteWithQt(const QImage& image, const char* format,
                       const std::function<void(QImageWriter&)>& configure = {})
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    QImageWriter writer(&buffer, format);
    if (configure) {
        configure(writer);
    }
    return writer.write(image) ? bytes : QByteArray();
}

// Qt's names of the EXIF orientations (the same table as Qt's own).
QImageIOHandler::Transformations TransformationFor(int exif)
{
    static constexpr std::array<QImageIOHandler::Transformation, 8> kTable{
        QImageIOHandler::TransformationNone,
        QImageIOHandler::TransformationMirror,
        QImageIOHandler::TransformationRotate180,
        QImageIOHandler::TransformationFlip,
        QImageIOHandler::TransformationFlipAndRotate90,
        QImageIOHandler::TransformationRotate90,
        QImageIOHandler::TransformationMirrorAndRotate90,
        QImageIOHandler::TransformationRotate270,
    };
    return kTable[static_cast<size_t>(exif - 1)];
}

}  // namespace

namespace {

// The counter's colours, for GIF: the fourth, transparent, is not used.
std::array<QColor, 4> CounterPalette()
{
    return {QColor::fromRgba(kCounterBackground), QColor::fromRgba(kCounterDigits),
            QColor::fromRgba(kCounterBar), QColor(0, 0, 0, 0)};
}

// The counter (CounterFrame()) of count frames of size, numbered from 1,
// each shown delay_cs hundredths of a second; loops as AnimatedGif().
QByteArray CounterGif(QSize size, int count, int delay_cs, std::optional<int> loops)
{
    QList<GifFrame> frames;
    for (int i = 1; i <= count; ++i) {
        frames.append({CounterFrame(size, i, i, count), QPoint(0, 0), delay_cs, 1});
    }
    return AnimatedGif(size, frames, CounterPalette(), loops);
}

}  // namespace

QByteArray LoopingGif(QSize screen, const QList<QImage>& frames,
                      const std::array<QColor, 4>& palette, int delay_cs)
{
    QList<GifFrame> gif_frames;
    for (const QImage& frame : frames) {
        gif_frames.append({frame, QPoint(0, 0), delay_cs, 1});
    }
    return AnimatedGif(screen, gif_frames, palette, 0);
}

bool WriteGifAnimations(const QString& folder, bool measure, QString* error)
{
    const QDir dir(folder);
    if (measure) {
        return WriteFileTo(dir.filePath(QStringLiteral("measure 500x500 60.gif")),
                           CounterGif(QSize(500, 500), 60, 4, 0), error);
    }
    const QSize square(480, 480);
    // 01: numbers 1 to 30, 0.1 s each, looping.
    const QByteArray counter = CounterGif(square, 30, 10, 0);
    // 04: the delays written on the frames.
    constexpr std::array<int, 5> kDelaysMs{0, 10, 20, 500, 2000};
    QList<GifFrame> delays;
    for (size_t i = 0; i < kDelaysMs.size(); ++i) {
        const int position = static_cast<int>(i) + 1;
        delays.append({CounterFrame(square, kDelaysMs.at(i), position, 5), QPoint(0, 0),
                       kDelaysMs.at(i) / 10, 1});
    }
    // 05: the disposal methods on a screen red on the left and green on the
    // right: a blue square cleared to transparent after it, a red ring put
    // back as it was after it (green shows in its hole meanwhile), a blue
    // bar and a green square left as they are.
    const QColor red(230, 30, 30);
    const QColor green(30, 200, 60);
    const QColor blue(40, 70, 230);
    const QSize screen(480, 360);
    QImage first(screen, QImage::Format_ARGB32);
    first.fill(red);
    for (int y = 0; y < screen.height(); ++y) {
        for (int x = screen.width() / 2; x < screen.width(); ++x) {
            first.setPixel(x, y, green.rgba());
        }
    }
    QImage bar(480, 60, QImage::Format_ARGB32);
    bar.fill(blue);
    const QList<GifFrame> disposal{
        {first, QPoint(0, 0), 70, 1},
        {MakeSquare(120, blue), QPoint(60, 60), 70, 2},
        {MakeSquare(120, red, 60), QPoint(300, 60), 70, 3},
        {bar, QPoint(0, 240), 70, 1},
        {MakeSquare(120, green), QPoint(180, 120), 70, 1},
    };
    const std::array<QColor, 4> colours{red, green, blue, QColor(0, 0, 0, 0)};
    return WriteFileTo(dir.filePath(QStringLiteral("01 counter.gif")), counter, error) &&
           WriteFileTo(dir.filePath(QStringLiteral("04 delays.gif")),
                       AnimatedGif(square, delays, CounterPalette(), 0), error) &&
           WriteFileTo(dir.filePath(QStringLiteral("05 disposal.gif")),
                       AnimatedGif(screen, disposal, colours, 0), error) &&
           // 07: without the NETSCAPE2.0 extension, played once by the file.
           WriteFileTo(dir.filePath(QStringLiteral("07 once.gif")),
                       CounterGif(square, 10, 20, std::nullopt), error) &&
           // 11: 01 cut in the middle.
           WriteFileTo(dir.filePath(QStringLiteral("11 truncated.gif")),
                       counter.left(counter.size() / 2), error);
}

bool AddQtCases(Generator& generator)
{
    const QImage rgb = MakePattern(PatternKind::Rgb);
    const QString rgb_reference = Generator::ReferenceFor(PatternKind::Rgb);
    const std::array<QColor, 4> colors = QuadrantColors(PatternKind::Rgb);
    const QColorSpace p3(QColorSpace::DisplayP3);
    QImage p3_pixels = StoredInColorSpace(rgb, p3);
    p3_pixels.setColorSpace(p3);
    QList<QRgb> palette;
    for (const QColor& color : colors) {
        palette << color.rgb();
    }

    const QByteArray gif = Gif({rgb}, colors);
    const QByteArray bmp24 = WriteWithQt(rgb, "bmp");
    const QByteArray tiff =
        WriteWithQt(rgb, "tiff", [](QImageWriter& writer) { writer.setCompression(1); });  // LZW

    struct Item {
        Case test_case;
        QByteArray bytes;
    };
    const QList<Item> items{
        {{"qt/still.gif", rgb_reference, "exact", {}, {}, "a still GIF"}, gif},
        {{"qt/transparent.gif",
          Generator::ReferenceFor(PatternKind::Cutout),
          "exact",
          {},
          {},
          "a transparent colour"},
         Gif({MakePattern(PatternKind::Cutout)}, QuadrantColors(PatternKind::Cutout))},
        {{"qt/24bit.bmp", rgb_reference, "exact", {}, {}, "24-bit, written by Qt"}, bmp24},
        {{"qt/32bit-alpha.bmp",
          Generator::ReferenceFor(PatternKind::Rgba),
          "exact",
          {},
          {},
          "32-bit with alpha (BITMAPV5HEADER, bit fields)"},
         Bmp32(MakePattern(PatternKind::Rgba))},
        {{"qt/palette.bmp", rgb_reference, "exact", {}, {}, "4-bit palette, written by Qt"},
         WriteWithQt(rgb.convertToFormat(QImage::Format_Indexed8, palette), "bmp")},
        {{"qt/rgb.tif", rgb_reference, "exact", {}, {}, "8-bit RGB, LZW, written by Qt"}, tiff},
        {{"qt/orientation-6.tif",
          rgb_reference,
          "exact",
          {},
          {},
          "stored turned, with orientation 6"},
         WriteWithQt(StoredForOrientation(rgb, 6), "tiff",
                     [](QImageWriter& writer) { writer.setTransformation(TransformationFor(6)); })},
        {{"qt/orientation-5.tif",
          rgb_reference,
          "exact",
          {},
          {},
          "stored transposed, with orientation 5"},
         WriteWithQt(StoredForOrientation(rgb, 5), "tiff",
                     [](QImageWriter& writer) { writer.setTransformation(TransformationFor(5)); })},
        {{"qt/icc-display-p3.tif",
          rgb_reference,
          "exact",
          {},
          {},
          "Display P3 colours with its profile"},
         WriteWithQt(p3_pixels, "tiff")},
        {{"qt/two-pages.tif", rgb_reference, "exact", "pages", {}, "two pages: the first is shown"},
         MultiPageTiff({rgb, rgb.transformed(QTransform().rotate(180))})},
        {{"broken/gif-truncated.gif",
          rgb_reference,
          "partial",
          "truncated",
          {},
          "cut in the image data: Qt decodes the rows before the cut"},
         gif.left(gif.size() * 2 / 3)},
        {{"broken/gif-corrupt.gif", {}, {}, {}, "corrupt", "a GIF header, then noise"},
         gif.left(13) + QByteArray(64, '\x5A')},
        {{"broken/bmp-truncated.bmp",
          rgb_reference,
          "partial",
          "truncated",
          {},
          "cut halfway: Qt decodes the rows before the cut"},
         bmp24.left(bmp24.size() / 2)},
        {{"broken/bmp-huge.bmp",
          {},
          {},
          {},
          "too_large",
          "the header says 20000 x 10000 (Qt itself refuses more than 16384 x 16384)"},
         WithBmpSize(bmp24, 20000, 10000)},
        {{"broken/tiff-truncated.tif", {}, {}, {}, "corrupt", "cut halfway"},
         tiff.left(tiff.size() / 2)},
        {{"broken/tiff-corrupt.tif", {}, {}, {}, "corrupt", "a TIFF header, then noise"},
         tiff.left(8) + QByteArray(64, '\x5A')},
    };
    for (const Item& item : items) {
        if (item.bytes.isEmpty() || !generator.Add(item.test_case, item.bytes)) {
            return false;
        }
    }

    // Animations (M12): every frame as decoded, how long each is shown, and
    // how many times the animation plays (0: forever; GIF counts the repeats
    // after the first time).
    const QSize screen(kPatternWidth, kPatternHeight);
    const std::array<QColor, 4> cutout = QuadrantColors(PatternKind::Cutout);
    const QList<GifFrame> frames{
        {MakePattern(PatternKind::Cutout), QPoint(0, 0), 10, 1},
        {MakeSquare(16, cutout[2], 8), QPoint(8, 8), 0, 1},  // blue around a hole, left
        {MakeSquare(16, cutout[0]), QPoint(40, 8), 2, 2},    // red, then cleared
        {MakeSquare(16, cutout[1]), QPoint(8, 28), 5, 3},    // green, then put back
        {MakeSquare(8, cutout[2]), QPoint(48, 32), 100, 1},  // blue, on the transparent quarter
    };
    const QList<QImage> shown = ComposeGif(screen, frames);
    const QList<int> delays{100, 0, 20, 50, 1000};
    const QByteArray animation = AnimatedGif(screen, frames, cutout, 0);
    // Each frame cleared after it is shown: the second is the turned pattern.
    const QImage turned = MakePattern(PatternKind::Cutout).transformed(QTransform().rotate(180));
    const QList<GifFrame> two{{MakePattern(PatternKind::Cutout), QPoint(0, 0), 10, 2},
                              {turned, QPoint(0, 0), 10, 2}};
    // Cut in the middle of the fourth frame: the three before it are whole.
    const QByteArray three = AnimatedGif(screen, frames.first(3), cutout, 0);
    const QByteArray four = AnimatedGif(screen, frames.first(4), cutout, 0);
    const qsizetype cut = three.size() - 1 + (four.size() - three.size()) / 2;
    return generator.AddAnimation({"qt/animated.gif",
                                   rgb_reference,
                                   "exact",
                                   {},
                                   {},
                                   "two frames, half a second each, looping"},
                                  Gif({rgb, rgb.transformed(QTransform().rotate(180))}, colors),
                                  {{rgb_reference, 500}, {Generator::TurnedReference(), 500}}, 0) &&
           generator.AddDrawnAnimation(
               {"qt/animation.gif",
                {},
                "exact",
                {},
                {},
                "five frames over part of the screen: transparency, the three disposal methods, "
                "delays from 0 to 1 second; looping"},
               animation, shown, delays, 0) &&
           generator.AddDrawnAnimation(
               {"qt/animation-once.gif",
                {},
                "exact",
                {},
                {},
                "two frames, without the NETSCAPE2.0 extension: played once"},
               AnimatedGif(screen, two, cutout, std::nullopt), ComposeGif(screen, two), {100, 100},
               1) &&
           generator.AddDrawnAnimation(
               {"qt/animation-loops.gif",
                {},
                "exact",
                {},
                {},
                "two frames repeated twice after the first time: played three times"},
               AnimatedGif(screen, two, cutout, 2), ComposeGif(screen, two), {100, 100}, 3) &&
           generator.AddDrawnAnimation({"broken/gif-animation-truncated.gif",
                                        {},
                                        "exact",
                                        "truncated",
                                        {},
                                        "qt/animation.gif cut in the fourth frame: the three "
                                        "before it are whole"},
                                       animation.left(cut), shown.first(3), delays.first(3), 0);
}

}  // namespace tsuzuku::test_images
