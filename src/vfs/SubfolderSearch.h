#pragma once

#include <QList>
#include <QObject>
#include <QThreadPool>

#include <atomic>
#include <memory>

#include "vfs/Vfs.h"

namespace tsuzuku {

// Walks a location and its subfolders in the background for a search of the
// subfolders (docs/milestones/M29-search-covers-sort.md, 設計重點 2.3): a
// level at a time, shallow ones first, down to a number of levels; each
// folder listed as the thumbnails list it (Vfs::List(): the hidden items as
// viewer.show_hidden_items shows them, in the sort order). What it finds is
// handed over in batches (Found()), so that the results grow while it walks.
//
// Archives are not entered: they are items as the others (待確認問題 3). A
// location in an archive, or an archive, is walked inside it. Links to
// folders (symbolic links, junctions) are not followed. A subfolder that
// cannot be listed is skipped.
//
// The items are kept small (Item): many of them stay in memory while the
// search is used (設計重點 2.7).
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
        int folder = 0;  // among the walk's folders: 0, the root itself
    };

    // vfs must outlive this object.
    explicit SubfolderSearch(Vfs& vfs, QObject* parent = nullptr);
    ~SubfolderSearch() override;  // stops the walk and waits for it

    // Walks root, its items and those of its subfolders down to levels below
    // it (0: the root's only, 1: its subfolders' too), each listed in the
    // order of sort. A walk going on is dropped: nothing more of it arrives.
    // Stops once max_items are listed.
    void Start(const VfsPath& root, int levels, const SortOptions& sort, int max_items = kMaxItems);
    // Drops the walk going on, if any: nothing more of it arrives, no
    // Finished() either.
    void Stop();
    bool IsRunning() const { return running_; }

    // The path of the item called name in folder.
    static VfsPath PathOf(const Folder& folder, const QString& name);

    // For tests: waits until the walk running in the background has ended.
    // Its last batches arrive with the next pass of the event loop.
    void WaitForBackground();

signals:
    // More items found, in the order of the walk. new_folders: the folders
    // first seen in this batch, to be appended to those before, which the
    // items' folder indexes count (the root at 0, in the first batch).
    void Found(const QList<tsuzuku::SubfolderSearch::Item>& items,
               const QList<tsuzuku::SubfolderSearch::Folder>& new_folders);
    // The walk ended: every level walked, or max_items reached (partial).
    void Finished(bool partial);

private:
    struct Walk;  // what a walk running shares with this object

    Vfs& vfs_;
    QThreadPool pool_;
    std::shared_ptr<Walk> walk_;  // the one whose batches are wanted
    bool running_ = false;
};

}  // namespace tsuzuku
