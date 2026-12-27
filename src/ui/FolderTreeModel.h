#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include <QAbstractItemModel>
#include <QIcon>
#include <QThreadPool>

#include "vfs/IVfsBackend.h"
#include "vfs/VfsError.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

class Vfs;

// The folder tree's items (docs/milestones/M28.5-left-bar.md, 設計重點 4, 5):
// its roots, and under each the folders and archives in the thumbnails'
// order, listed in the background when first expanded (canFetchMore(),
// fetchMore()) with a "Loading…" row meanwhile, on threads of its own: a
// drive that does not answer holds up its own item only. Archives are
// listed but not expanded (待確認問題 1 的 A). What cannot be listed has no
// items and says why in its tooltip. A hidden folder on the way to the
// location, which its folder does not list, is listed too, faint, while the
// location is in it (設計重點 4.2; M28.5-05). One column.
class FolderTreeModel : public QAbstractItemModel {
    Q_OBJECT

public:
    // A root of the tree: a drive, the home folder, the file system's root,
    // a network share.
    struct Root {
        VfsPath path;
        QString name;  // shown until its label is read
    };
    // Reads the name of the volume at a root, in the background: empty when
    // it has none, or for what is no drive.
    using LabelReader = std::function<QString(const QString& root)>;
    // How many listings run at once: as many drives that do not answer can
    // hold them, the others waiting.
    static constexpr int kListingThreads = 4;
    static constexpr int kLabelThreads = 2;

    // vfs must outlive it. The roots in that order; read_label, when given,
    // names them by their volumes' labels once read ("Data (D:)").
    FolderTreeModel(Vfs& vfs, QList<Root> roots, LabelReader read_label = {},
                    QObject* parent = nullptr);
    ~FolderTreeModel() override;  // waits for the listings still running

    // This computer's roots (設計重點 4.1): on Windows its drives, by their
    // letters only (the disks are not asked); elsewhere the home folder and
    // the file system's root.
    static QList<Root> SystemRoots();
    // The label of the volume at a drive's root, as SystemRoots() roots are
    // named; asks the disk, so in the background.
    static QString ReadVolumeLabel(const QString& root);
    // The folder panel's title for location (docs/milestones/
    // M28.5-left-bar.md, 設計重點 8.1; M28.5-12): a folder's name; an
    // archive's, also in one of its folders; a root as it is shown, without
    // a separator after its letter. None open, none.
    static QString TitleOf(const VfsPath& location);

    QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override;
    QModelIndex parent(const QModelIndex& child) const override;
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    // Not listed yet: true, so that it can be expanded; listed: whether it
    // has folders or archives. Archives: false.
    bool hasChildren(const QModelIndex& parent = {}) const override;
    bool canFetchMore(const QModelIndex& parent) const override;
    // Lists parent in the background: "Loading…" under it meanwhile.
    void fetchMore(const QModelIndex& parent) override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    // A name edited (its folders and archives, not the roots): asked for
    // (RenameRequested()), the item as it is until renamed and listed again.
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;

    // The folder or archive of an item; nothing for the "Loading…" row.
    std::optional<VfsPath> PathOf(const QModelIndex& index) const;
    // Its item as listed: its path, its name and its kind (a root, a
    // folder); nothing for the "Loading…" row.
    std::optional<VfsNode> ItemOf(const QModelIndex& index) const;
    bool IsRoot(const QModelIndex& index) const;
    // The item of path (its host: the archive of a path in one), when it is
    // in the tree now: under a root, its folders listed down to it.
    QModelIndex IndexOf(const VfsPath& path) const;
    // The paths from a root down to path's host, the root first; empty when
    // it is under none of the roots.
    QList<VfsPath> ChainTo(const VfsPath& path) const;
    // Whether the items of the item are known (listed, or failed to be).
    bool IsListed(const QModelIndex& index) const;
    // Why the item could not be listed.
    std::optional<VfsError> ErrorOf(const QModelIndex& index) const;
    // The next folder from index on the way to the location, not among its
    // items (hidden, 設計重點 4.2; M28.5-05): looked for, index listed again
    // quietly in the background, Listed() once it is. False when there is
    // none to look for: index not listed, the location not under it, or the
    // folder among its items.
    bool LookUpHidden(const QModelIndex& index);

