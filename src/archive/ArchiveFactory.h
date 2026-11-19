#pragma once

#include <QByteArrayView>
#include <QFileInfo>
#include <QString>

#include <memory>

#include "archive/ArchiveReader.h"

namespace tsuzuku {

// Archive formats, from the first bytes of the file.
enum class ArchiveFormat { Unknown, Zip, Rar, SevenZip, Tar };

// The format of an archive from its first kArchiveHeaderSize bytes (or all of
// them, when it is shorter), whatever its extension: a .cbz is often a RAR.
inline constexpr qsizetype kArchiveHeaderSize = 512;
ArchiveFormat SniffArchiveFormat(QByteArrayView header);

// "ZIP", "RAR", "7z" or "TAR"; empty for Unknown.
QString ArchiveFormatName(ArchiveFormat format);

// Opens archives with the reader for their format (docs/project_plan.md,
// 壓縮檔讀取器). ZIP only, until RAR, 7z and TAR (M17): those are reported as
// unsupported, with the format's name in the detail.
class ArchiveFactory {
public:
    // The archive file; nothing, with the reason in *error, when it cannot
    // be read. A file of no known format is tried as ZIP: libzip finds the
    // archive behind other data (self-extracting archives). A QFileInfo the
    // caller has looked at already (ArchiveBackend) is not looked up on the
    // disk again; the header is read as the readers read (SharedFile), so
    // that the file can still be renamed and deleted meanwhile.
    static std::unique_ptr<ArchiveReader> Open(const QString& path, const ArchiveOptions& options,
                                               VfsError* error);
    static std::unique_ptr<ArchiveReader> Open(const QFileInfo& file, const ArchiveOptions& options,
                                               VfsError* error);
};

}  // namespace tsuzuku
