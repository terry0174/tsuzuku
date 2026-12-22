#include "vfs/SubfolderSearch.h"

#include <QElapsedTimer>
#include <QFileInfo>

#include <algorithm>
#include <exception>
#include <numeric>
#include <utility>

#include "core/NameFilter.h"
#include "diagnostics/LogCategories.h"
#include "utils/NaturalSort.h"

namespace tsuzuku {

namespace {

// A walk and an ordering in the background at a time; one more starting
// while the last ones end.
constexpr int kThreads = 2;

// The items of folder in sort order; an error for what cannot be listed,
// also when the backend throws.
VfsListing ListCaught(Vfs& vfs, const VfsPath& folder, const SortOptions& sort)
{
    try {
        return vfs.List(folder, sort);
    } catch (const std::exception& exception) {
        return VfsListing{
            {}, VfsError{VfsError::Kind::Other, folder, QString::fromLocal8Bit(exception.what())}};
    } catch (...) {
        return VfsListing{{}, VfsError{VfsError::Kind::Other, folder, QString()}};
    }
}

// A link to a folder on the disk (a symbolic link, a junction): not followed,
// as copying does not (FileTransfer): it could lead anywhere, even to a folder
// that holds it.
bool IsFolderLink(const VfsPath& path)
{
    if (!path.inner.isEmpty()) {
        return false;  // in an archive
    }
    const QFileInfo info(path.host);
    return info.isSymLink() || info.isJunction();
}

template <typename T>
int CompareValues(const T& a, const T& b)
{
    if (a < b) {
        return -1;
    }
    return b < a ? 1 : 0;
}

bool IsContainer(NodeKind kind)
{
    return kind == NodeKind::Folder || kind == NodeKind::Archive;
}

// Two items by the sort's key, then by name, ascending: as a folder's
// listing orders them (SortNodes()).
int CompareItems(const SubfolderSearch::Item& a, const SubfolderSearch::Item& b,
                 const SortOptions& sort, const NaturalCollator& collator)
{
    int result = 0;
    switch (sort.key) {
        case SortKey::Modified:
            result = CompareValues(a.modified, b.modified);
            break;
        case SortKey::Size:
            result = CompareValues(a.size, b.size);
            break;
        case SortKey::Name:
            break;
    }
    return result != 0 ? result : collator.Compare(a.name, b.name);
}

// The order of the results (SubfolderSearch::GetOrder()): whether an item
// goes before another. folder_ranks: each folder's place in the tree's order,
// which the sort's descending has reversed already (its folders' listings).
class ResultOrder {
public:
    ResultOrder(const QList<SubfolderSearch::Item>& items, const QList<int>& folder_ranks,
                const SortOptions& sort, const NaturalCollator& collator)
        : items_(items), folder_ranks_(folder_ranks), sort_(sort), collator_(collator)
    {
    }

