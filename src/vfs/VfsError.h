#pragma once

#include <QString>

#include "vfs/VfsPath.h"

namespace tsuzuku {

// Why a folder or archive could not be listed, or a file read. The user sees a
// message chosen from the kind (in the UI's language) plus the system's detail.
struct VfsError {
    enum class Kind {
        NotFound,      // the path does not exist
        AccessDenied,  // no permission to read it
        NotAFolder,    // a file where a folder was expected
        NotAFile,      // a folder where a file was expected
        TooLarge,      // a file larger than the reader accepts
        Unsupported,   // for example an archive, before archives are supported
        Other,         // any other system error: see detail
    };

    Kind kind = Kind::Other;
    VfsPath path;
    QString detail;  // the system's message, if any

    // One line in English for the log, for example
    // "Access denied: D:\漫畫\私人 (Access is denied.)".
    QString ToLogString() const;
};

}  // namespace tsuzuku
