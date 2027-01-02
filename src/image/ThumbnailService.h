#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QHashFunctions>
#include <QImage>
#include <QList>
#include <QObject>
#include <QSet>
#include <QSize>
#include <QStringList>

#include <deque>
#include <exception>
#include <functional>
#include <memory>
#include <optional>

#include "diagnostics/LoadError.h"
#include "utils/TaskScheduler.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

class ImageLoader;
class Vfs;

// The thumbnail of an item, or why there is none.
struct Thumbnail {
    // Fits the box it was made for (FitWithin); null when it failed, or when
    // a folder has no cover.
    QImage image;
    std::optional<LoadError> error;  // why it failed; for a folder, why its cover did
    QStringList warnings;            // for example a truncated file, shown in part
    VfsPath cover;  // a folder's or archive's: the image it shows or failed to; empty otherwise
    // The size of the image shown (the item, or a folder's cover) in the
    // file, upright: not the thumbnail's. Empty when it failed.
    QSize image_size;
    // Not read, because reading it would download a file only in the cloud
    // (docs/milestones/M25-fixes-and-release.md): the image, an archive, or
    // what a folder's cover is in. No image, and no error.
    bool only_in_the_cloud = false;
};

// A thumbnail asked for: of node, for a box of box pixels.
struct ThumbnailRequest {
    VfsNode node;
    QSize box;
};

// Makes the thumbnails of the thumbnail view (docs/milestones/M5-thumbnails.md,
// 產生一張縮圖的流程): images scaled down to fit a box, and folders by their
// cover (Vfs::FindCover). The files are read on the reading threads of the
// TaskScheduler, in the order asked for; then decoded on its decoding threads.
// The results stay in memory, keyed by the item's path, size and date and the
// box, so that a changed file gets a new thumbnail. Past a limit, those not
// asked for go first, the least recently used first, then those asked for
// ahead of the screen, the farthest first; those on the screen stay, past the
// limit if they must (docs/milestones/M32-performance-settings.md, IMP 的觀察
// 1). Failures are kept too: a broken file is not read again when it scrolls
// back into view. Use it from the main thread.
class ThumbnailService : public QObject {
    Q_OBJECT

public:
    // cache.thumbnail_memory_limit_mb unless set: about 550 thumbnails of 200
    // pixels at a screen scale of 150% (256 MB until M8).
    static constexpr qint64 kDefaultCacheBytes = qint64(128) << 20;

    // The tasks use vfs, loader and scheduler: the scheduler, which waits
    // for its tasks when destroyed, must go before vfs and loader.
    ThumbnailService(Vfs& vfs, const ImageLoader& loader, TaskScheduler& scheduler,
                     qint64 max_cache_bytes = kDefaultCacheBytes, QObject* parent = nullptr);

    // Cancels the jobs; the results of those still running are dropped.
    ~ThumbnailService() override;

    // Where the job for a thumbnail is.
    enum class JobStage {
        None,      // no job: made already, or not asked for
        Queued,    // waiting for a reading thread
        Reading,   // listing a folder for its cover, or reading the file
        Read,      // the file read, waiting for a decoding thread
        Decoding,  // decoding and scaling down
    };

    // Asks for the thumbnails of nodes, in this order, for a box of box
    // pixels; other kinds than images and folders are skipped. Replaces the
    // previous request: the jobs no longer asked for are dropped unless they
    // are decoding, so that what scrolled away does not keep files in memory
    // ahead of what is in view; the jobs still asked for keep their place,
    // except those still queued, which are queued again in the new order.
    // Items done already are skipped. The first in_view of them (all when
    // negative) are on the screen: made and kept whatever they take; those
    // after them, ahead of the screen, only while they fit with those before
    // them (one that would not would only push out what is nearer).
    void Request(const QList<VfsNode>& nodes, QSize box, int in_view = -1);
    // As above, each for its own box: the double page's slider thumbnails
    // ask for a wide page alone larger than the pages side by side, which
    // share the thumbnail mode's (docs/milestones/M13-double-page.md).
    void Request(const QList<ThumbnailRequest>& requests, int in_view = -1);

    // The thumbnail of node for box once made, or failed; null until then.
    // The cache owns it: it stays valid until the service changes the cache
    // (a result arrives, Request(), Forget()), so copy what has to be kept.
    const Thumbnail* Find(const VfsNode& node, QSize box);

    // Whether node can have a thumbnail: images, and folders and archives by
    // their cover. An archive that cannot be opened fails with the reason (its
    // path is the archive's); one whose cover cannot be read, as a folder does.
    static bool HasThumbnail(const VfsNode& node)
    {
        return node.kind == NodeKind::Image || node.IsContainer();
    }

