#pragma once

#include <QByteArray>
#include <QString>
#include <QtGlobal>

#include <optional>

#include "vfs/VfsError.h"

namespace tsuzuku {

// Reading archives so that others can still rename, move and delete them
// meanwhile (docs/project_plan.md, ZipReader): on Windows the files are
// opened with FILE_SHARE_DELETE, which QFile does not ask for; other systems
// let open files be renamed and deleted anyway.

#ifdef Q_OS_WIN
// The file at path opened that way for reading, with the prefix for long
// paths: its HANDLE, which the caller closes. Nothing, with the reason in
// *error (NotFound, AccessDenied or Other), when it cannot be opened.
std::optional<void*> OpenSharedFile(const QString& path, VfsError* error);
#endif

// The first max_size bytes of the file at path (all of a shorter one), read
// that way. Nothing, with the reason in *error, when it cannot be read.
std::optional<QByteArray> ReadFileStart(const QString& path, qint64 max_size, VfsError* error);

}  // namespace tsuzuku
