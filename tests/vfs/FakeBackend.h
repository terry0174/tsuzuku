#pragma once

#include <QHash>
#include <QMutex>
#include <QSet>
#include <QTimeZone>
#include <QWaitCondition>

#include <new>

#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// An in-memory file system for tests: folders with their items, and folders
// that fail with a given error. Paths need not exist on disk. Thread-safe, like
// the real backends. As the archive backend, the folders and files are paths
// inside archives (AddArchiveFolder(), and the VfsPath forms of the others).
class FakeBackend : public IVfsBackend {
public:
    struct Entry {
        QString name;
        NodeKind kind = NodeKind::Image;
        qint64 size = 0;
        int day = 1;          // modified on that day of January 2026
        bool hidden = false;  // VfsNode::hidden
    };

    // Adds folder (absolute, '/' separators) with its entries.
    void AddFolder(const QString& folder, const QList<Entry>& entries)
    {
        Add(VfsPath{folder, QString()}, entries,
            [&folder](const QString& name) { return VfsPath{JoinPath(folder, name), QString()}; });
    }

    // As the archive backend: adds a folder inside an archive ({archive, ""}
    // for its root) with its entries, which are inside the archive too.
    void AddArchiveFolder(const VfsPath& folder, const QList<Entry>& entries)
    {
        Add(folder, entries, [&folder](const QString& name) {
            return VfsPath{folder.host, JoinPath(folder.inner, name)};
        });
    }

    // A file that Read() returns; its folder is listed only if added with
    // AddFolder().
    void AddFile(const QString& path, const QByteArray& bytes)
    {
        AddFile(VfsPath{path, QString()}, bytes);
    }

    void AddFile(const VfsPath& path, const QByteArray& bytes)
    {
        const QMutexLocker lock(&mutex_);
        files_.insert(path, bytes);
    }

    // Reading path throws an exception that is not a std::exception, as a
    // library might, from now on.
    void ThrowOnRead(const QString& path)
    {
        const QMutexLocker lock(&mutex_);
        throwing_.insert(VfsPath{path, QString()});
    }

    // Listing folder throws std::bad_alloc from now on, as running out of
    // memory does.
    void ThrowOnList(const QString& folder)
    {
        const QMutexLocker lock(&mutex_);
        throwing_lists_.insert(VfsPath{folder, QString()});
    }

    // Reading path fails with kind from now on, until ClearReadError() (for
    // example VfsError::Kind::OutOfMemory, an archive's decompressor that
    // cannot be allocated).
    void SetReadError(const QString& path, VfsError::Kind kind)
    {
        const QMutexLocker lock(&mutex_);
        read_errors_.insert(VfsPath{path, QString()}, kind);
    }

    void ClearReadError(const QString& path)
    {
        const QMutexLocker lock(&mutex_);
        read_errors_.remove(VfsPath{path, QString()});
    }

    // As SetReadError(), of path inside an archive too.
    void SetReadError(const VfsPath& path, VfsError::Kind kind)
    {
        const QMutexLocker lock(&mutex_);
        read_errors_.insert(path, kind);
    }

    void ClearReadError(const VfsPath& path)
    {
        const QMutexLocker lock(&mutex_);
        read_errors_.remove(path);
    }

    // Listing folder fails with kind from now on.
    void SetError(const QString& folder, VfsError::Kind kind)
    {
        SetError(VfsPath{folder, QString()}, kind);
    }

    void SetError(const VfsPath& folder, VfsError::Kind kind)
    {
        const QMutexLocker lock(&mutex_);
        errors_.insert(folder, kind);
    }

    void ClearError(const QString& folder)
    {
        const QMutexLocker lock(&mutex_);
        errors_.remove(VfsPath{folder, QString()});
    }

    void Remove(const QString& folder)
    {
        const QMutexLocker lock(&mutex_);
        folders_.remove(VfsPath{folder, QString()});
    }

    // IsOnlyInTheCloud() is true for path from now on (a file on the file
    // system that only a cloud service has: docs/milestones/
    // M25-fixes-and-release.md), until SetLocal(path).
    void SetOnlyInTheCloud(const QString& path)
    {
        const QMutexLocker lock(&mutex_);
        in_the_cloud_.insert(VfsPath{path, QString()});
    }

    void SetLocal(const QString& path)
    {
        const QMutexLocker lock(&mutex_);
        in_the_cloud_.remove(VfsPath{path, QString()});
    }

