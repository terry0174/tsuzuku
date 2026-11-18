#pragma once

#include <QString>

#include <optional>

#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// The way into the virtual file system (docs/project_plan.md, 後端與 Vfs): lists
// folders in display order and works out where navigation leads. It keeps no
// state, so it can be used from any thread, as the backends can.
class Vfs {
public:
    // file_system: the backend for folders; it must outlive this object.
    // Archives get their own backend in M9.
    explicit Vfs(IVfsBackend& file_system);

    // The items of container: folders and archives first, then the other files,
    // each group in sort order. It can take long on slow drives: call it from a
    // background thread.
    VfsListing List(const VfsPath& container, const SortOptions& sort = {});

    // The content of the file at path, unless it has more than max_size bytes.
    // Only files on the file system for now: inside archives in M9. Call it
    // from a background thread.
    VfsData Read(const VfsPath& path, qint64 max_size);

    // A location from a path given by the user (command line, drag and drop,
    // a file:// URL), made absolute and clean; nothing for a blank text. Only
    // paths on the file system for now: paths inside archives come in M9.
    std::optional<VfsPath> Parse(const QString& text) const;

    // One level up: see VfsPath::GetParent().
    std::optional<VfsPath> Parent(const VfsPath& location) const;

    // The next or previous folder or archive beside location (for example the
    // next volume), in the order of List(). Nothing at either end, or when the
    // parent cannot be listed.
    std::optional<VfsPath> NextSibling(const VfsPath& location, const SortOptions& sort = {});
    std::optional<VfsPath> PreviousSibling(const VfsPath& location, const SortOptions& sort = {});

    // The nearest folder after (step 1) or before (step -1) location that has
    // images, in the order of List(): the next volume to read in the preview
    // mode (docs/milestones/M7-preview-mode.md, 翻頁與前往下一個資料夾).
    // Folders without images are passed, and archives too until they can be
    // read (M9). Nothing when there is none, or when the parent cannot be
    // listed. Lists the parent and the folders it looks into.
    std::optional<VfsPath> NearestFolderWithImages(const VfsPath& location, int step,
                                                   const SortOptions& sort = {});

    // The cover of a folder (docs/project_plan.md, 縮圖模式): its first image
    // in natural order of the names, whatever the sort order; when it has no
    // images, the cover of its first subfolder, at most kCoverDepth levels
    // down. Nothing when there is none, or a folder on the way cannot be
    // listed. Only images by their extension; archives are not looked into
    // yet (M9). Call it from a background thread.
    static constexpr int kCoverDepth = 2;
    std::optional<VfsPath> FindCover(const VfsPath& folder);

private:
    std::optional<VfsPath> Sibling(const VfsPath& location, const SortOptions& sort, int step);

    IVfsBackend& file_system_;
};

}  // namespace tsuzuku
