#pragma once

#include <atomic>

#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// Folders on the file system. Hidden and system files (Thumbs.db, desktop.ini,
// .DS_Store) are skipped, as file managers do by default. Stateless, so it is
// thread-safe.
class FileSystemBackend : public IVfsBackend {
public:
    // Lists the hidden items too, marked VfsNode::hidden (viewer.
    // show_hidden_items; docs/milestones/M29-search-covers-sort.md, 設計重點
    // 6), but not the system's (hidden ones with the system attribute on
    // Windows). macOS's .DS_Store and ._ files are never listed. Any thread:
    // the listings started from then on.
    void SetShowHidden(bool show) { show_hidden_ = show; }
    bool GetShowHidden() const { return show_hidden_; }

    VfsListing List(const VfsPath& container) override;
    VfsListing ListNames(const VfsPath& container, const StopRequested& stop) override;
    VfsData Read(const VfsPath& path, qint64 max_size) override;
    VfsData ReadHead(const VfsPath& path, qint64 size) override;
    // Windows: the file's attributes say that only the cloud has its data
    // (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS, or the older OFFLINE). Elsewhere
    // there is no common mark: false.
    bool IsOnlyInTheCloud(const VfsPath& path) override;
    std::optional<VfsNode> HiddenItem(const VfsPath& path) override;

private:
    std::atomic<bool> show_hidden_{false};
};

}  // namespace tsuzuku