    // Makes the thumbnails of the nodes not made yet as well, after all that
    // Request() asks for (TaskScheduler::Priority::Background), to find those
    // that fail (the error list, docs/milestones/M10-progress-diagnostics.md):
    // the failures are kept and signalled as any are, and those kept already
    // are signalled again (their errors may have gone with another location);
    // a thumbnail made is kept only where it fits without pushing others out,
    // and remembered as checked. A few at a time (kCheckJobsPerThread): the
    // files read wait in memory to be decoded. Request() does not drop these
    // jobs, and takes over those it asks for, which are then its own; another
    // Check() replaces them, CancelCheck() drops them, and the check no
    // longer waits for the nodes Forget() drops. CheckProgress() tells how
    // many of the nodes that can have a thumbnail are done.
    void Check(const QList<VfsNode>& nodes, QSize box);
    void CancelCheck();
    // A check waits for some of its nodes.
    bool IsChecking() const { return !checking_.isEmpty(); }

    // Drops the thumbnails of nodes for every box, and their jobs, which
    // would keep what they make from the files as they were: refreshing
    // makes them again. A check no longer waits for them (CheckProgress()).
    void Forget(const QList<VfsNode>& nodes);

    // How much memory the kept thumbnails may take
    // (cache.thumbnail_memory_limit_mb), but for those on the screen; a
    // smaller limit drops at once what goes first (above).
    void SetMaxCacheBytes(qint64 bytes);
    // The order of the names a cover is the first of (viewer.sort.natural,
    // Vfs::FindCover()), for the jobs started from now on. Changed, the
    // covers made (and failed) in the other order are forgotten: found again
    // when asked for. The jobs running are the caller's to forget (Forget()).
    void SetNumbersByValue(bool numbers_by_value);
    // Memory low (MemoryWatch; docs/milestones/M19-linux-cross-platform.md,
    // 系統記憶體不足時): the thumbnails not asked for by the last Request()
    // (out of view) go, at once and at each request until it is not low,
    // and those made out of view are not kept; failures, which take little
    // room, stay.
    void SetLowMemory(bool low);
    qint64 GetMaxCacheBytes() const { return max_cache_bytes_; }
    // How much memory the kept thumbnails take (the debug overlay).
    qint64 GetCacheBytes() const { return cache_bytes_; }

    // The jobs not finished, and where the one for node is (tests).
    int GetJobCount() const { return static_cast<int>(jobs_.size()); }
    JobStage GetJobStage(const VfsNode& node, QSize box) const;

    // Drops the thumbnails that failed for reason, the view told
    // (ThumbnailChanged()), to be made again when asked for: those too large
    // once the pixel limit is raised (docs/milestones/M24-core-fixes.md).
    void ForgetFailures(LoadError::Reason reason);
    // Drops the thumbnails not made because their files were only in the
    // cloud (Thumbnail::only_in_the_cloud), the view told, to be made when
    // asked for again: those opened meanwhile, and so downloaded, are
    // (docs/milestones/M25-fixes-and-release.md).
    void ForgetOnlyInTheCloud();
    // Drops the thumbnails that failed because their files could not be read
    // then (not found, access denied, a read that failed, as a network drive
    // that did not answer for a moment), the view told, to be made again when
    // asked for: a file put back from the Recycle Bin has its size and date,
    // the same key (docs/milestones/M29-search-covers-sort.md, M29-13;
    // M33.5-bug-fixes.md). The thumbnails view drops them as the location
    // changes: kept for a visit.
    void ForgetUnreadable();
    // Drops the failure kept for path, for every box, the view told: its
    // page was shown since (M29-13). Nothing when none is kept.
    void ForgetFailure(const VfsPath& path);

signals:
    // A thumbnail not made: a file operation held off what it is in
    // (VfsError::Kind::Busy; docs/milestones/M25-fixes-and-release.md).
    // Nothing is kept: to be asked for again a moment later.
    void ThumbnailHeldOff(const tsuzuku::VfsPath& path);
    // The thumbnail of the item at path was made, or failed.
    void ThumbnailChanged(const tsuzuku::VfsPath& path);
    // done of the total nodes of the check (Check()) are made or failed.
    void CheckProgress(int done, int total);

private:
    // The jobs of a check at a time, for each reading and decoding thread.
    static constexpr int kCheckJobsPerThread = 2;

    struct Key {
        VfsPath path;
        qint64 size = 0;
        QDateTime modified;
        QSize box;

