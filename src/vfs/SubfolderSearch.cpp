#include "vfs/SubfolderSearch.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QHash>
#include <QSet>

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

// Each folder's place in tree_order (-1: not in it, removed).
QList<int> RanksOf(const QList<int>& tree_order, qsizetype folders)
{
    QList<int> ranks(folders, -1);
    for (int rank = 0; rank < int(tree_order.size()); ++rank) {
        ranks[tree_order.at(rank)] = rank;
    }
    return ranks;
}

// Each folder's subfolders not removed, as its listing orders them now.
QList<QList<int>> ChildrenOf(const QList<SubfolderSearch::Item>& items,
                             const QList<SubfolderSearch::Folder>& folders, const SortOptions& sort,
                             const NaturalCollator& collator)
{
    QList<QList<int>> children(folders.size());
    for (int folder = 1; folder < int(folders.size()); ++folder) {
        if (!folders.at(folder).removed) {
            children[folders.at(folder).parent].append(folder);
        }
    }
    const auto by_sort = [&](int a, int b) {
        const int result = CompareItems(items.at(folders.at(a).item), items.at(folders.at(b).item),
                                        sort, collator);
        return sort.descending ? result > 0 : result < 0;
    };
    for (QList<int>& below : children) {
        std::sort(below.begin(), below.end(), by_sort);
    }
    return children;
}

// What listing folders again came to (SubfolderSearch::Relist()).
struct Relisted {
    bool changed = false;
    QList<SubfolderSearch::Item> items;
    QList<SubfolderSearch::Folder> folders;
    QList<std::optional<bool>> holds_images;
    QList<int> order;
    QList<int> folder_order;
    bool partial = false;
};

