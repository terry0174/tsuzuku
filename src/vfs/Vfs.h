#pragma once

#include <QString>

#include <atomic>
#include <optional>

#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// The way into the virtual file system (docs/project_plan.md, 後端與 Vfs): lists
// folders in display order and works out where navigation leads. It keeps no
// state, so it can be used from any thread, as the backends can.
//
// Paths inside archives, and archives themselves (by their extension), go to
// the archive backend; everything else to the file system's. Without an
// archive backend, archives cannot be listed or read (Unsupported).
class Vfs {
public:
    // The backends must outlive this object.
    explicit Vfs(IVfsBackend& file_system);
    Vfs(IVfsBackend& file_system, IVfsBackend& archives);

    // The items of container: folders and archives first, then the other files,
    // each group in sort order. It can take long on slow drives: call it from a
    // background thread.
    VfsListing List(const VfsPath& container, const SortOptions& sort = {});

    // The content of the file at path, unless it has more than max_size bytes.
    // Call it from a background thread.
    VfsData Read(const VfsPath& path, qint64 max_size);

    // A location from a path given by the user (command line, drag and drop,
    // a file:// URL), made absolute and clean; nothing for a blank text. A
    // path that does not exist on the file system may be inside an archive,
    // e.g. D:/漫畫/第01卷.zip/001.jpg: the first file along it with an
    // archive's extension is the archive.
    std::optional<VfsPath> Parse(const QString& text) const;

    // One level up: see VfsPath::GetParent().
    std::optional<VfsPath> Parent(const VfsPath& location) const;

    // The next or previous folder or archive beside location (for example the
    // next volume), in the order of List(). Nothing at either end, or when the
    // parent cannot be listed.
    std::optional<VfsPath> NextSibling(const VfsPath& location, const SortOptions& sort = {});
    std::optional<VfsPath> PreviousSibling(const VfsPath& location, const SortOptions& sort = {});

    // The nearest folder or archive after (step 1) or before (step -1)
    // location that has images (not only in its subfolders), in the order of
    // List(): the next volume to read in the preview mode
    // (docs/milestones/M7-preview-mode.md, 翻頁與前往下一個資料夾). Those without
    // images, and those that cannot be listed, are passed. Nothing when there
    // is none, or when the parent cannot be listed. Lists the parent and what
    // it looks into. Gives up (nothing) once *cancelled is true, before the
    // next folder it would list.
    std::optional<VfsPath> NearestFolderWithImages(const VfsPath& location, int step,
                                                   const SortOptions& sort = {},
                                                   const std::atomic<bool>* cancelled = nullptr);

    // The cover of a folder or archive (docs/project_plan.md, 縮圖模式): its
    // first image in natural order of the names, whatever the sort order;
    // when it has no images, the cover of its first subfolder or archive
    // (both in one order), at most kCoverDepth levels down, an archive being
    // a level. Nothing when there is none, or a folder on the way cannot be
    // listed; *error (when given) says why when folder itself cannot be. Only
    // images by their extension. Call it from a background thread.
    static constexpr int kCoverDepth = 2;
    std::optional<VfsPath> FindCover(const VfsPath& folder,
                                     std::optional<VfsError>* error = nullptr);

private:
    // The backend's listing of container, unsorted.
    VfsListing ListUnsorted(const VfsPath& container);
    std::optional<VfsPath> Sibling(const VfsPath& location, const SortOptions& sort, int step);

    IVfsBackend& file_system_;
    IVfsBackend* archives_ = nullptr;
};

}  // namespace tsuzuku