        friend bool operator==(const Key&, const Key&) = default;
        friend size_t qHash(const Key& key, size_t seed = 0)
        {
            return qHashMulti(seed, key.path, key.size, key.modified, key.box.width(),
                              key.box.height());
        }
    };
    // A thumbnail kept: what it takes, and when it was last used (a count
    // of the uses), so that the least recently used of those not asked for
    // go first. Shared: where it is stays the same as the cache changes.
    struct Entry {
        std::shared_ptr<const Thumbnail> thumbnail;
        qint64 cost = 0;
        quint64 used = 0;
    };
    struct Job;
    struct Result;
    struct Receiver;

    // What the thumbnails of a batch (until no job is left) took, for the log.
    struct Statistics {
        int made = 0;
        int failed = 0;
        int without_cover = 0;
        int only_in_the_cloud = 0;
        double read_ms = 0.0;
        double decode_ms = 0.0;
        double scale_ms = 0.0;
        QElapsedTimer timer;  // since the batch's first job
    };

    static Key KeyFor(const VfsNode& node, QSize box);
    // The thumbnail kept for key, without making it the most recently used;
    // null when none is.
    const Thumbnail* Peek(const Key& key) const;
    // Keeps thumbnail for key, in place of the one before, then drops what
    // goes first while the thumbnails take more than the limit (Trim()).
    void Keep(const Key& key, Thumbnail thumbnail, qint64 cost);
    // Drops the thumbnail kept for key; false when none was.
    bool Drop(const Key& key);
    // Drops what goes first (the class comment) until the thumbnails take no
    // more than the limit, or only those on the screen are left.
    void Trim();
    // What a thumbnail not made yet for box should take: as much of its box
    // as those kept fill theirs, on average (a portrait page about two
    // thirds of a square box); all of it when none is kept yet.
    qint64 EstimateCost(QSize box) const;
    void Start(const VfsNode& node, const Key& key,
               TaskScheduler::Priority priority = TaskScheduler::Priority::Thumbnail);
    // Hands a job's result to the service, if it still exists. Any thread.
    static void Post(const std::shared_ptr<Receiver>& receiver, const Key& key,
                     const std::shared_ptr<Job>& job, Result result);
    // Drops the failures kept which says, of path only when given, the view
    // told.
    void ForgetFailuresIf(const std::function<bool(const LoadError&)>& which,
                          const VfsPath* path = nullptr);
    // Hands over a failure from an exception in a task (null when it was not
    // a std::exception), so that the job ends. Never throws.
    static void PostFailure(const std::shared_ptr<Receiver>& receiver, const Key& key,
                            const std::shared_ptr<Job>& job, const VfsPath& path,
                            LoadError::Stage stage, const std::exception* exception) noexcept;
    void OnJobDone(const Key& key, const std::shared_ptr<Job>& job, Result result);
    // Starts the jobs of the check, up to the limit.
    void StartChecks();
    // Drops the thumbnails made that the last Request() did not ask for.
    void DropOutOfView();
    // Logs the statistics of the batch and starts a new one when no job is left.
    void FinishBatchIfIdle();

    Vfs& vfs_;
    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    qint64 max_cache_bytes_;
    QHash<Key, Entry> cache_;
    qint64 cache_bytes_ = 0;  // what the thumbnails in cache_ take
    quint64 uses_ = 0;        // Entry::used
    // Of the thumbnails kept with an image: their images' bytes, and their
    // boxes' at 4 bytes a pixel (EstimateCost()).
    qint64 image_bytes_ = 0;
    qint64 box_bytes_ = 0;
    QHash<Key, std::shared_ptr<Job>> jobs_;
    QHash<Key, VfsNode> checking_;  // the check waits for these
    std::deque<Key> check_queue_;   // those to start, in order; some may be done
    QSet<Key> checked_;             // made by a check, not kept: fine
    QSet<Key> failed_;              // the failures kept, maybe dropped from the cache since
    // Of those, the failures for memory running out: kept while in view only
    // (docs/milestones/M18.5-memory.md, 工作項目 6).
    QSet<Key> out_of_memory_;
    // The thumbnails kept that are only in the cloud (ForgetOnlyInTheCloud()),
    // maybe dropped from the cache since.
    QSet<Key> in_the_cloud_;
    // By the last Request(), and where in its order: the first in_view_ are
    // on the screen, the others ahead of it.
    QHash<Key, int> wanted_;
    int in_view_ = 0;
    bool low_memory_ = false;
    bool numbers_by_value_ = true;  // SetNumbersByValue()
    int check_done_ = 0;
    int check_total_ = 0;
    std::shared_ptr<Receiver> receiver_;
    Statistics statistics_;
};

}  // namespace tsuzuku
