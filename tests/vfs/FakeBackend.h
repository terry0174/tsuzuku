#pragma once

#include <QHash>
#include <QMutex>
#include <QSet>
#include <QTimeZone>
#include <QWaitCondition>

#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// An in-memory file system for tests: folders with their items, and folders
// that fail with a given error. Paths need not exist on disk. Thread-safe, like
// the real backends.
class FakeBackend : public IVfsBackend {
public:
    struct Entry {
        QString name;
        NodeKind kind = NodeKind::Image;
        qint64 size = 0;
        int day = 1;  // modified on that day of January 2026
    };

    // Adds folder (absolute, '/' separators) with its entries.
    void AddFolder(const QString& folder, const QList<Entry>& entries)
    {
        QList<VfsNode> nodes;
        for (const Entry& entry : entries) {
            VfsNode node;
            node.path = VfsPath{JoinPath(folder, entry.name), QString()};
            node.name = entry.name;
            node.kind = entry.kind;
            node.size = entry.size;
            node.modified = QDateTime(QDate(2026, 1, entry.day), QTime(12, 0), QTimeZone::UTC);
            nodes.append(node);
        }
        const QMutexLocker lock(&mutex_);
        folders_.insert(folder, nodes);
        errors_.remove(folder);
    }

    // A file that Read() returns; its folder is listed only if added with
    // AddFolder().
    void AddFile(const QString& path, const QByteArray& bytes)
    {
        const QMutexLocker lock(&mutex_);
        files_.insert(path, bytes);
    }

    // Reading path throws an exception that is not a std::exception, as a
    // library might, from now on.
    void ThrowOnRead(const QString& path)
    {
        const QMutexLocker lock(&mutex_);
        throwing_.insert(path);
    }

    // Listing folder fails with kind from now on.
    void SetError(const QString& folder, VfsError::Kind kind)
    {
        const QMutexLocker lock(&mutex_);
        errors_.insert(folder, kind);
    }

    void Remove(const QString& folder)
    {
        const QMutexLocker lock(&mutex_);
        folders_.remove(folder);
    }

    // Listing folder waits until Unblock(folder), to test listings that take long.
    void Block(const QString& folder)
    {
        const QMutexLocker lock(&mutex_);
        blocked_.insert(folder);
    }

    void Unblock(const QString& folder)
    {
        const QMutexLocker lock(&mutex_);
        blocked_.remove(folder);
        unblocked_.wakeAll();
    }

    VfsListing List(const VfsPath& container) override
    {
        QMutexLocker lock(&mutex_);
        while (blocked_.contains(container.host)) {
            unblocked_.wait(&mutex_);
        }
        ++list_count_;
        if (errors_.contains(container.host)) {
            return VfsListing{
                {}, VfsError{errors_.value(container.host), container, QStringLiteral("fake")}};
        }
        if (!folders_.contains(container.host)) {
            return VfsListing{{}, VfsError{VfsError::Kind::NotFound, container, QString()}};
        }
        return VfsListing{folders_.value(container.host), std::nullopt};
    }

    VfsData Read(const VfsPath& path, qint64 max_size) override
    {
        const QMutexLocker lock(&mutex_);
        ++read_counts_[path.host];
        if (throwing_.contains(path.host)) {
            throw 42;
        }
        if (!files_.contains(path.host)) {
            return VfsData{{}, VfsError{VfsError::Kind::NotFound, path, QString()}};
        }
        const QByteArray bytes = files_.value(path.host);
        if (bytes.size() > max_size) {
            return VfsData{{}, VfsError{VfsError::Kind::TooLarge, path, QString()}};
        }
        return VfsData{bytes, std::nullopt};
    }

    int GetListCount() const
    {
        const QMutexLocker lock(&mutex_);
        return list_count_;
    }

    // How many times the file at path was read.
    int GetReadCount(const QString& path) const
    {
        const QMutexLocker lock(&mutex_);
        return read_counts_.value(path);
    }

private:
    mutable QMutex mutex_;
    QHash<QString, QList<VfsNode>> folders_;
    QHash<QString, VfsError::Kind> errors_;
    QHash<QString, QByteArray> files_;
    QSet<QString> throwing_;
    QSet<QString> blocked_;
    QWaitCondition unblocked_;
    int list_count_ = 0;
    QHash<QString, int> read_counts_;
};

}  // namespace tsuzuku
