#pragma once

#include <QString>

#include <exception>
#include <functional>
#include <optional>

#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// Why Vfs::NextSibling() or PreviousSibling() found no folder (docs/milestones/
// M10-progress-diagnostics.md, M9.5-R2).
enum class SiblingFailure {
    AtEnd,            // the last (or first) folder or archive of its parent
    AtRoot,           // a root: nothing is beside it
    ParentNotListed,  // its parent cannot be listed: see SiblingResult::error
    NotInParent,      // its parent does not list it any more (renamed or deleted elsewhere)
};

// The folder or archive found beside a location, or why there is none.
struct SiblingResult {
    std::optional<VfsPath> folder;
    SiblingFailure failure = SiblingFailure::AtEnd;  // when there is no folder
    std::optional<VfsError> error;                   // ParentNotListed: why
    // Among the results of a search browsed, not beside the location
    // (ContentNavigator::OpenResult(); docs/milestones/
    // M29-search-covers-sort.md, M29-02): AtEnd, at their ends.
    bool in_results = false;
};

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
    // The folders and archives of container only (the folder tree's, docs/
    // milestones/M29.5-tree-jump-redo.md, 設計重點 3), as List() would have
    // them; the other files left out before sorting. Call it from a
    // background thread.
    VfsListing ListContainers(const VfsPath& container, const SortOptions& sort = {});
    // list()'s listing of container; when it throws (memory that ran out in
    // an archive's tree, anything else), a listing that failed, logged: let
    // out of a task of a pool, it would end the program (docs/milestones/
    // M22-critical-fixes.md, M31-bug-fixes.md).
    static VfsListing Caught(const VfsPath& container, const std::function<VfsListing()>& list);
    // The error of a listing of path that threw exception (none: not a
    // std::exception), logged: memory that ran out, or anything else.
    static VfsError ThrownError(const VfsPath& path, const std::exception* exception);

    // The content of the file at path, unless it has more than max_size bytes.
    // Call it from a background thread.
    VfsData Read(const VfsPath& path, qint64 max_size);

    // The first size bytes of the file at path, or all of it when it is
    // shorter (IVfsBackend::ReadHead()). Call it from a background thread.
    VfsData ReadHead(const VfsPath& path, qint64 size);

    // Whether reading path would download a file from the cloud first: path
    // is only in the cloud (IVfsBackend::IsOnlyInTheCloud()), or is inside an
    // archive that is. Asks for attributes only. Call it from a background
    // thread.
    bool IsOnlyInTheCloud(const VfsPath& path);

    // A hidden item on the disk its folder does not list
    // (IVfsBackend::HiddenItem()); nothing inside archives. Call it from a
    // background thread.
    std::optional<VfsNode> HiddenItem(const VfsPath& path);

    // A location from a path given by the user (command line, drag and drop,
    // a file:// URL), as given (a name can end with a full-width space: docs/
    // milestones/M31-bug-fixes.md), made absolute and clean; nothing for a
    // blank text. A
    // path that does not exist on the file system may be inside an archive,
    // e.g. D:/漫畫/第01卷.zip/001.jpg: the first file along it with an
    // archive's extension is the archive.
    std::optional<VfsPath> Parse(const QString& text) const;
    // A path typed in the location field (docs/project_plan.md, 位置欄;
    // M14-10), as Parse(), but without the quotes around it (File Explorer's
    // Copy as path) and, not there as typed, without the spaces around it
    // (pasted with them); when relative, from base: the folder shown (inside
    // an archive too); from the current folder while none is. On Windows a
    // drive alone (D:) is its root, as in File Explorer, not its current
    // folder as in a command prompt; \漫畫 is on the drive of base.
    std::optional<VfsPath> ParseTyped(const QString& text, const VfsPath& base) const;

    // One level up: see VfsPath::GetParent().
    std::optional<VfsPath> Parent(const VfsPath& location) const;

    // The next or previous folder or archive beside location (for example the
    // next volume), in the order of List(); or why there is none: at either
    // end, at a root, the parent cannot be listed, or it does not list
    // location any more.
    SiblingResult NextSibling(const VfsPath& location, const SortOptions& sort = {});
    SiblingResult PreviousSibling(const VfsPath& location, const SortOptions& sort = {});

    // The cover of a folder or archive (docs/project_plan.md, 縮圖模式): its
    // image named cover, or else folder (the name before the extension, in
    // any case; docs/milestones/M29-search-covers-sort.md, 設計重點 3), or
    // else its first image; the first in natural order of the names where
    // several are (character by character without numbers_by_value,
    // viewer.sort.natural), whatever the sort order; hidden items not
    // counted, also when listed (viewer.show_hidden_items). When it has no images, the cover
    // of its first subfolder or archive
    // (both in one order), at most kCoverDepth levels down, an archive being
    // a level. Nothing when there is none, or a folder on the way cannot be
    // listed; *error (when given) says why when folder itself cannot be, or
    // that an archive on the way is held off for a file operation (Busy;
    // docs/milestones/M25-fixes-and-release.md), to be looked into again. Only
    // images by their extension. Call it from a background thread.
    // Folders are listed by names and kinds only (IVfsBackend::ListNames()):
    // stop is asked between their items, and once it returns true, the cover
    // is not looked for further: nothing, and no error. An archive on the way
    // down that is only in the cloud is not opened, which would download it
    // (docs/milestones/M25-fixes-and-release.md): nothing, no error, and
    // *only_in_the_cloud (when given) set. folder itself is the caller's to
    // check.
    static constexpr int kCoverDepth = 2;
    std::optional<VfsPath> FindCover(const VfsPath& folder,
                                     std::optional<VfsError>* error = nullptr,
                                     const IVfsBackend::StopRequested& stop = {},
                                     bool* only_in_the_cloud = nullptr,
                                     bool numbers_by_value = true);

    // Whether folder holds images of its own (HasOwnImages()), by the names
    // and kinds of its items (IVfsBackend::ListNames(), which asks stop): the
    // hidden ones as they are listed (viewer.show_hidden_items). False when
    // it cannot be listed; nothing once stop returns true. For the search
    // leaving out the folders without images (docs/milestones/
    // M29-search-covers-sort.md, M29-01). Call it from a background thread.
    std::optional<bool> HoldsImages(const VfsPath& folder,
                                    const IVfsBackend::StopRequested& stop = {});

private:
    // ParseTyped() of text as it is: without the quotes around it, if any.
    std::optional<VfsPath> ParseTypedAsGiven(const QString& text, const VfsPath& base) const;
    // The backend's listing of container, unsorted; with names_only, its
    // names and kinds only (IVfsBackend::ListNames(), which asks stop).
    VfsListing ListUnsorted(const VfsPath& container, bool names_only = false,
                            const IVfsBackend::StopRequested& stop = {});
    SiblingResult Sibling(const VfsPath& location, const SortOptions& sort, int step);

    IVfsBackend& file_system_;
    IVfsBackend* archives_ = nullptr;
};

}  // namespace tsuzuku
