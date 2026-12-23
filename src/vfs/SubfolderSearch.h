#pragma once

#include <QList>
#include <QObject>
#include <QThreadPool>

#include <atomic>
#include <memory>
#include <optional>

#include "vfs/Vfs.h"

namespace tsuzuku {

// A search of the subfolders (docs/milestones/M29-search-covers-sort.md,
// 設計重點 2): walks a location and its subfolders in the background, and
// keeps what it found, the latest search (設計重點 2.7), for the results to
// be matched as a search is typed.
//
// The walk (設計重點 2.3): a level at a time, shallow ones first, down to a
// number of levels; each folder listed as the thumbnails list it (Vfs::List():
// the hidden items as viewer.show_hidden_items shows them). What it finds
// arrives in batches (Found()), so that the results grow while it walks.
// Archives are not entered: they are items as the others (待確認問題 3). A
// location in an archive, or an archive, is walked inside it. Links to
// folders (symbolic links, junctions) are not followed. A subfolder that
// cannot be listed is skipped.
//
// The items are ordered as the results show them (GetOrder(), 設計重點 2.4),
// in the background too: ordering 100,000 names takes most of a second, and a
// search typed only goes through them in that order.
//
// Each folder walked is known to hold images of its own or not once listed
// (GetHoldsImages()), for the search to leave out the folders without images
// (docs/milestones/M29-search-covers-sort.md, M29-01) without listing them
// again.
//
// The items are kept small (Item): many of them stay in memory while the
// search is used.
class SubfolderSearch : public QObject {
    Q_OBJECT

public:
    // The items listed at most (設計重點 2.3): the walk stops there.
    static constexpr int kMaxItems = 100'000;
    // A batch handed over at most this often while walking.
    static constexpr int kBatchMs = 200;

    // A folder walked: its path, and relative to the root ("a/b"; "" for the
    // root itself) for the results to say where an item is.
    struct Folder {
        VfsPath path;
        QString relative;
        bool in_archive = false;  // its items are inside an archive (PathOf())
        // Its place in the tree of the folders walked: its parent among the
        // folders, and its own item among the items; -1 for the root.
        int parent = -1;
        int item = -1;
        bool removed = false;  // gone since (Relist()), with what was in it
    };

    // An item found: what a VfsNode holds but its path, which its folder's
    // gives (PathOf()), and its name as NameFilter compares names.
    struct Item {
        QString name;
        QString normalized_name;  // NameFilter::Normalize()
        qint64 size = 0;
        QDateTime modified;
        NodeKind kind = NodeKind::Other;
        bool hidden = false;
        int folder = 0;        // among the folders: 0, the root itself
        bool removed = false;  // gone since (Relist()): not in GetOrder()
        // A folder walked: itself among the folders; -1 for the others, also
        // a folder not walked (below the levels, a link).
        int walked = -1;
    };

    // vfs must outlive this object.
    explicit SubfolderSearch(Vfs& vfs, QObject* parent = nullptr);
    ~SubfolderSearch() override;  // stops the walk and waits for it

    // Walks root, its items and those of its subfolders down to levels below
    // it (0: the root's only, 1: its subfolders' too), ordered by sort. What
    // was found before is forgotten, a walk going on dropped. Stops once
    // GetMaxItems() items are listed. containers_only: only the folders and
    // archives kept, and counted toward the limit (a search of them, docs/
    // milestones/M29-search-covers-sort.md, M29-10); each folder still listed
    // whole, whether it holds images known as before.
    void Start(const VfsPath& root, int levels, const SortOptions& sort,
               bool containers_only = false);
    // Stops the walk going on, if any, keeping what it found: nothing more
    // arrives, no Finished() either. What is to be listed again (Relist())
    // waits for the next one.
    void Stop();
    // Stops, and forgets what was found (IsStarted() false).
    void Clear();
    // Started, and not cleared since: what was found is kept.
    bool IsStarted() const { return started_; }
    bool IsRunning() const { return work_ == Work::Walking; }
    // The walk stopped at GetMaxItems() (Finished(true)).
    bool IsPartial() const { return partial_; }

