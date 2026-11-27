#include "archive/ArchiveFactory.h"

#include <QFileInfo>

#include "archive/LibarchiveReader.h"
#include "archive/SharedFile.h"
#include "archive/ZipReader.h"

namespace tsuzuku {

namespace {

// Whether header starts an lzma stream (LZMA_Alone, `tar --lzma`), which has
// no magic number: as libarchive tells it (its lzma filter's bid), from its
// properties (at most 224) and its dictionary size, 2^12 to 2^27 bytes, or
// whole MiB from 3 to 63 when XZ Utils lowered it for want of memory
// (properties 0x5D or 0x5E, the size unknown).
bool IsLzmaAlone(QByteArrayView header)
{
    if (header.size() < 13) {
        return false;
    }
    const auto byte = [&header](qsizetype at) {
        return quint8(header[at]);
    };
    const unsigned properties = byte(0);
    if (properties > (4 * 5 + 4) * 9 + 8) {
        return false;
    }
    quint32 dictionary = 0;
    for (qsizetype at = 4; at >= 1; --at) {
        dictionary = (dictionary << 8) | byte(at);
    }
    if (dictionary >= (1U << 12) && dictionary <= (1U << 27) &&
        (dictionary & (dictionary - 1)) == 0) {
        return true;
    }
    quint64 size = 0;
    for (qsizetype at = 12; at >= 5; --at) {
        size = (size << 8) | byte(at);
    }
    return (properties == 0x5D || properties == 0x5E) && size == ~quint64(0) &&
           dictionary >= 0x00300000U && dictionary <= 0x03F00000U && (dictionary & 0xFFFFFU) == 0;
}

}  // namespace

ArchiveFormat SniffArchiveFormat(QByteArrayView header)
{
    // ZIP: a local file header, the end of an empty archive, or the marker of
    // a spanned archive.
    for (const QByteArrayView zip : {QByteArrayView("PK\x03\x04"), QByteArrayView("PK\x05\x06"),
                                     QByteArrayView("PK\x07\x08")}) {
        if (header.startsWith(zip)) {
            return ArchiveFormat::Zip;
        }
    }
    if (header.startsWith("Rar!\x1A\x07")) {  // RAR 1.5 to 4, and RAR 5
        return ArchiveFormat::Rar;
    }
    if (header.startsWith("7z\xBC\xAF\x27\x1C")) {
        return ArchiveFormat::SevenZip;
    }
    // TAR: "ustar" in the first header (POSIX and GNU).
    if (header.size() >= 262 && header.sliced(257, 5) == QByteArrayView("ustar")) {
        return ArchiveFormat::Tar;
    }
    // A compressed TAR: gzip, bzip2, xz, Zstandard.
    for (const QByteArrayView compressed : {QByteArrayView("\x1F\x8B", 2), QByteArrayView("BZh"),
                                            QByteArrayView("\xFD"
                                                           "7zXZ\x00",
                                                           6),
                                            QByteArrayView("\x28\xB5\x2F\xFD", 4)}) {
        if (header.startsWith(compressed)) {
            return ArchiveFormat::Tar;
        }
    }
    // Compressed with lzma, which has no magic number: last (M17's review: it
    // went to libzip, which said it was damaged).
    if (IsLzmaAlone(header)) {
        return ArchiveFormat::Tar;
    }
    return ArchiveFormat::Unknown;
}

std::optional<RarHeaderInfo> SniffRarHeader(QByteArrayView header)
{
    static constexpr QByteArrayView kRar4("Rar!\x1A\x07\x00", 7);
    static constexpr QByteArrayView kRar5("Rar!\x1A\x07\x01\x00", 8);
    const auto byte = [&header](qsizetype at) {
        return quint8(header[at]);
    };
    if (header.startsWith(kRar4)) {
        // The main header after the signature: its CRC (2 bytes), its type
        // 0x73 and its flags (2, little-endian): 0x0008 solid, 0x0080 the
        // headers encrypted (RAR's technical note).
        const qsizetype at = kRar4.size();
        if (header.size() < at + 5 || byte(at + 2) != 0x73) {
            return std::nullopt;
        }
        const unsigned flags = byte(at + 3) | (unsigned(byte(at + 4)) << 8);
        return RarHeaderInfo{4, (flags & 0x0008U) != 0, (flags & 0x0080U) != 0};
    }
    if (header.startsWith(kRar5)) {
        // After the signature, a header: its CRC32, then numbers of 7 bits a
        // byte (the high bit: more follow): its size, its type and its flags.
        // Type 4 encrypts the headers; type 1, the main header, has its
        // extra area and data sizes if its flags say so, then the archive's
        // flags: 0x0004 solid.
        qsizetype at = kRar5.size() + 4;
        const auto number = [&](quint64* value) {
            *value = 0;
            for (int shift = 0; shift < 64 && at < header.size(); shift += 7) {
                const quint8 next = byte(at++);
                *value |= quint64(next & 0x7FU) << shift;
                if ((next & 0x80U) == 0) {
                    return true;
                }
            }
            return false;
        };
        quint64 size = 0;
        quint64 type = 0;
        if (!number(&size) || !number(&type)) {
            return std::nullopt;
        }
        if (type == 4) {
            return RarHeaderInfo{5, false, true};
        }
        quint64 header_flags = 0;
        quint64 skipped = 0;
        quint64 archive_flags = 0;
        if (type != 1 || !number(&header_flags) ||
            ((header_flags & 0x0001U) != 0 && !number(&skipped)) ||
            ((header_flags & 0x0002U) != 0 && !number(&skipped)) || !number(&archive_flags)) {
            return std::nullopt;
        }
        return RarHeaderInfo{5, (archive_flags & 0x0004U) != 0, false};
    }
    return std::nullopt;
}

QString ArchiveFormatName(ArchiveFormat format)
{
    switch (format) {
        case ArchiveFormat::Zip:
            return QStringLiteral("ZIP");
        case ArchiveFormat::Rar:
            return QStringLiteral("RAR");
        case ArchiveFormat::SevenZip:
            return QStringLiteral("7z");
        case ArchiveFormat::Tar:
            return QStringLiteral("TAR");
        case ArchiveFormat::Unknown:
            break;
    }
    return QString();
}

std::unique_ptr<ArchiveReader> ArchiveFactory::Open(const QString& path,
                                                    const ArchiveOptions& options, VfsError* error)
{
    return Open(QFileInfo(path), options, error);
}

std::unique_ptr<ArchiveReader> ArchiveFactory::Open(const QFileInfo& file,
                                                    const ArchiveOptions& options, VfsError* error,
                                                    const ListingTurn& turn)
{
    const QString path = file.filePath();
    *error = VfsError{VfsError::Kind::Other, VfsPath{path, QString()}, QString()};
    if (file.isDir()) {
        error->kind = VfsError::Kind::NotAFile;
        return nullptr;
    }
    const std::optional<QByteArray> header = ReadFileStart(path, kArchiveHeaderSize, error);
    if (!header) {
        return nullptr;  // not found, or no access
    }
    const ArchiveFormat format = SniffArchiveFormat(*header);
    switch (format) {
        case ArchiveFormat::Rar:
            // libarchive reads no solid RAR 4 past its first entry: said
            // before trying (docs/milestones/M17-rar-7z.md, 待確認問題 8).
            // Encrypted names are libarchive's to find, as for 7z.
            if (const std::optional<RarHeaderInfo> rar = SniffRarHeader(*header);
                rar && rar->version == 4 && rar->solid && !rar->headers_encrypted) {
                error->kind = VfsError::Kind::Unsupported;
                error->detail = kRar4SolidDetail;
                return nullptr;
            }
            [[fallthrough]];
        case ArchiveFormat::SevenZip:
        case ArchiveFormat::Tar:
            return LibarchiveReader::Open(file, format, options, error, turn);
        case ArchiveFormat::Zip:
        case ArchiveFormat::Unknown:
            break;
    }
    return ZipReader::Open(file, options, error);
}

}  // namespace tsuzuku
