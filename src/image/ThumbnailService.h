#pragma once

#include <QCache>
#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QHashFunctions>
#include <QImage>
#include <QList>
#include <QObject>
#include <QSize>
#include <QStringList>

#include <memory>
#include <optional>

#include "diagnostics/LoadError.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

class ImageLoader;
class TaskScheduler;
class Vfs;

// The thumbnail of an item, or why there is none.
struct Thumbnail {
    // Fits the box it was made for (FitWithin); null when it failed, or when
    // a folder has no cover.
    QImage image;
    std::optional<LoadError> error;  // why it failed; for a folder, why its cover did
    QStringList warnings;            // for example a truncated file, shown in part
    VfsPath cover;                   // a folder's: the image it shows or failed to; empty otherwise
};

// Makes the thumbnails of the thumbnail view (docs/milestones/M5-thumbnails.md,
// 產生一張縮圖的流程): images scaled down to fit a box, and folders by their
// cover (Vfs::FindCover). The files are read on the reading threads of the
// TaskScheduler, in the order asked for; then decoded on its decoding threads.
// The results stay in memory, keyed by the item's path, size and date and the
// box, so that a changed file gets a new thumbnail; past a limit the least
// recently used are dropped. Failures are kept too: a broken file is not read
// again when it scrolls back into view. Use it from the main thread.
class ThumbnailService : public QObject {
    Q_OBJECT

public:
    // About a thousand thumbnails of 200 pixels at a screen scale of 150%.
    static constexpr qint64 kDefaultCacheBytes = qint64(256) << 20;

    // The tasks use vfs, loader and scheduler: the scheduler, which waits
    // for its tasks when destroyed, must go before vfs and loader.
    ThumbnailService(Vfs& vfs, const ImageLoader& loader, TaskScheduler& scheduler,
                     qint64 max_cache_bytes = kDefaultCacheBytes, QObject* parent = nullptr);

    // Cancels the jobs; the results of those still running are dropped.
    ~ThumbnailService() override;

    // Asks for the thumbnails of nodes, in this order, for a box of box
    // pixels; other kinds than images and folders are skipped. Replaces the
    // previous request: the jobs that have not started are dropped, then
    // queued again in the new order if still asked for; jobs that started
    // finish. Items done already are skipped.
    void Request(const QList<VfsNode>& nodes, QSize box);

    // The thumbnail of node for box once made, or failed; nothing until then.
    std::optional<Thumbnail> Find(const VfsNode& node, QSize box);

    // Drops the thumbnails of nodes, for every box (refreshing makes them again).
    void Forget(const QList<VfsNode>& nodes);

    // The jobs not finished, and whether the one for node has started (tests).
    int GetJobCount() const { return static_cast<int>(jobs_.size()); }
    bool IsStarted(const VfsNode& node, QSize box) const;

signals:
    // The thumbnail of the item at path was made, or failed.
    void ThumbnailChanged(const tsuzuku::VfsPath& path);

private:
    struct Key {
        VfsPath path;
        qint64 size = 0;
        QDateTime modified;
        QSize box;

        friend bool operator==(const Key&, const Key&) = default;
        friend size_t qHash(const Key& key, size_t seed = 0)
        {
            return qHashMulti(seed, key.path.host, key.path.inner, key.size, key.modified,
                              key.box.width(), key.box.height());
        }
    };
    struct Job;
    struct Result;
    struct Receiver;

    // What the thumbnails of a batch (until no job is left) took, for the log.
    struct Statistics {
        int made = 0;
        int failed = 0;
        int without_cover = 0;
        double read_ms = 0.0;
        double decode_ms = 0.0;
        double scale_ms = 0.0;
        QElapsedTimer timer;  // since the batch's first job
    };

    static Key KeyFor(const VfsNode& node, QSize box);
    void Start(const VfsNode& node, const Key& key);
    // Hands a job's result to the service, if it still exists. Any thread.
    static void Post(const std::shared_ptr<Receiver>& receiver, const Key& key,
                     const std::shared_ptr<Job>& job, Result result);
    void OnJobDone(const Key& key, const std::shared_ptr<Job>& job, Result result);

    Vfs& vfs_;
    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    QCache<Key, Thumbnail> cache_;
    QHash<Key, std::shared_ptr<Job>> jobs_;
    std::shared_ptr<Receiver> receiver_;
    Statistics statistics_;
};

}  // namespace tsuzuku
