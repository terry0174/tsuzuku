#pragma once

#include <QByteArrayView>
#include <QFileInfo>
#include <QString>

#include <memory>
#include <optional>

#include "archive/ArchiveReader.h"

namespace tsuzuku {

// Archive formats, from the first bytes of the file.
enum class ArchiveFormat { Unknown, Zip, Rar, SevenZip, Tar };

// The format of an archive from its first kArchiveHeaderSize bytes (or all of
// them, when it is shorter), whatever its extension: a .cbz is often a RAR.
// A file compressed with gzip, bzip2, xz, lzma or Zstandard is taken for a
// compressed TAR (only the files named as archives are opened as archives).
inline constexpr qsizetype kArchiveHeaderSize = 512;
ArchiveFormat SniffArchiveFormat(QByteArrayView header);

// "ZIP", "RAR", "7z" or "TAR"; empty for Unknown.
QString ArchiveFormatName(ArchiveFormat format);

// What the main header of a RAR archive says (docs/milestones/M17-rar-7z.md):
// RAR 1.5 to 4 or RAR 5, solid or not, and whether its headers (the names)
// are encrypted. Nothing for a header that is not RAR's, or too short.
struct RarHeaderInfo {
    int version = 0;  // 4 (RAR 1.5 to 4) or 5
    bool solid = false;
    bool headers_encrypted = false;
};
std::optional<RarHeaderInfo> SniffRarHeader(QByteArrayView header);

// The detail of VfsError::Kind::Unsupported for a solid RAR 4 archive:
// libarchive cannot read them (docs/milestones/M17-rar-7z.md, 待確認問題 8).
inline const QString kRar4SolidDetail = QStringLiteral("RAR 4 solid");

// Opens archives with the reader for their format (docs/project_plan.md,
// 壓縮檔讀取器): ZIP with libzip, RAR, 7z and TAR with libarchive (M17). A
// solid RAR 4 archive is unsupported (kRar4SolidDetail).
class ArchiveFactory {
public:
    // The archive file; nothing, with the reason in *error, when it cannot
    // be read. A file of no known format is tried as ZIP: libzip finds the
    // archive behind other data (self-extracting archives). A QFileInfo the
    // caller has looked at already (ArchiveBackend) is not looked up on the
    // disk again; the header is read as the readers read (SharedFile), so
    // that the file can still be renamed and deleted meanwhile. turn: taken
    // while it is decompressed to be listed.
    static std::unique_ptr<ArchiveReader> Open(const QString& path, const ArchiveOptions& options,
                                               VfsError* error);
    static std::unique_ptr<ArchiveReader> Open(const QFileInfo& file, const ArchiveOptions& options,
                                               VfsError* error, const ListingTurn& turn = {});
};

}  // namespace tsuzuku
