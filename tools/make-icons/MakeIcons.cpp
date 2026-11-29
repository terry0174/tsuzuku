#include "MakeIcons.h"

#include <QBuffer>
#include <QIODevice>
#include <QPainter>
#include <QRectF>
#include <QSvgRenderer>

namespace tsuzuku {

namespace {

constexpr int kDirectorySize = 6;
constexpr int kEntrySize = 16;
constexpr int kBitmapHeaderSize = 40;  // BITMAPINFOHEADER
constexpr int kLargest = 256;          // the most an .ico entry holds
constexpr int kPngSide = 256;          // stored as PNG, as Windows' own icons
const QByteArray kPngSignature = QByteArrayLiteral("\x89PNG\r\n\x1a\n");

void PutWord(QByteArray& bytes, quint32 value)
{
    bytes.append(static_cast<char>(value & 0xFF));
    bytes.append(static_cast<char>((value >> 8) & 0xFF));
}

void PutDword(QByteArray& bytes, quint32 value)
{
    PutWord(bytes, value & 0xFFFF);
    PutWord(bytes, value >> 16);
}

quint16 Word(const QByteArray& bytes, qsizetype at)
{
    return static_cast<quint16>(static_cast<quint8>(bytes[at]) |
                                (static_cast<quint8>(bytes[at + 1]) << 8));
}

quint32 Dword(const QByteArray& bytes, qsizetype at)
{
    return Word(bytes, at) | (static_cast<quint32>(Word(bytes, at + 2)) << 16);
}

int MaskRowBytes(int width)
{
    return (width + 31) / 32 * 4;  // each row is a whole number of 32-bit words
}

// A 32-bit bitmap as an .ico stores it: the header, with twice the height for
// the colours and the mask; the colours bottom-up in BGRA with straight
// alpha; then the 1-bit mask, bottom-up too, set where the image is
// transparent (what the alpha says, for those that read only the mask).
QByteArray Bitmap(const QImage& image)
{
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    const int width = argb.width();
    const int height = argb.height();
    const int mask_row = MaskRowBytes(width);
    QByteArray bytes;
    PutDword(bytes, kBitmapHeaderSize);
    PutDword(bytes, static_cast<quint32>(width));
    PutDword(bytes, static_cast<quint32>(height * 2));
    PutWord(bytes, 1);   // planes
    PutWord(bytes, 32);  // bits per pixel
    PutDword(bytes, 0);  // BI_RGB: not compressed
    PutDword(bytes, static_cast<quint32>(width * height * 4 + mask_row * height));
    for (int i = 0; i < 4; ++i) {
        PutDword(bytes, 0);  // pixels per metre (2), colours used and important
    }
    for (int y = height - 1; y >= 0; --y) {
        const auto* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < width; ++x) {
            bytes.append(static_cast<char>(qBlue(line[x])));
            bytes.append(static_cast<char>(qGreen(line[x])));
            bytes.append(static_cast<char>(qRed(line[x])));
            bytes.append(static_cast<char>(qAlpha(line[x])));
        }
    }
    for (int y = height - 1; y >= 0; --y) {
        QByteArray row(mask_row, '\0');
        const auto* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < width; ++x) {
            if (qAlpha(line[x]) == 0) {
                row[x / 8] = static_cast<char>(static_cast<quint8>(row[x / 8]) | (0x80 >> (x % 8)));
            }
        }
        bytes.append(row);
    }
    return bytes;
}

QByteArray Png(const QImage& image)
{
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly) ||
        !image.convertToFormat(QImage::Format_ARGB32).save(&buffer, "PNG")) {
        return {};
    }
    return bytes;
}

