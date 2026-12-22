#include "vfs/SubfolderSearch.h"

#include <QElapsedTimer>
#include <QFileInfo>

#include <exception>
#include <utility>

#include "core/NameFilter.h"
#include "diagnostics/LogCategories.h"

namespace tsuzuku {

namespace {

// One walk in the background at a time; one more starting while the last
// one ends.
constexpr int kWalkThreads = 2;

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

}  // namespace

struct SubfolderSearch::Walk {
    std::atomic<bool> stopped = false;
};

SubfolderSearch::SubfolderSearch(Vfs& vfs, QObject* parent) : QObject(parent), vfs_(vfs)
{
    pool_.setMaxThreadCount(kWalkThreads);
}

SubfolderSearch::~SubfolderSearch()
{
    Stop();
    pool_.clear();
    pool_.waitForDone();
}

void SubfolderSearch::Stop()
{
    if (walk_) {
        walk_->stopped = true;
        walk_.reset();
    }
    running_ = false;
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

void SubfolderSearch::Start(const VfsPath& root, int levels, const SortOptions& sort, int max_items)
{
    Stop();
    auto walk = std::make_shared<Walk>();
    walk_ = walk;
    running_ = true;
    Vfs* vfs = &vfs_;
    pool_.start([this, vfs, walk, root, levels, sort, max_items] {
        QList<Item> items;
        QList<Folder> new_folders;
        QElapsedTimer since_batch;
        since_batch.start();
        // Hands over what was found since the last batch.
        const auto post = [this, walk, &items, &new_folders, &since_batch] {
            if (items.isEmpty() && new_folders.isEmpty()) {
                return;
            }
            QMetaObject::invokeMethod(
                this,
                [this, walk, items = std::exchange(items, {}),
                 new_folders = std::exchange(new_folders, {})] {
                    if (walk == walk_) {
                        emit Found(items, new_folders);
                    }
                },
                Qt::QueuedConnection);
            since_batch.restart();
        };
        // The folders of a level to list, with their places among the folders.
        struct ToList {
            Folder folder;
            int index = 0;
        };
        // An archive as the root is walked inside: it is the folder there.
        QList<ToList> level{ToList{Folder{root, QString(), !root.inner.isEmpty()}, 0}};
        int folders = 1;
        int listed = 0;
        bool partial = false;
        for (int depth = 0; depth <= levels && !level.isEmpty() && !partial; ++depth) {
            QList<ToList> next;
            for (ToList& to_list : level) {
                if (walk->stopped) {
                    return;
                }
                const Folder& folder = to_list.folder;
                const VfsListing listing = ListCaught(*vfs, folder.path, sort);
                if (to_list.index == 0) {
                    // The root, first: inside an archive when its items are.
                    to_list.folder.in_archive =
                        folder.in_archive ||
                        (!listing.nodes.isEmpty() && !listing.nodes.first().path.inner.isEmpty());
                    new_folders.append(to_list.folder);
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
                        const Folder child{node.path,
                                           folder.relative.isEmpty()
                                               ? node.name
                                               : JoinPath(folder.relative, node.name),
                                           !node.path.inner.isEmpty()};
                        next.append(ToList{child, folders++});
                        new_folders.append(child);
                    }
                }
                if (partial) {
                    break;
                }
                if (since_batch.elapsed() >= kBatchMs) {
                    post();
                }
            }
            level = std::move(next);
        }
        if (walk->stopped) {
            return;
        }
        post();
        qCInfo(lcVfs).noquote() << "Searched" << listed << "items in" << folders << "folders of"
                                << root.ToDisplayString()
                                << (partial ? "(stopped at the limit)" : "");
        QMetaObject::invokeMethod(
            this,
            [this, walk, partial] {
                if (walk == walk_) {
                    running_ = false;
                    walk_.reset();
                    emit Finished(partial);
                }
            },
            Qt::QueuedConnection);
    });
}

}  // namespace tsuzuku
