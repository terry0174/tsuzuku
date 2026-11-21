#include "image/decoders/FileStructure.h"

#include <QSet>

#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace tsuzuku {

namespace {

// The caller checks that the bytes are in the data.
qint64 Byte(QByteArrayView data, qint64 at)
{
    return static_cast<uint8_t>(data[at]);
}

qint64 Read16(QByteArrayView data, qint64 at, bool little_endian)
{
    return little_endian ? Byte(data, at) | (Byte(data, at + 1) << 8)
                         : (Byte(data, at) << 8) | Byte(data, at + 1);
}

qint64 Read32(QByteArrayView data, qint64 at, bool little_endian)
{
    const qint64 low = Read16(data, little_endian ? at : at + 2, little_endian);
    const qint64 high = Read16(data, little_endian ? at + 2 : at, little_endian);
    return low | (high << 16);
}

}  // namespace

GifStructure ScanGif(QByteArrayView data)
{
    GifStructure gif;
    const auto table_size = [](qint64 flags) {
        return (flags & 0x80) != 0 ? 3 * (qint64(2) << (flags & 7)) : 0;
    };
    if (data.size() < 13) {  // header and logical screen descriptor
        gif.truncated = true;
        return gif;
    }
    qint64 at = 13 + table_size(Byte(data, 10));  // then the global colour table
    // Sub-blocks up to the empty one; false if the data ends first.
    const auto skip_sub_blocks = [&data, &at] {
        while (at < data.size()) {
            const qint64 length = Byte(data, at);
            at += 1 + length;
            if (length == 0) {
                return true;
            }
        }
        return false;
    };
    // The loop count of an application extension: "NETSCAPE2.0" (or the same
    // as "ANIMEXTS1.0"), then a sub-block of 3 bytes: 1 and the count.
    const auto read_loops = [&data, &gif](qint64 extension) {
        static constexpr char kNetscape[] = "NETSCAPE2.0";
        static constexpr char kAnimexts[] = "ANIMEXTS1.0";
        if (extension + 2 + 12 + 4 > data.size() || Byte(data, extension + 2) != 11) {
            return;
        }
        const QByteArrayView name = data.sliced(extension + 3, 11);
        const qint64 block = extension + 14;
        if ((name == QByteArrayView(kNetscape, 11) || name == QByteArrayView(kAnimexts, 11)) &&
            Byte(data, block) == 3 && Byte(data, block + 1) == 1) {
            gif.loops = static_cast<int>(Read16(data, block + 2, true));
        }
    };
    int delay = 0;  // of the graphic control extension before the next image
    while (at < data.size()) {
        switch (Byte(data, at)) {
            case 0x3B:  // trailer
                return gif;
            case 0x21:  // extension: label, sub-blocks
                if (at + 1 < data.size() && Byte(data, at + 1) == 0xFF) {
                    read_loops(at);
                } else if (at + 6 <= data.size() && Byte(data, at + 1) == 0xF9 &&
                           Byte(data, at + 2) == 4) {
                    // Graphic control: size 4, flags, the delay in 1/100 seconds.
                    delay = static_cast<int>(Read16(data, at + 4, true)) * 10;
                }
                at += 2;
                if (!skip_sub_blocks()) {
                    gif.truncated = true;
                    return gif;
                }
                break;
            case 0x2C:  // image: descriptor, local colour table, LZW code size, sub-blocks
                ++gif.frames;
                if (at + 10 > data.size()) {
                    gif.truncated = true;
                    return gif;
                }
                at += 10 + table_size(Byte(data, at + 9)) + 1;
                if (!skip_sub_blocks()) {
                    gif.truncated = true;
                    return gif;
                }
                ++gif.whole_frames;
                gif.delays.append(delay);
                delay = 0;  // each frame has its own
                break;
            default:
                return gif;
        }
    }
    gif.truncated = at > data.size();  // the global colour table did not fit
    return gif;
}

std::optional<qint64> BmpPixelsEnd(QByteArrayView data)
{
    if (data.size() < 26 || data[0] != 'B' || data[1] != 'M') {
        return std::nullopt;
    }
    const qint64 offset = Read32(data, 10, true);
    const qint64 header_size = Read32(data, 14, true);
    qint64 width = 0;
    qint64 height = 0;
    qint64 bits = 0;
    if (header_size == 12) {  // BITMAPCOREHEADER
        width = Read16(data, 18, true);
        height = Read16(data, 20, true);
        bits = Read16(data, 24, true);
    } else if (header_size >= 40 && data.size() >= 34) {  // BITMAPINFOHEADER and later
        const qint64 compression = Read32(data, 30, true);
        if (compression != 0 && compression != 3 && compression != 6) {
            return std::nullopt;  // RLE, JPEG or PNG: the size is not known
        }
        width = static_cast<int32_t>(Read32(data, 18, true));
        height = static_cast<int32_t>(Read32(data, 22, true));  // negative: top-down
        bits = Read16(data, 28, true);
    } else {
        return std::nullopt;
    }
    // Qt reads no more than 16384 x 16384; the limits keep the product in range.
    if (width <= 0 || width > (1 << 24) || std::abs(height) > (1 << 24) || bits <= 0 || bits > 64) {
        return std::nullopt;
    }
    return offset + (width * bits + 31) / 32 * 4 * std::abs(height);
}

int CountTiffPages(QByteArrayView data)
{
    if (data.size() < 8 || (data[0] != 'I' && data[0] != 'M') || data[1] != data[0]) {
        return 1;
    }
    const bool little_endian = data[0] == 'I';
    if (Read16(data, 2, little_endian) != 42) {
        return 1;  // BigTIFF (43) has 8-byte offsets
    }
    constexpr int kMaxPages = 100'000;
    QSet<qint64> followed;
    qint64 offset = Read32(data, 4, little_endian);
    while (offset >= 8 && offset + 2 <= data.size() && !followed.contains(offset) &&
           followed.size() < kMaxPages) {
        followed.insert(offset);
        const qint64 next_at = offset + 2 + 12 * Read16(data, offset, little_endian);
        if (next_at + 4 > data.size()) {
            break;
        }
        offset = Read32(data, next_at, little_endian);
    }
    return std::max(static_cast<int>(followed.size()), 1);
}

}  // namespace tsuzuku