// A 32-bit bitmap of an .ico, as Bitmap() writes it; null when it is not one.
QImage ReadBitmap(const QByteArray& data)
{
    if (data.size() < kBitmapHeaderSize || Dword(data, 0) != kBitmapHeaderSize ||
        Word(data, 14) != 32 || Dword(data, 16) != 0) {
        return {};
    }
    const auto width = static_cast<qint32>(Dword(data, 4));
    const auto doubled = static_cast<qint32>(Dword(data, 8));
    if (width <= 0 || width > kLargest || doubled <= 0 || doubled % 2 != 0 ||
        doubled / 2 > kLargest) {
        return {};
    }
    const int height = doubled / 2;
    if (data.size() < kBitmapHeaderSize + qsizetype{width} * height * 4) {
        return {};
    }
    QImage image(width, height, QImage::Format_ARGB32);
    const char* source = data.constData() + kBitmapHeaderSize;
    for (int y = height - 1; y >= 0; --y) {
        auto* line = reinterpret_cast<QRgb*>(image.scanLine(y));
        for (int x = 0; x < width; ++x, source += 4) {
            line[x] = qRgba(static_cast<quint8>(source[2]), static_cast<quint8>(source[1]),
                            static_cast<quint8>(source[0]), static_cast<quint8>(source[3]));
        }
    }
    return image;
}

}  // namespace

QImage RenderIcon(const QByteArray& svg, int side)
{
    QSvgRenderer renderer(svg);
    if (!renderer.isValid() || side <= 0) {
        return {};
    }
    // As ui/Icons.cpp draws the icons of the program.
    QImage image(side, side, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    renderer.render(&painter, QRectF(0, 0, side, side));
    painter.end();
    return image.convertToFormat(QImage::Format_ARGB32);
}

QByteArray MakeIco(const QList<QImage>& images)
{
    if (images.isEmpty()) {
        return {};
    }
    QList<QByteArray> data;
    for (const QImage& image : images) {
        if (image.width() != image.height() || image.width() < 1 || image.width() > kLargest) {
            return {};
        }
        data.append(image.width() == kPngSide ? Png(image) : Bitmap(image));
        if (data.last().isEmpty()) {
            return {};
        }
    }
    QByteArray ico;
    PutWord(ico, 0);  // reserved
    PutWord(ico, 1);  // an icon
    PutWord(ico, static_cast<quint32>(images.size()));
    auto offset = static_cast<quint32>(kDirectorySize + kEntrySize * images.size());
    for (qsizetype i = 0; i < images.size(); ++i) {
        const int side = images[i].width();
        ico.append(static_cast<char>(side % 256));  // 256 is written as 0
        ico.append(static_cast<char>(side % 256));
        ico.append('\0');  // no palette
        ico.append('\0');  // reserved
        PutWord(ico, 1);   // planes
        PutWord(ico, 32);  // bits per pixel
        PutDword(ico, static_cast<quint32>(data[i].size()));
        PutDword(ico, offset);
        offset += static_cast<quint32>(data[i].size());
    }
    for (const QByteArray& bytes : data) {
        ico.append(bytes);
    }
    return ico;
}

QList<QImage> ReadIco(const QByteArray& ico)
{
    if (ico.size() < kDirectorySize || Word(ico, 0) != 0 || Word(ico, 2) != 1) {
        return {};
    }
    const int count = Word(ico, 4);
    if (ico.size() < kDirectorySize + qsizetype{kEntrySize} * count) {
        return {};
    }
    QList<QImage> images;
    for (int i = 0; i < count; ++i) {
        const qsizetype entry = kDirectorySize + qsizetype{kEntrySize} * i;
        const quint32 bytes = Dword(ico, entry + 8);
        const quint32 offset = Dword(ico, entry + 12);
        if (qsizetype{offset} + bytes > ico.size()) {
            return {};
        }
        const QByteArray data = ico.mid(offset, bytes);
        QImage image =
            data.startsWith(kPngSignature) ? QImage::fromData(data, "PNG") : ReadBitmap(data);
        if (image.isNull()) {
            return {};
        }
        images.append(image.convertToFormat(QImage::Format_ARGB32));
    }
    return images;
}

}  // namespace tsuzuku