    // Listing folder waits until Unblock(folder), to test listings that take long.
    void Block(const QString& folder)
    {
        const QMutexLocker lock(&mutex_);
        blocked_.insert(folder);
    }

    // As Block(), after letting the next passes listings of folder through.
    void BlockAfter(const QString& folder, int passes)
    {
        const QMutexLocker lock(&mutex_);
        blocked_.insert(folder);
        passes_.insert(folder, passes);
    }

    void Unblock(const QString& folder)
    {
        const QMutexLocker lock(&mutex_);
        blocked_.remove(folder);
        passes_.remove(folder);
        unblocked_.wakeAll();
    }

    VfsListing List(const VfsPath& container) override
    {
        QMutexLocker lock(&mutex_);
        while (blocked_.contains(container.host)) {
            if (passes_.value(container.host) > 0) {
                --passes_[container.host];
                break;
            }
            unblocked_.wait(&mutex_);
        }
        return ListedLocked(container);
    }

    // Names and kinds only (IVfsBackend::ListNames()): as List(), without the
    // sizes and dates, and counted with it (GetListCount()) too. Blocked
    // (Block()), it also ends once stop returns true, with nothing listed
    // (GetStoppedListings()).
    VfsListing ListNames(const VfsPath& container, const StopRequested& stop) override
    {
        QMutexLocker lock(&mutex_);
        ++names_list_count_;
        bool waiting = false;
        while (blocked_.contains(container.host)) {
            if (passes_.value(container.host) > 0) {
                --passes_[container.host];
                break;
            }
            if (stop && stop()) {
                if (waiting) {
                    --waiting_listings_;
                }
                ++stopped_listings_;
                return {};
            }
            if (!waiting) {
                waiting = true;
                ++waiting_listings_;
            }
            // Woken by Unblock(), or after 10 ms to ask stop again.
            unblocked_.wait(&mutex_, 10);
        }
        if (waiting) {
            --waiting_listings_;
        }
        VfsListing listing = ListedLocked(container);
        for (VfsNode& node : listing.nodes) {
            node.size = 0;
            node.modified = QDateTime();
        }
        return listing;
    }

    VfsData Read(const VfsPath& path, qint64 max_size) override
    {
        const QMutexLocker lock(&mutex_);
        ++read_counts_[path];
        while (blocked_reads_.contains(path)) {
            unblocked_.wait(&mutex_);
        }
        if (throwing_.contains(path)) {
            throw 42;
        }
        if (read_errors_.contains(path)) {
            return VfsData{{}, VfsError{read_errors_.value(path), path, QStringLiteral("fake")}};
        }
        if (!files_.contains(path)) {
            return VfsData{{}, VfsError{VfsError::Kind::NotFound, path, QString()}};
        }
        const QByteArray bytes = files_.value(path);
        if (bytes.size() > max_size) {
            return VfsData{{}, VfsError{VfsError::Kind::TooLarge, path, QString()}};
        }
        return VfsData{bytes, std::nullopt};
    }

    VfsData ReadHead(const VfsPath& path, qint64 size) override
    {
        QMutexLocker lock(&mutex_);
        ++head_read_counts_[path];
        head_reads_.append(path);
        while (blocked_heads_.contains(path)) {
            unblocked_.wait(&mutex_);
        }
        if (throwing_.contains(path)) {
            throw 42;
        }
        if (!files_.contains(path)) {
            return VfsData{{}, VfsError{VfsError::Kind::NotFound, path, QString()}};
        }
        return VfsData{files_.value(path).left(size), std::nullopt};
    }

    bool IsOnlyInTheCloud(const VfsPath& path) override
    {
        const QMutexLocker lock(&mutex_);
        return in_the_cloud_.contains(path);
    }

    // node, hidden, what HiddenItem() gives for its path.
    void AddHiddenItem(VfsNode node)
    {
        node.hidden = true;
        const QMutexLocker lock(&mutex_);
        hidden_items_.insert(node.path, node);
    }

    std::optional<VfsNode> HiddenItem(const VfsPath& path) override
    {
        const QMutexLocker lock(&mutex_);
        const auto found = hidden_items_.constFind(path);
        return found != hidden_items_.cend() ? std::optional(*found) : std::nullopt;
    }

    int GetListCount() const
    {
        const QMutexLocker lock(&mutex_);
        return list_count_;
    }

    // How many of the listings were of names only (ListNames()).
    int GetNamesListCount() const
    {
        const QMutexLocker lock(&mutex_);
        return names_list_count_;
    }