// Lists the folders walked among hosts again: items and folders, what was
// found before, ordered by order (live items only), and whether the folders
// hold images (holds); what is new walked down to levels, max_items in all;
// containers_only, the folders and archives only, as walked.
Relisted RelistFolders(Vfs& vfs, const QStringList& hosts, QList<SubfolderSearch::Item> items,
                       QList<SubfolderSearch::Folder> folders, QList<std::optional<bool>> holds,
                       const QList<int>& order, int levels, const SortOptions& sort, int max_items,
                       bool containers_only, const std::atomic<bool>& stopped)
{
    using Item = SubfolderSearch::Item;
    using Folder = SubfolderSearch::Folder;
    Relisted result;
    QList<int> changed;
    for (int folder = 0; folder < int(folders.size()); ++folder) {
        const Folder& walked = folders.at(folder);
        if (walked.removed || walked.in_archive) {
            continue;  // nothing is changed in an archive
        }
        for (const QString& host : hosts) {
            if (IsSameLocation(walked.path, VfsPath{host, QString()})) {
                changed.append(folder);
                break;
            }
        }
    }
    if (changed.isEmpty()) {
        return result;  // none of them walked
    }
    result.changed = true;
    const NaturalCollator collator(sort.natural);
    QList<int> depth(folders.size());
    for (int folder = 1; folder < int(folders.size()); ++folder) {
        depth[folder] = depth.at(folders.at(folder).parent) + 1;  // parents first
    }
    // The folders walked, by their own items; the live items of those
    // changed, by name.
    QHash<int, int> folder_of_item;
    QList<QList<int>> below(folders.size());
    for (int folder = 1; folder < int(folders.size()); ++folder) {
        if (!folders.at(folder).removed) {
            folder_of_item.insert(folders.at(folder).item, folder);
            below[folders.at(folder).parent].append(folder);
        }
    }
    QHash<int, QHash<QString, int>> here;
    for (const int folder : changed) {
        here.insert(folder, {});
    }
    int live = 0;
    for (int index = 0; index < int(items.size()); ++index) {
        const Item& item = items.at(index);
        if (item.removed) {
            continue;
        }
        ++live;
        if (const auto names = here.find(item.folder); names != here.end()) {
            names->insert(item.name, index);
        }
    }
    // Gone: the item, and what was found in it.
    const auto remove = [&](int index) {
        QList<int> items_gone{index};
        QList<int> folders_gone;
        if (const auto folder = folder_of_item.constFind(index); folder != folder_of_item.cend()) {
            folders_gone.append(*folder);
        }
        for (qsizetype i = 0; i < folders_gone.size(); ++i) {
            folders[folders_gone.at(i)].removed = true;
            folders_gone += below.at(folders_gone.at(i));
        }
        QSet<int> in(folders_gone.cbegin(), folders_gone.cend());
        for (int other = 0; other < int(items.size()); ++other) {
            if (!in.isEmpty() && !items.at(other).removed && in.contains(items.at(other).folder)) {
                items_gone.append(other);
            }
        }
        for (const int gone : items_gone) {
            if (!items.at(gone).removed) {
                items[gone].removed = true;
                --live;
            }
        }
    };
    struct ToList {
        int folder = 0;
    };
    QSet<int> touched;  // still there, what they are by changed
    const qsizetype found_before = items.size();
    QList<ToList> to_walk;
    // Adds node, found in folder; a folder walked later.
    const auto add = [&](const VfsNode& node, int folder) {
        if (live >= max_items) {
            result.partial = true;
            return false;
        }
        ++live;
        items.append(Item{node.name, NameFilter::Normalize(node.name), node.size, node.modified,
                          node.kind, node.hidden, folder});
        if (node.kind == NodeKind::Folder && depth.at(folder) < levels &&
            !IsFolderLink(node.path)) {
            const Folder& parent = folders.at(folder);
            folders.append(
                Folder{node.path,
                       parent.relative.isEmpty() ? node.name : JoinPath(parent.relative, node.name),
                       !node.path.inner.isEmpty(), folder, int(items.size()) - 1});
            items.last().walked = int(folders.size()) - 1;
            holds.append(std::nullopt);
            depth.append(depth.at(folder) + 1);
            below.append(QList<int>());
            to_walk.append(ToList{int(folders.size()) - 1});
        }
        return true;
    };
    for (const int folder : changed) {
        if (stopped) {
            return result;
        }
        const VfsListing listing = ListCaught(vfs, folders.at(folder).path, sort);
        if (listing.error) {
            continue;  // as it was: its parent says whether it is gone
        }
        holds[folder] = HasOwnImages(listing.nodes);
        QHash<QString, int>& names = here[folder];
        QList<qsizetype> new_nodes;
        for (qsizetype at = 0; at < listing.nodes.size(); ++at) {
            const VfsNode& node = listing.nodes.at(at);
            if (containers_only && !node.IsContainer()) {
                continue;  // not kept; one kept as a folder before, gone below
            }
            if (const auto known = names.constFind(node.name); known != names.cend()) {
                Item& item = items[*known];
                if (item.size != node.size || item.modified != node.modified ||
                    item.kind != node.kind || item.hidden != node.hidden) {
                    item.size = node.size;
                    item.modified = node.modified;
                    item.kind = node.kind;
                    item.hidden = node.hidden;
                    touched.insert(*known);
                }
                names.erase(known);
                continue;
            }
            new_nodes.append(at);
        }
        // What is gone first: at the limit, an item renamed takes the place
        // its old name leaves (docs/milestones/M31-bug-fixes.md).
        for (const int gone : std::as_const(names)) {
            remove(gone);
        }
        for (const qsizetype at : std::as_const(new_nodes)) {
            if (!add(listing.nodes.at(at), folder)) {
                break;  // at the limit: nothing more found, what is there still there
            }
        }
    }
    // What is new walked, a level at a time, as the walk does.
    for (qsizetype i = 0; i < to_walk.size(); ++i) {
        if (stopped) {
            return result;
        }
        const int folder = to_walk.at(i).folder;
        const VfsListing listing = ListCaught(vfs, folders.at(folder).path, sort);
        holds[folder] = !listing.error && HasOwnImages(listing.nodes);
        if (listing.error) {
            continue;
        }
        for (const VfsNode& node : listing.nodes) {
            if (containers_only && !node.IsContainer()) {
                continue;
            }
            if (!add(node, folder)) {
                break;
            }
        }
    }
    // The order: those kept as they were (the folders added and removed do
    // not change their order), those new or changed ordered in among them.
    const QList<QList<int>> children = ChildrenOf(items, folders, sort, collator);
    result.folder_order = TreeOrder(children);
    const QList<int> ranks = RanksOf(result.folder_order, folders.size());
    const ResultOrder less(items, ranks, sort, collator);
    QList<int> kept;
    kept.reserve(order.size());
    for (const int index : order) {
        if (!items.at(index).removed && !touched.contains(index)) {
            kept.append(index);
        }
    }
    QList<int> added(touched.cbegin(), touched.cend());
    for (int index = int(found_before); index < int(items.size()); ++index) {
        if (!items.at(index).removed) {
            added.append(index);
        }
    }
    std::sort(added.begin(), added.end(), less);
    result.order.resize(kept.size() + added.size());
    std::merge(kept.cbegin(), kept.cend(), added.cbegin(), added.cend(), result.order.begin(),
               less);
    result.items = std::move(items);
    result.folders = std::move(folders);
    result.holds_images = std::move(holds);
    return result;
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
    work_ = Work::None;
}

