#pragma once

#include <QString>

#include "vfs/VfsPath.h"

namespace tsuzuku {

// Why a folder or archive could not be listed, or a file read. The user sees a
// message chosen from the kind (in the UI's language) plus the system's detail.
// VfsError::Kind::Unsupported's detail for a folder whose name Windows changes
// (WindowsChangesPath(), docs/milestones/M31-bug-fixes.md): rename it to open it.
inline const QString kNameChangedByWindowsDetail = QStringLiteral("name changed by Windows");

struct VfsError {
    enum class Kind {
        NotFound,           // the path does not exist
        AccessDenied,       // no permission to read it
        NotAFolder,         // a file where a folder was expected
        NotAFile,           // a folder where a file was expected
        TooLarge,           // larger than the reader accepts, or needing too much memory
        OutOfMemory,        // memory ran out reading it: an archive's decompressor could
                            // not be allocated (docs/milestones/M18.5-memory.md)
        Unsupported,        // an archive this version cannot read: detail, its format
                            // (or kRar4SolidDetail: a solid RAR 4)
        Corrupt,            // a damaged archive, or no archive at all
        DataCorrupt,        // damaged data of an entry in an archive (checksum, decompression)
        Encrypted,          // encrypted: no passwords (M17). detail starts with the
                            // format: "ZIP (AES-256)", "RAR", "7z"
        UnsupportedMethod,  // an entry compressed with a method this version cannot read
        Busy,               // an archive held off for a file operation that changes it
                            // (ArchiveBackend::HoldOff()): for a moment, not an error
        Other,              // any other system error: see detail
    };

    Kind kind = Kind::Other;
    VfsPath path;
    QString detail;  // the system's or the library's message, if any

    // One line in English for the log, for example
    // "Access denied: D:\漫畫\私人 (Access is denied.)".
    QString ToLogString() const;

    // The kind's name in that line, e.g. "Access denied" (also used by the
    // decode check tool).
    static QString KindName(Kind kind);
};

}  // namespace tsuzuku
