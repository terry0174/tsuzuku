#pragma once

#include <QDateTime>
#include <QString>

#include <optional>

#include "vfs/VfsError.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// Everything about one failed read (docs/project_plan.md, 錯誤處理與診斷):
// which file, in which stage and why. The UI shows a message chosen from the
// reason (in its language) followed by the library's message.
struct LoadError {
    enum class Stage {
        Read,    // reading the file or the archive entry
        Decode,  // identifying and decoding the image
        Scale,   // scaling it for display
    };

    enum class Reason {
        ReadFailed,         // the file could not be read: see read_error
        UnknownFormat,      // the header matches no image format
        UnsupportedFormat,  // a known format this version cannot decode (HEIC)
        TooLarge,           // more pixels than the limit, or a file too big to read
        Corrupt,            // the decoder rejected the data
        OutOfMemory,        // the image could not be allocated
        Other,
    };

    VfsPath path;
    Stage stage = Stage::Decode;
    Reason reason = Reason::Other;
    QString detected_format;             // from the header, e.g. "JPEG"; empty if unknown
    QString decoder;                     // e.g. "libjpeg-turbo 3.2.1"; empty before decoding
    QString message;                     // the library's message, in English
    std::optional<VfsError> read_error;  // Stage::Read: the reason from the VFS
    QDateTime time;                      // when it happened

    // One line in English for the log, for example "Decode failed (corrupt):
    // D:\漫畫\001.jpg [JPEG, libjpeg-turbo 3.2.1] Premature end of JPEG file".
    QString ToLogString() const;

    // The names in that line, e.g. "Decode" and "corrupt" (also used by the
    // decode check tool).
    static QString StageName(Stage stage);
    static QString ReasonName(Reason reason);
};

}  // namespace tsuzuku