void SubfolderSearch::Clear()
{
    Stop();
    relist_.clear();
    started_ = false;
    partial_ = false;
    root_ = VfsPath();
    levels_ = 0;
    containers_only_ = false;
    items_.clear();
    folders_.clear();
    holds_images_.clear();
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
    wanted_sort_ = sort;
    switch (work_) {
        case Work::Walking:
        case Work::Relisting:
            return;  // once done (Next())
        case Work::Ordering:
            if (sort == sort_) {
                Stop();  // back to the order there is
            } else {
                StartOrdering();  // for this sort instead
            }
            return;
        case Work::None:
            if (sort != sort_) {
                StartOrdering();
            }
            return;
    }
}

void SubfolderSearch::Relist(const QStringList& folders)
{
    if (!started_) {
        return;
    }
    for (const QString& folder : folders) {
        if (!relist_.contains(folder)) {
            relist_.append(folder);
        }
    }
    if (work_ == Work::None || work_ == Work::Ordering) {
        StartRelisting();  // ordered again after (Next())
    }
}

void SubfolderSearch::Next()
{
    if (!relist_.isEmpty()) {
        StartRelisting();
    } else if (wanted_sort_ != sort_) {
        StartOrdering();
    }
}

void SubfolderSearch::StartOrdering()
{
    Stop();
    auto job = std::make_shared<Job>();
    job_ = job;
    work_ = Work::Ordering;
    const SortOptions sort = wanted_sort_;
    pool_.start([this, job, items = items_, folders = folders_, sort] {
        const NaturalCollator collator(sort.natural);
        // The tree again: each folder's subfolders as its listing would order
        // them now.
        QList<int> tree = TreeOrder(ChildrenOf(items, folders, sort, collator));
        if (job->stopped) {
            return;
        }
        const QList<int> ranks = RanksOf(tree, folders.size());
        QList<int> order;
        order.reserve(items.size());
        for (int index = 0; index < int(items.size()); ++index) {
            if (!items.at(index).removed) {
                order.append(index);
            }
        }
        std::sort(order.begin(), order.end(), ResultOrder(items, ranks, sort, collator));
        QMetaObject::invokeMethod(
            this,
            [this, job, order = std::move(order), tree = std::move(tree), sort] {
                if (job != job_) {
                    return;
                }
                job_.reset();
                work_ = Work::None;
                order_ = order;
                folder_order_ = tree;
                sort_ = sort;
                emit Ordered();
                Next();
            },
            Qt::QueuedConnection);
    });
}