    bool operator()(int a, int b) const
    {
        const SubfolderSearch::Item& item_a = items_[a];
        const SubfolderSearch::Item& item_b = items_[b];
        const bool container_a = IsContainer(item_a.kind);
        if (container_a != IsContainer(item_b.kind)) {
            return container_a;  // first, descending or not
        }
        if (const int result = CompareItems(item_a, item_b, sort_, collator_); result != 0) {
            return sort_.descending ? result > 0 : result < 0;
        }
        return folder_ranks_[item_a.folder] < folder_ranks_[item_b.folder];
    }

private:
    const QList<SubfolderSearch::Item>& items_;
    const QList<int>& folder_ranks_;
    const SortOptions& sort_;
    const NaturalCollator& collator_;
};

// The folders in the order of their tree: each folder's subfolders right
// after it, in the order of children (each folder's subfolders).
QList<int> TreeOrder(const QList<QList<int>>& children)
{
    QList<int> order;
    if (children.isEmpty()) {
        return order;
    }
    order.reserve(children.size());
    QList<int> stack{0};
    while (!stack.isEmpty()) {
        const int folder = stack.takeLast();
        order.append(folder);
        const QList<int>& below = children.at(folder);
        for (auto it = below.crbegin(); it != below.crend(); ++it) {
            stack.append(*it);
        }
    }
    return order;
}

// Each folder's place in tree_order.
QList<int> RanksOf(const QList<int>& tree_order)
{
    QList<int> ranks(tree_order.size());
    for (int rank = 0; rank < int(tree_order.size()); ++rank) {
        ranks[tree_order.at(rank)] = rank;
    }
    return ranks;
}

}  // namespace

struct SubfolderSearch::Job {
    std::atomic<bool> stopped = false;
};

SubfolderSearch::SubfolderSearch(Vfs& vfs, QObject* parent) : QObject(parent), vfs_(vfs)
{
    pool_.setMaxThreadCount(kThreads);
}

SubfolderSearch::~SubfolderSearch()
{
    Stop();
    pool_.clear();
    pool_.waitForDone();
}

void SubfolderSearch::Stop()
{
    if (job_) {
        job_->stopped = true;
        job_.reset();
    }
    running_ = false;
}

void SubfolderSearch::Clear()
{
    Stop();
    started_ = false;
    partial_ = false;
    root_ = VfsPath();
    levels_ = 0;
    items_.clear();
    folders_.clear();
    order_.clear();
    folder_order_.clear();
}

void SubfolderSearch::WaitForBackground()
{
    pool_.waitForDone();
}

VfsPath SubfolderSearch::PathOf(const Folder& folder, const QString& name)
{
    // An archive's root is {archive, ""} as a folder of the disk would be.
    if (folder.in_archive) {
        return VfsPath{folder.path.host, JoinPath(folder.path.inner, name)};
    }
    return VfsPath{JoinPath(folder.path.host, name), QString()};
}

void SubfolderSearch::SetSort(const SortOptions& sort)
{
    if (!started_) {
        return;  // Start() gives the sort
    }
    const bool ordering = !running_ && job_ != nullptr;
    wanted_sort_ = sort;
    if (running_) {
        return;  // once walked (Finished)
    }
    if (sort == sort_) {
        if (ordering) {
            Stop();  // back to the order there is
        }
        return;
    }
    StartOrdering();
}

void SubfolderSearch::StartOrdering()
{
    Stop();
    auto job = std::make_shared<Job>();
    job_ = job;
    const SortOptions sort = wanted_sort_;
    pool_.start([this, job, items = items_, folders = folders_, sort] {
        const NaturalCollator collator(sort.natural);
        // The tree again: each folder's subfolders as its listing would order
        // them now.
        QList<QList<int>> children(folders.size());
        for (int folder = 1; folder < int(folders.size()); ++folder) {
            children[folders.at(folder).parent].append(folder);
        }
        const auto by_sort = [&](int a, int b) {
            const int result = CompareItems(items.at(folders.at(a).item),
                                            items.at(folders.at(b).item), sort, collator);
            return sort.descending ? result > 0 : result < 0;
        };
        for (QList<int>& below : children) {
            std::sort(below.begin(), below.end(), by_sort);
        }
        if (job->stopped) {
            return;
        }
        QList<int> tree = TreeOrder(children);
        const QList<int> ranks = RanksOf(tree);
        QList<int> order(items.size());
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(), ResultOrder(items, ranks, sort, collator));
        QMetaObject::invokeMethod(
            this,
            [this, job, order = std::move(order), tree = std::move(tree), sort] {
                if (job != job_) {
                    return;
                }
                job_.reset();
                order_ = order;
                folder_order_ = tree;
                sort_ = sort;
                emit Ordered();
            },
            Qt::QueuedConnection);
    });
}