    const VfsPath& GetRoot() const { return root_; }
    int GetLevels() const { return levels_; }
    // Start()'s containers_only; false once cleared. Listed again
    // (Relist()), kept the same way.
    bool IsContainersOnly() const { return containers_only_; }
    const QList<Item>& GetItems() const { return items_; }
    // The root at 0, then the subfolders as found.
    const QList<Folder>& GetFolders() const { return folders_; }
    // For each of GetFolders(), whether it holds images of its own
    // (HasOwnImages(); the hidden ones as listed): nothing until listed, false
    // when it could not be.
    const QList<std::optional<bool>>& GetHoldsImages() const { return holds_images_; }
    // The items in the order of the results (indexes of GetItems()): folders
    // and archives first, then the others; each by the sort's key, then by
    // name, the sort's descending reversing each of the two; equal names by
    // folder, in GetFolderOrder().
    const QList<int>& GetOrder() const { return order_; }
    // The folders in the order of their tree, as the folder tree shows them
    // (indexes of GetFolders()): the root first, each folder's subfolders
    // right after it, in the order of its listing.
    const QList<int>& GetFolderOrder() const { return folder_order_; }
    // The sort GetOrder() follows: Start()'s, or SetSort()'s once ordered.
    const SortOptions& GetSort() const { return sort_; }
    // Orders what was found by sort, in the background (Ordered()); once
    // walked or listed again, when walking or listing. Nothing to do:
    // Ordered() not emitted.
    void SetSort(const SortOptions& sort);
    // Folders on the disk whose items a file operation of the program
    // changed (deleted, renamed, moved, pasted, put back): those walked
    // listed again, in the background, what was found following them
    // (Changed(); 設計重點 2.7): what is gone dropped with what was found in
    // it, what is new walked as far as the levels go. Once walked, when
    // walking. Other changes are seen when walked again.
    void Relist(const QStringList& folders);

    // The items listed at most by the walks started from now on (kMaxItems;
    // fewer in tests).
    void SetMaxItems(int max_items) { max_items_ = max_items; }
    int GetMaxItems() const { return max_items_; }
    // How often the walks started from now on hand over a batch, at most
    // (kBatchMs; 0 in tests: after every folder).
    void SetBatchInterval(int ms) { batch_ms_ = ms; }

    // The path of the item called name in folder.
    static VfsPath PathOf(const Folder& folder, const QString& name);

    // For tests: waits until the work running in the background has ended.
    // Its last results arrive with the next pass of the event loop.
    void WaitForBackground();

signals:
    // More items found: GetItems(), GetFolders() and GetOrder() hold them.
    void Found();
    // The walk ended: every level walked, or GetMaxItems() reached (partial).
    void Finished(bool partial);
    // GetOrder() follows the sort set with SetSort().
    void Ordered();
    // What was found changed (Relist()): GetItems(), GetFolders() and
    // GetOrder() hold it.
    void Changed();

private:
    struct Job;  // what the work running shares with this object
    // What runs in the background, one at a time.
    enum class Work { None, Walking, Ordering, Relisting };

    // Orders the items found by wanted_sort_ in the background.
    void StartOrdering();
    // Lists relist_ again in the background.
    void StartRelisting();
    // The work done: what waits for it.
    void Next();

    Vfs& vfs_;
    QThreadPool pool_;
    std::shared_ptr<Job> job_;  // the one whose results are wanted
    bool started_ = false;
    Work work_ = Work::None;
    bool partial_ = false;
    int max_items_ = kMaxItems;
    int batch_ms_ = kBatchMs;
    VfsPath root_;
    int levels_ = 0;
    bool containers_only_ = false;
    QList<Item> items_;
    QList<Folder> folders_;
    QList<std::optional<bool>> holds_images_;
    QList<int> order_;
    QList<int> folder_order_;
    SortOptions sort_;         // what order_ follows
    SortOptions wanted_sort_;  // SetSort()
    QStringList relist_;       // Relist(): to be listed again
};

}  // namespace tsuzuku