void SubfolderSearch::StartRelisting()
{
    Stop();
    auto job = std::make_shared<Job>();
    job_ = job;
    work_ = Work::Relisting;
    pool_.start([this, job, vfs = &vfs_, hosts = std::exchange(relist_, {}), items = items_,
                 folders = folders_, holds = holds_images_, order = order_, levels = levels_,
                 sort = sort_, max_items = max_items_, containers_only = containers_only_] {
        Relisted result = RelistFolders(*vfs, hosts, items, folders, holds, order, levels, sort,
                                        max_items, containers_only, job->stopped);
        if (job->stopped) {
            return;
        }
        QMetaObject::invokeMethod(
            this,
            [this, job, result = std::move(result)] {
                if (job != job_) {
                    return;
                }
                job_.reset();
                work_ = Work::None;
                if (result.changed) {
                    items_ = result.items;
                    folders_ = result.folders;
                    holds_images_ = result.holds_images;
                    order_ = result.order;
                    folder_order_ = result.folder_order;
                    partial_ = partial_ || result.partial;
                    emit Changed();
                }
                Next();
            },
            Qt::QueuedConnection);
    });
}

void SubfolderSearch::Start(const VfsPath& root, int levels, const SortOptions& sort,
                            bool containers_only)
{
    Clear();
    auto job = std::make_shared<Job>();
    job_ = job;
    started_ = true;
    work_ = Work::Walking;
    root_ = root;
    levels_ = levels;
    containers_only_ = containers_only;
    sort_ = sort;
    wanted_sort_ = sort;
    Vfs* vfs = &vfs_;
    const int max_items = max_items_;
    const int batch_ms = batch_ms_;
    pool_.start([this, vfs, job, root, levels, sort, max_items, batch_ms, containers_only] {
        const NaturalCollator collator(sort.natural);
        QList<Item> items;
        QList<Folder> folders;
        QList<std::optional<bool>> holds;  // each folder's images, once listed
        QList<QList<int>> children;        // each folder's subfolders, in its listing's order
        QList<int> order;                  // the items handed over, ordered
        qsizetype handed_items = 0;
        qsizetype handed_folders = 0;
        bool holds_listed = false;  // folders listed since the last batch
        QElapsedTimer since_batch;
        since_batch.start();
        // Hands over what was found since the last batch, ordered with the
        // items before: their order stays, as the folders found since come
        // in the tree after or between those there, not changing their order.
        const auto hand_over = [&] {
            if (items.size() == handed_items && folders.size() == handed_folders && !holds_listed) {
                return;
            }
            QList<int> tree = TreeOrder(children);
            const QList<int> ranks = RanksOf(tree, folders.size());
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
                 new_folders = folders.mid(handed_folders), holds, order, tree = std::move(tree)] {
                    if (job != job_) {
                        return;
                    }
                    items_ += new_items;
                    folders_ += new_folders;
                    holds_images_ = holds;
                    order_ = order;
                    folder_order_ = tree;
                    emit Found();
                },
                Qt::QueuedConnection);
            handed_items = items.size();
            handed_folders = folders.size();
            holds_listed = false;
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
                    holds.append(std::nullopt);
                    children.append(QList<int>());
                }
                // From the whole listing, also when the items listed stop at
                // the limit.
                holds[to_list.index] = !listing.error && HasOwnImages(listing.nodes);
                holds_listed = true;
                if (listing.error) {
                    continue;  // skipped; logged by Vfs::List()
                }
                for (const VfsNode& node : listing.nodes) {
                    if (containers_only && !node.IsContainer()) {
                        continue;  // not kept, not counted (M29-10)
                    }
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
                        holds.append(std::nullopt);
                        items.last().walked = index;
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
        qCInfo(lcVfs).noquote() << "Searched" << listed
                                << (containers_only ? "folders and archives in" : "items in")
                                << folders.size() << "folders of" << root.ToDisplayString()
                                << (partial ? "(stopped at the limit)" : "");
        QMetaObject::invokeMethod(
            this,
            [this, job, partial] {
                if (job != job_) {
                    return;
                }
                job_.reset();
                work_ = Work::None;
                partial_ = partial;
                Next();  // listed again, ordered for the sort set meanwhile
                emit Finished(partial);
            },
            Qt::QueuedConnection);
    });
}

}  // namespace tsuzuku