    // The thumbnails' order (設計重點 4.3): the items listed sorted again,
    // the next ones listed in it.
    void SetSortOptions(const SortOptions& sort);
    SortOptions GetSortOptions() const { return sort_; }
    // The thumbnails' location (設計重點 5.5): its items are what they list
    // (SetListing()), not listed by the tree; until they come, it is not
    // listed (canFetchMore() false). None in an archive (its archive is
    // never expanded).
    void SetLocation(const VfsPath& location);
    // What the thumbnails listed at location: its folders and archives are
    // its items, now or once it is in the tree (its parents listed); or why
    // it could not be listed. Nothing inside an archive.
    void SetListing(const VfsPath& location, const QList<VfsNode>& items,
                    const std::optional<VfsError>& error);
    // A network share as the last root, while the location is in it
    // (設計重點 4.1); none: no such root.
    void SetNetworkRoot(const std::optional<VfsPath>& share);
    // The roots as roots now has them (the drives read again: one connected,
    // one removed; docs/milestones/M31-bug-fixes.md): those gone dropped,
    // the new ones in their places, the others as they are (listed,
    // expanded). The network root stays last.
    void UpdateRoots(QList<Root> roots);
    // Whether location is in one of the roots, the network root aside.
    bool HasRootFor(const VfsPath& location) const;
    // F5 (設計重點 5.5): the folders listed listed again, in the background,
    // but except (the location, which the thumbnails list).
    void RefreshListed(const VfsPath& except);
    // The folder at path listed again in the background, when it is listed
    // or being listed (what comes of that is from before the change: not
    // applied), and not the location (a file operation changed it,
    // 設計重點 5.5).
    void RefreshItem(const VfsPath& path);
    // The folder or file from renamed to (設計重點 9.3): its item and what
    // is under it named so at once (RenamedPath()), what was open under it
    // staying open; sorted again in its folder.
    void RenamePaths(const QString& from, const QString& to);
    // For tests: waits until the listings running have finished; their
    // results arrive with the next pass of the event loop.
    void WaitForBackgroundListing();

signals:
    // The items of parent are known now: listed, or failed to be.
    void Listed(const QModelIndex& parent);
    // A name edited in the tree: the item at path, called old_name, to be
    // renamed to name.
    void RenameRequested(const tsuzuku::VfsPath& path, const QString& old_name,
                         const QString& name);

private:
    struct Node;

    Node* NodeOf(const QModelIndex& index) const;
    QModelIndex IndexOfNode(const Node* node) const;
    // The node of path's host, when it is in the tree now: under the nearest
    // root.
    Node* FindNode(const VfsPath& path) const;
    // Every node of path's host: one under each root that holds it (on
    // Linux the home folder is a root, and a folder under /).
    std::vector<Node*> FindNodes(const VfsPath& path) const;
    // The node of path's host under root, when it is in the tree now.
    static Node* FindNodeUnder(Node* root, const VfsPath& path);
    // Lists node in the background; quietly: without the "Loading…" row,
    // its items staying until the new ones come.
    void StartListing(Node* node, bool quietly);
    // hidden: the next folder on the way to the location, there though the
    // listing does not have it (設計重點 4.2). sorted_by: the order the
    // listing has, sorted in the background.
    void OnListed(const VfsPath& path, quint64 request, const VfsListing& listing,
                  const std::optional<VfsPath>& hidden, const SortOptions& sorted_by);
    // The folders and archives of items, in their order, become node's
    // items: those already there kept (with what is under them), moved
    // where they go; the others removed or added. The "Loading…" row goes.
    void SetItems(Node* node, const QList<VfsNode>& items);
    // The location's items from the thumbnails given to its item, when it
    // is in the tree; again: also when it is listed already.
    void ApplyLocationListing(bool again);
    // Reads root's label on threads of their own: drives slow to answer do
    // not hold up the listings (code review).
    void ReadLabel(Node* root);
    void OnLabel(const VfsPath& root, const QString& label);
    // Every node listed, for each.
    void ForEachListed(Node* node, const std::function<void(Node*)>& each);
    // The folder (or the archive) under from on the way to the location;
    // none when the location is not under from (設計重點 4.2).
    std::optional<VfsPath> NextOnTheWay(const VfsPath& from) const;
    // Whether path is the location's folder (or archive), or above it.
    bool IsOnTheWay(const VfsPath& path) const;
    // The hidden folders listed on the way before, off it now: gone, with
    // what is under them.
    void RemoveHiddenOffTheWay();

    Vfs& vfs_;
    LabelReader read_label_;
    std::vector<std::unique_ptr<Node>> roots_;
    bool has_network_root_ = false;  // the last of roots_ is one
    SortOptions sort_;
    quint64 next_request_ = 0;
    // The thumbnails' location, and what they listed there once they have.
    std::optional<VfsPath> location_;
    std::optional<QList<VfsNode>> location_items_;
    std::optional<VfsError> location_error_;
    // The location's folder, or its archive for one in an archive: the
    // hidden folders on the way to it are listed (設計重點 4.2).
    std::optional<VfsPath> way_to_;
    // The items' icons, one of each made once (docs/milestones/
    // M29.5-tree-jump-redo.md, 設計重點 3): asked for at each paint and each
    // measure of an item, a new one read its SVG and drew it again each
    // time. They follow the theme as they are drawn.
    QIcon drive_icon_;
    QIcon folder_icon_;
    QIcon archive_icon_;
    QIcon faint_folder_icon_;
    QIcon faint_archive_icon_;
    QThreadPool pool_;
    QThreadPool label_pool_;
};

}  // namespace tsuzuku
