#pragma once

#include <QByteArray>
#include <QByteArrayView>
#include <QDate>
#include <QDateTime>
#include <QList>
#include <QString>
#include <QTime>
#include <QtGlobal>

#include <array>
#include <optional>

namespace tsuzuku::test {

// Writes ZIP archives in memory for the tests, byte by byte, so that they can
// hold what other tools would not write: names in any encoding with or
// without the UTF-8 flag, compression methods no reader supports, the
// encryption flag (traditional or WinZip's AES) on data that is not
// encrypted, wrong checksums and sizes. No ZIP64, no data descriptors.

// Every member has a default, so that designated initializers can leave any
// of them out: GCC and Clang warn about members without one
// (-Wmissing-field-initializers).
struct ZipEntry {
    QByteArray name{};  // as stored; a name ending with '/' is a folder
    QByteArray data{};  // the content, before compression
    // 0: stored; 8: deflated. Other methods store the data as it is, under
    // that method's number.
    quint16 method = 0;
    bool utf8 = false;  // general purpose bit 11: the name is UTF-8
    // General purpose bit 0. The data is not really encrypted: it only gets
    // the 12 bytes of the encryption header in front, which readers expect.
    bool encrypted = false;
    // With encrypted: WinZip's AES of this strength (1: 128 bits, 2: 192,
    // 3: 256) instead: method 99, the method in its extra field (AE-2: no
    // CRC), the salt, the password check and the authentication code around
    // the data. Not really encrypted either.
    int aes = 0;
    std::optional<quint32> crc{};   // instead of the data's CRC-32
    std::optional<quint32> size{};  // instead of the data's size (uncompressed)
    // When not empty, an Info-ZIP Unicode Path extra field with this name.
    QString unicode_path{};
    QDateTime modified = QDateTime(QDate(2024, 5, 6), QTime(7, 8, 10));
};

// The CRC-32 of ZIP (and zlib).
inline quint32 Crc32(QByteArrayView data)
{
    static const std::array<quint32, 256> table = [] {
        std::array<quint32, 256> result{};
        for (quint32 i = 0; i < 256; ++i) {
            quint32 c = i;
            for (int k = 0; k < 8; ++k) {
                c = (c & 1) != 0 ? 0xEDB88320U ^ (c >> 1) : c >> 1;
            }
            result[i] = c;
        }
        return result;
    }();
    quint32 crc = 0xFFFFFFFFU;
    for (const char byte : data) {
        crc = table[(crc ^ static_cast<uchar>(byte)) & 0xFF] ^ (crc >> 8);
    }
    return crc ^ 0xFFFFFFFFU;
}

// Raw deflate (ZIP's method 8): qCompress() gives the size, then a zlib
// stream, which is a 2-byte header, the deflate data and a 4-byte checksum.
inline QByteArray Deflate(const QByteArray& data)
{
    if (data.isEmpty()) {
        return QByteArray("\x03\x00", 2);  // an empty final block
    }
    const QByteArray zlib = qCompress(data, 9);
    return zlib.mid(6, zlib.size() - 6 - 4);
}

namespace zip_writer_detail {

inline void Put16(QByteArray& out, quint32 value)
{
    out += static_cast<char>(value & 0xFF);
    out += static_cast<char>((value >> 8) & 0xFF);
}

inline void Put32(QByteArray& out, quint32 value)
{
    Put16(out, value & 0xFFFF);
    Put16(out, value >> 16);
}

inline quint32 DosTime(const QDateTime& time)
{
    const QTime t = time.time();
    return (quint32(t.hour()) << 11) | (quint32(t.minute()) << 5) | quint32(t.second() / 2);
}

inline quint32 DosDate(const QDateTime& time)
{
    const QDate d = time.date();
    return (quint32(d.year() - 1980) << 9) | (quint32(d.month()) << 5) | quint32(d.day());
}

inline QByteArray ExtraOf(const ZipEntry& entry)
{
    QByteArray extra;
    if (entry.encrypted && entry.aes > 0) {
        Put16(extra, 0x9901);
        Put16(extra, 7);
        Put16(extra, 2);  // AE-2
        extra += "AE";
        extra += static_cast<char>(entry.aes);
        Put16(extra, entry.method);
    }
    if (!entry.unicode_path.isEmpty()) {
        const QByteArray path = entry.unicode_path.toUtf8();
        Put16(extra, 0x7075);
        Put16(extra, static_cast<quint32>(1 + 4 + path.size()));
        extra += char(1);  // version
        Put32(extra, Crc32(entry.name));
        extra += path;
    }
    return extra;
}

}  // namespace zip_writer_detail

// The archive with entries, in this order, and an archive comment.
inline QByteArray WriteZip(const QList<ZipEntry>& entries, const QByteArray& comment = {})
{
    using namespace zip_writer_detail;
    QByteArray out;
    QByteArray directory;
    for (const ZipEntry& entry : entries) {
        const bool aes = entry.encrypted && entry.aes > 0;
        QByteArray stored = entry.method == 8 ? Deflate(entry.data) : entry.data;
        if (aes) {
            stored = QByteArray(4 + 4 * entry.aes + 2, '\0') + stored + QByteArray(10, '\0');
        } else if (entry.encrypted) {
            stored.prepend(QByteArray(12, '\0'));  // the traditional encryption header
        }
        const quint32 method = aes ? 99U : entry.method;
        const quint32 crc = entry.crc.value_or(aes ? 0U : Crc32(entry.data));
        const quint32 size = entry.size.value_or(static_cast<quint32>(entry.data.size()));
        const quint32 flags = (entry.encrypted ? 0x0001U : 0U) | (entry.utf8 ? 0x0800U : 0U);
        const QByteArray extra = ExtraOf(entry);
        const auto offset = static_cast<quint32>(out.size());

        // The local file header and the data.
        Put32(out, 0x04034B50);
        Put16(out, aes ? 51 : 20);  // version needed: 5.1 for AES, else 2.0
        Put16(out, flags);
        Put16(out, method);
        Put16(out, DosTime(entry.modified));
        Put16(out, DosDate(entry.modified));
        Put32(out, crc);
        Put32(out, static_cast<quint32>(stored.size()));
        Put32(out, size);
        Put16(out, static_cast<quint32>(entry.name.size()));
        Put16(out, static_cast<quint32>(extra.size()));
        out += entry.name;
        out += extra;
        out += stored;

        // The central directory header.
        const bool folder = entry.name.endsWith('/');
        Put32(directory, 0x02014B50);
        Put16(directory, 20);  // made by: MS-DOS, 2.0
        Put16(directory, aes ? 51 : 20);
        Put16(directory, flags);
        Put16(directory, method);
        Put16(directory, DosTime(entry.modified));
        Put16(directory, DosDate(entry.modified));
        Put32(directory, crc);
        Put32(directory, static_cast<quint32>(stored.size()));
        Put32(directory, size);
        Put16(directory, static_cast<quint32>(entry.name.size()));
        Put16(directory, static_cast<quint32>(extra.size()));
        Put16(directory, 0);                     // comment
        Put16(directory, 0);                     // disk
        Put16(directory, 0);                     // internal attributes
        Put32(directory, folder ? 0x10 : 0x20);  // MS-DOS: directory, or archive
        Put32(directory, offset);
        directory += entry.name;
        directory += extra;
    }

    // The end of central directory record.
    const auto directory_offset = static_cast<quint32>(out.size());
    out += directory;
    Put32(out, 0x06054B50);
    Put16(out, 0);
    Put16(out, 0);
    Put16(out, static_cast<quint32>(entries.size()));
    Put16(out, static_cast<quint32>(entries.size()));
    Put32(out, static_cast<quint32>(directory.size()));
    Put32(out, directory_offset);
    Put16(out, static_cast<quint32>(comment.size()));
    out += comment;
    return out;
}

}  // namespace tsuzuku::test