    // The listings of names only that wait in a blocked folder now.
    int GetWaitingListings() const
    {
        const QMutexLocker lock(&mutex_);
        return waiting_listings_;
    }

    // The listings of names only that ended in a blocked folder, stopped.
    int GetStoppedListings() const
    {
        const QMutexLocker lock(&mutex_);
        return stopped_listings_;
    }

    // How many times the file at path was read.
    int GetReadCount(const QString& path) const { return GetReadCount(VfsPath{path, QString()}); }

    int GetReadCount(const VfsPath& path) const
    {
        const QMutexLocker lock(&mutex_);
        return read_counts_.value(path);
    }

    // How many times the start of the file at path was read (ReadHead()).
    int GetHeadReadCount(const QString& path) const
    {
        return GetHeadReadCount(VfsPath{path, QString()});
    }

    int GetHeadReadCount(const VfsPath& path) const
    {
        const QMutexLocker lock(&mutex_);
        return head_read_counts_.value(path);
    }

    // The files whose starts were read (ReadHead()), in the order they were.
    QList<VfsPath> GetHeadReads() const
    {
        const QMutexLocker lock(&mutex_);
        return head_reads_;
    }

    // Reading the start of the file at path waits until UnblockHeadRead().
    void BlockHeadRead(const VfsPath& path)
    {
        const QMutexLocker lock(&mutex_);
        blocked_heads_.insert(path);
    }

    void UnblockHeadRead(const VfsPath& path)
    {
        const QMutexLocker lock(&mutex_);
        blocked_heads_.remove(path);
        unblocked_.wakeAll();
    }

    // Reading the file at path (Read()) waits until UnblockRead().
    void BlockRead(const VfsPath& path)
    {
        const QMutexLocker lock(&mutex_);
        blocked_reads_.insert(path);
    }

    void UnblockRead(const VfsPath& path)
    {
        const QMutexLocker lock(&mutex_);
        blocked_reads_.remove(path);
        unblocked_.wakeAll();
    }

private:
    template <typename PathOf>
    void Add(const VfsPath& folder, const QList<Entry>& entries, const PathOf& path_of)
    {
        QList<VfsNode> nodes;
        for (const Entry& entry : entries) {
            VfsNode node;
            node.path = path_of(entry.name);
            node.name = entry.name;
            node.kind = entry.kind;
            node.size = entry.size;
            node.modified = QDateTime(QDate(2026, 1, entry.day), QTime(12, 0), QTimeZone::UTC);
            node.hidden = entry.hidden;
            nodes.append(node);
        }
        const QMutexLocker lock(&mutex_);
        folders_.insert(folder, nodes);
        errors_.remove(folder);
    }

    // With mutex_ held: the listing of container, counted.
    VfsListing ListedLocked(const VfsPath& container)
    {
        ++list_count_;
        if (throwing_lists_.contains(container)) {
            throw std::bad_alloc();
        }
        if (errors_.contains(container)) {
            return VfsListing{
                {}, VfsError{errors_.value(container), container, QStringLiteral("fake")}};
        }
        if (!folders_.contains(container)) {
            return VfsListing{{}, VfsError{VfsError::Kind::NotFound, container, QString()}};
        }
        return VfsListing{folders_.value(container), std::nullopt};
    }

    mutable QMutex mutex_;
    QHash<VfsPath, QList<VfsNode>> folders_;
    QHash<VfsPath, VfsError::Kind> errors_;
    QHash<VfsPath, VfsError::Kind> read_errors_;
    QHash<VfsPath, QByteArray> files_;
    QSet<VfsPath> throwing_;
    QSet<VfsPath> throwing_lists_;
    QSet<VfsPath> in_the_cloud_;
    QHash<VfsPath, VfsNode> hidden_items_;  // AddHiddenItem()
    QSet<QString> blocked_;
    QHash<QString, int> passes_;  // listings let through before blocking
    QWaitCondition unblocked_;
    int list_count_ = 0;
    int names_list_count_ = 0;
    int waiting_listings_ = 0;
    int stopped_listings_ = 0;
    QHash<VfsPath, int> read_counts_;
    QHash<VfsPath, int> head_read_counts_;
    QList<VfsPath> head_reads_;
    QSet<VfsPath> blocked_heads_;
    QSet<VfsPath> blocked_reads_;
};

}  // namespace tsuzuku
