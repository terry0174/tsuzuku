#pragma once

#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// Folders on the file system. Hidden and system files (Thumbs.db, desktop.ini,
// .DS_Store) are skipped, as file managers do by default. Stateless, so it is
// thread-safe.
class FileSystemBackend : public IVfsBackend {
public:
    VfsListing List(const VfsPath& container) override;
    VfsListing ListNames(const VfsPath& container, const StopRequested& stop) override;
    VfsData Read(const VfsPath& path, qint64 max_size) override;
    VfsData ReadHead(const VfsPath& path, qint64 size) override;
    // Windows: the file's attributes say that only the cloud has its data
    // (FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS, or the older OFFLINE). Elsewhere
    // there is no common mark: false.
    bool IsOnlyInTheCloud(const VfsPath& path) override;
};

}  // namespace tsuzuku