void SubfolderSearch::Start(const VfsPath& root, int levels, const SortOptions& sort)
{
    Clear();
    auto job = std::make_shared<Job>();
    job_ = job;
    started_ = true;
    running_ = true;
    root_ = root;
    levels_ = levels;
    sort_ = sort;
    wanted_sort_ = sort;
    Vfs* vfs = &vfs_;
    const int max_items = max_items_;
    const int batch_ms = batch_ms_;
    pool_.start([this, vfs, job, root, levels, sort, max_items, batch_ms] {
        const NaturalCollator collator(sort.natural);
        QList<Item> items;
        QList<Folder> folders;
        QList<QList<int>> children;  // each folder's subfolders, in its listing's order
        QList<int> order;            // the items handed over, ordered
        qsizetype handed_items = 0;
        qsizetype handed_folders = 0;
        QElapsedTimer since_batch;
        since_batch.start();
        // Hands over what was found since the last batch, ordered with the
        // items before: their order stays, as the folders found since come
        // in the tree after or between those there, not changing their order.
        const auto hand_over = [&] {
            if (items.size() == handed_items && folders.size() == handed_folders) {
                return;
            }
            QList<int> tree = TreeOrder(children);
            const QList<int> ranks = RanksOf(tree);
            const ResultOrder less(items, ranks, sort, collator);
            QList<int> added(items.size() - handed_items);
            std::iota(added.begin(), added.end(), int(handed_items));
            std::sort(added.begin(), added.end(), less);
            QList<int> merged(order.size() + added.size());
            std::merge(order.cbegin(), order.cend(), added.cbegin(), added.cend(), merged.begin(),
                       less);
            order = std::move(merged);
            QMetaObject::invokeMethod(
                this,
                [this, job, new_items = items.mid(handed_items),
                 new_folders = folders.mid(handed_folders), order, tree = std::move(tree)] {
                    if (job != job_) {
                        return;
                    }
                    items_ += new_items;
                    folders_ += new_folders;
                    order_ = order;
                    folder_order_ = tree;
                    emit Found();
                },
                Qt::QueuedConnection);
            handed_items = items.size();
            handed_folders = folders.size();
            since_batch.restart();
        };
        // The folders of a level to list, with their places among the folders.
        struct ToList {
            Folder folder;
            int index = 0;
        };
        // An archive as the root is walked inside: it is the folder there.
        QList<ToList> level{ToList{Folder{root, QString(), !root.inner.isEmpty()}, 0}};
        int listed = 0;
        bool partial = false;
        for (int depth = 0; depth <= levels && !level.isEmpty() && !partial; ++depth) {
            QList<ToList> next;
            for (ToList& to_list : level) {
                if (job->stopped) {
                    return;
                }
                const Folder& folder = to_list.folder;
                const VfsListing listing = ListCaught(*vfs, folder.path, sort);
                if (to_list.index == 0) {
                    // The root, first: inside an archive when its items are.
                    to_list.folder.in_archive =
                        folder.in_archive ||
                        (!listing.nodes.isEmpty() && !listing.nodes.first().path.inner.isEmpty());
                    folders.append(to_list.folder);
                    children.append(QList<int>());
                }
                if (listing.error) {
                    continue;  // skipped; logged by Vfs::List()
                }
                for (const VfsNode& node : listing.nodes) {
                    if (listed == max_items) {
                        partial = true;
                        break;
                    }
                    ++listed;
                    items.append(Item{node.name, NameFilter::Normalize(node.name), node.size,
                                      node.modified, node.kind, node.hidden, to_list.index});
                    if (node.kind == NodeKind::Folder && depth < levels &&
                        !IsFolderLink(node.path)) {
                        const int index = int(folders.size());
                        const Folder child{
                            node.path,
                            folder.relative.isEmpty() ? node.name
                                                      : JoinPath(folder.relative, node.name),
                            !node.path.inner.isEmpty(), to_list.index, int(items.size()) - 1};
                        folders.append(child);
                        children.append(QList<int>());
                        children[to_list.index].append(index);
                        next.append(ToList{child, index});
                    }
                }
                if (partial) {
                    break;
                }
                if (since_batch.elapsed() >= batch_ms) {
                    hand_over();
                }
            }
            level = std::move(next);
        }
        if (job->stopped) {
            return;
        }
        hand_over();
        qCInfo(lcVfs).noquote() << "Searched" << listed << "items in" << folders.size()
                                << "folders of" << root.ToDisplayString()
                                << (partial ? "(stopped at the limit)" : "");
        QMetaObject::invokeMethod(
            this,
            [this, job, partial] {
                if (job != job_) {
                    return;
                }
                job_.reset();
                running_ = false;
                partial_ = partial;
                if (wanted_sort_ != sort_) {
                    StartOrdering();  // set while walking
                }
                emit Finished(partial);
            },
            Qt::QueuedConnection);
    });
}

}  // namespace tsuzuku
