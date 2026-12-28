#pragma once

#include <QByteArray>
#include <QList>

#include <functional>
#include <optional>

#include "vfs/VfsError.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// The items of a folder or archive, unsorted, or why they could not be listed.
struct VfsListing {
    QList<VfsNode> nodes;
    std::optional<VfsError> error;  // set when listing failed; nodes is then empty
    // The items left out because their names are not UTF-8 (on Linux, which
    // takes any bytes; FileSystemBackend::List() only)
    int names_not_utf8 = 0;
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

    // Asked between the items of a listing: true when it is no longer wanted
    // (the job it is for was cancelled).
    using StopRequested = std::function<bool()>;

    // Lists the names and kinds of the items in container, without their sizes
    // and dates (size 0, modified not set): what finding a cover needs, and far
    // quicker where each item's size and date are asked for one at a time
    // (Linux, on a network drive or WSL's /mnt/c: docs/milestones/
    // M21-post-1.0-fixes.md). Once stop returns true, it ends early with what
    // it has: the caller asks stop again before using it. By default the whole
    // listing, as List().
    virtual VfsListing ListNames(const VfsPath& container, const StopRequested& stop)
    {
        static_cast<void>(stop);
        return List(container);
    }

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

    // Whether the file at path is only in the cloud, a placeholder of a cloud
    // service (OneDrive's Files On-Demand and the like, docs/milestones/
    // M25-fixes-and-release.md): reading any of it downloads all of it first.
    // Asks for the file's attributes only, which downloads nothing. False for
    // what cannot be told, and by default. Thread-safe; a network drive may
    // take a while to answer, so call it from a background thread.
    virtual bool IsOnlyInTheCloud(const VfsPath& path)
    {
        static_cast<void>(path);
        return false;
    }

    // The item at path when it is hidden and its folder does not list it
    // (the hidden items not shown): its node, marked hidden, for the one
    // opened by its path to be listed all the same (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 6). Nothing otherwise, and by
    // default. Thread-safe; call it from a background thread.
    virtual std::optional<VfsNode> HiddenItem(const VfsPath& path)
    {
        static_cast<void>(path);
        return std::nullopt;
    }
};

}  // namespace tsuzuku
