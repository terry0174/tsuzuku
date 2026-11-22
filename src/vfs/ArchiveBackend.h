#pragma once

#include <QList>
#include <QMutex>
#include <QString>
#include <QTimer>

#include <chrono>
#include <memory>

#include "archive/ArchiveReader.h"
#include "vfs/IVfsBackend.h"

namespace tsuzuku {

// Archives as folders (docs/project_plan.md, 後端與 Vfs): the paths in an archive
// become a tree of folders, so that the folders inside can be entered like
// any other (docs/milestones/M9-zip-cbz.md, 壓縮檔內的資料夾). The host of a path
// is the archive; its inner part is the path in the archive, "" for the root.
//
// The archives opened most recently stay open with their trees, so that
// turning pages and making thumbnails do not read the central directory
// each time; an archive whose size or date changed is opened again. Archives
// not used for a while are closed (by a timer of the thread that made the
// backend), so that they do not hold their drive. Thread-safe: one archive is
// read by one thread at a time, different archives at the same time.
class ArchiveBackend : public IVfsBackend {
public:
    static constexpr int kDefaultMaxOpen = 8;
    static constexpr std::chrono::milliseconds kDefaultMaxIdle{10'000};

    explicit ArchiveBackend(const ArchiveOptions& options = {}, int max_open = kDefaultMaxOpen,
                            std::chrono::milliseconds max_idle = kDefaultMaxIdle);
    ~ArchiveBackend() override;
    ArchiveBackend(const ArchiveBackend&) = delete;
    ArchiveBackend& operator=(const ArchiveBackend&) = delete;

    VfsListing List(const VfsPath& container) override;
    VfsData Read(const VfsPath& path, qint64 max_size) override;
    VfsData ReadHead(const VfsPath& path, qint64 size) override;

    // How names that are not UTF-8 are decoded. The open archives are closed:
    // their names, and so their paths, may change.
    void SetOptions(const ArchiveOptions& options);
    ArchiveOptions GetOptions() const;

    // Closes the archives not used for longer than max_idle (the timer calls
    // it); archives being read stay open.
    void CloseIdle();

    // How many archives are open, for tests.
    int GetOpenCount() const;

private:
    struct Archive;

    // The archive at host, opened or from the open ones; nothing, with the
    // reason in *error, when it cannot be read.
    std::shared_ptr<Archive> Get(const QString& host, VfsError* error);

    // Read() (size: the most it may have), or ReadHead() (size: how much of
    // its start) when head.
    VfsData ReadEntry(const VfsPath& path, qint64 size, bool head);

    ArchiveOptions options_;
    quint64 options_generation_ = 0;  // counts SetOptions()
    const int max_open_;
    const std::chrono::milliseconds max_idle_;
    // Guards options_, options_generation_, open_ and the archives' last use.
    mutable QMutex mutex_;
    QList<std::shared_ptr<Archive>> open_;  // the most recently used first
    QTimer idle_timer_;
};

}  // namespace tsuzuku
