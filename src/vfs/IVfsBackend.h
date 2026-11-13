#pragma once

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

// Lists and (from M4) reads one kind of container: folders on the file system,
// or archives (docs/project_plan.md, 後端與 Vfs). Backends keep no navigation
// state; ContentNavigator does.
class IVfsBackend {
public:
    virtual ~IVfsBackend() = default;

    // Lists the items in container. It can take long (network drives), so call
    // it from a background thread; implementations are thread-safe.
    virtual VfsListing List(const VfsPath& container) = 0;
};

}  // namespace tsuzuku
