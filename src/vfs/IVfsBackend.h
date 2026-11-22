#pragma once

#include <QByteArray>
#include <QList>

#include <optional>

#include "vfs/VfsError.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// The items of a folder or archive, unsorted, or why they could not be listed.
struct VfsListing {
    QList<VfsNode> nodes;
    std::optional<VfsError> error;  // set when listing failed; nodes is then empty
};

// The content of a file, or why it could not be read.
struct VfsData {
    QByteArray bytes;
    std::optional<VfsError> error;  // set when reading failed; bytes is then empty
};

// Lists and reads one kind of container: folders on the file system,
// or archives (docs/project_plan.md, 後端與 Vfs). Backends keep no navigation
// state; ContentNavigator does.
class IVfsBackend {
public:
    virtual ~IVfsBackend() = default;

    // Lists the items in container. It can take long (network drives), so call
    // it from a background thread; implementations are thread-safe.
    virtual VfsListing List(const VfsPath& container) = 0;

    // Reads the whole file at path, unless it has more than max_size bytes
    // (VfsError::Kind::TooLarge, without reading it). Thread-safe; call it
    // from a background thread.
    virtual VfsData Read(const VfsPath& path, qint64 max_size) = 0;

    // Reads the first size bytes of the file at path, or all of it when it
    // is shorter: fewer bytes than size mean the whole file. An entry of an
    // archive is decompressed only that far (its checksum is not checked).
    // For the headers of images (docs/milestones/M13-double-page.md, 讀取頁面
    // 的尺寸). Thread-safe; call it from a background thread.
    virtual VfsData ReadHead(const VfsPath& path, qint64 size) = 0;
};

}  // namespace tsuzuku
