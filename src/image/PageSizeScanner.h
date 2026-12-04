#pragma once

#include <QDateTime>
#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>

#include <memory>

#include "core/PagePairing.h"
#include "utils/TaskScheduler.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

class ImageLoader;

// Reads the headers of a book's pages in the background, for the double page
// (docs/milestones/M13-double-page.md, 讀取頁面的尺寸): their starts only
// (ImageLoader::ReadHeader()), in one task at a time on the read threads, at
// the background priority, after the pages shown and preloaded. The page
// shown and those around it first, then the others from the first page; the
// results come in batches of a task each, of up to kBatchPages pages or about
// kBatchMs. What was read stays known for the run of the program, by path,
// size and modification time: a book opened again needs no reading. A file
// that could not be read is read again at the next Scan() (M24). A page only
// in the cloud is not read, which would download it, but taken as one that
// could not be (docs/milestones/M25-fixes-and-release.md).
class PageSizeScanner : public QObject {
    Q_OBJECT

public:
    static constexpr int kBatchPages = 16;
    static constexpr int kBatchMs = 100;
    // Around the page shown: read first.
    static constexpr int kPagesAfter = 8;
    static constexpr int kPagesBefore = 2;

    // The loader and the scheduler must outlive the scanner's tasks (destroy
    // the scheduler first).
    PageSizeScanner(const ImageLoader& loader, TaskScheduler& scheduler, QObject* parent = nullptr);
    ~PageSizeScanner() override;
    PageSizeScanner(const PageSizeScanner&) = delete;
    PageSizeScanner& operator=(const PageSizeScanner&) = delete;

    // Starts reading the headers of pages, those around near first; those
    // known already are known at once, and when all are, nothing is read and
    // no signal comes. Stops reading the pages of the Scan() before.
    // animated_too: whether each page is an animation is wanted too (the
    // double page shows animations alone): pages read without it are read
    // again.
    void Scan(const QList<VfsNode>& pages, int near, bool animated_too);
    // Stops reading; what was read stays known.
    void Stop();
    // As Stop(), and the pages of the last Scan() are none: another book was
    // listed while no page is shown (the thumbnail mode). What was read stays
    // known for the next Scan().
    void Forget();
    bool IsScanning() const;
    // What page is, as it was loaded: known so from now on, in place of what
    // its header says or will say (an animation by its header's flag, of one
    // frame; docs/milestones/M24-core-fixes.md, 3.6).
    void Learn(const VfsNode& page, const PageShape& shape);

    // The pages of the last Scan(), in their order: an empty size for those
    // not read yet or that cannot be read (taken as upright).
    const QList<PageShape>& GetShapes() const { return shapes_; }
    // How many of them have been read, whether they could be or not.
    int GetReadCount() const { return read_count_; }

signals:
    // More headers were read: GetShapes() has them.
    void ShapesRead();
    // Every page's header has been read.
    void Finished();

private:
    struct Receiver;
    // A page read: its index in pages_ and its shape.
    struct Result {
        int index = 0;
        PageShape shape;
        // Read, or damaged: known from now on. Not when it could not be read
        // (not there, a network drive gone for a moment, memory running
        // out), read again at the next Scan() (docs/milestones/
        // M24-core-fixes.md, 3.5).
        bool keep = true;
    };
    // What was read of a file.
    struct Key {
        VfsPath path;
        qint64 size = 0;
        QDateTime modified;
        friend bool operator==(const Key&, const Key&) = default;
        friend size_t qHash(const Key& key, size_t seed = 0)
        {
            return qHashMulti(seed, key.path, key.size, key.modified);
        }
    };
    struct Known {
        PageShape shape;
        bool animated_known = false;  // read with animated_too, or loaded
        bool loaded = false;          // Learn(): what its header says does not replace it
    };

    static Key KeyOf(const VfsNode& page);
    // The order to read count pages in, around near first.
    static QList<int> ReadOrder(int count, int near);
    // Queues the task that reads the next batch.
    void ReadNext();
    void OnBatchRead(quint64 generation, const QList<Result>& results);

    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::shared_ptr<Receiver> receiver_;
    QHash<Key, Known> known_;
    QList<VfsNode> pages_;
    QList<PageShape> shapes_;
    QList<int> unread_;   // the indices of the pages to read, in order
    qsizetype next_ = 0;  // in unread_
    int read_count_ = 0;
    bool animated_too_ = false;
    quint64 generation_ = 0;  // counts Scan() and Stop(): results of others are dropped
    TaskTokenPtr token_;      // of the task reading
    QElapsedTimer timer_;     // since Scan()
};

}  // namespace tsuzuku
