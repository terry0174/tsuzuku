#pragma once

#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// Folders on the file system. Hidden and system files (Thumbs.db, desktop.ini,
// .DS_Store) are skipped, as file managers do by default. Stateless, so it is
// thread-safe.
class FileSystemBackend : public IVfsBackend {
public:
    VfsListing List(const VfsPath& container) override;
};

}  // namespace tsuzuku
