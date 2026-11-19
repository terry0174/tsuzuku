#pragma once

#include <QString>

#include "vfs/VfsPath.h"

namespace tsuzuku {

// Why a folder or archive could not be listed, or a file read. The user sees a
// message chosen from the kind (in the UI's language) plus the system's detail.
struct VfsError {
    enum class Kind {
        NotFound,           // the path does not exist
        AccessDenied,       // no permission to read it
        NotAFolder,         // a file where a folder was expected
        NotAFile,           // a folder where a file was expected
        TooLarge,           // a file larger than the reader accepts
        Unsupported,        // an archive format this version cannot read (RAR until M17)
        Corrupt,            // a damaged archive, or no archive at all
        DataCorrupt,        // damaged data of an entry in an archive (checksum, decompression)
        Encrypted,          // an encrypted entry: passwords come in M17
        UnsupportedMethod,  // an entry compressed with a method this version cannot read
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
