#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

#include <optional>

#include "vfs/VfsError.h"

class QFile;

namespace tsuzuku {

// Reading archives so that others can still rename, move and delete them
// meanwhile (docs/project_plan.md, ZipReader): on Windows the files are
// opened with FILE_SHARE_DELETE, which QFile does not ask for; other systems
// let open files be renamed and deleted anyway. The other files too: pages,
// thumbnails, a copy's source (docs/milestones/M29-search-covers-sort.md,
// 設計重點 7).

#ifdef Q_OS_WIN
// The file at path opened that way for reading, with the prefix for long
// paths: its HANDLE, which the caller closes. Nothing, with the reason in
// *error (NotFound, AccessDenied or Other), when it cannot be opened.
std::optional<void*> OpenSharedFile(const QString& path, VfsError* error);
#endif

// The first max_size bytes of the file at path (all of a shorter one), read
// that way. Nothing, with the reason in *error, when it cannot be read.
std::optional<QByteArray> ReadFileStart(const QString& path, qint64 max_size, VfsError* error);

// file, not open, opened that way for reading the file at path; it closes
// the file as usual. False, with the reason in *error (NotFound,
// AccessDenied or Other), when it cannot be opened.
bool OpenSharedForReading(QFile& file, const QString& path, VfsError* error);

}  // namespace tsuzuku
