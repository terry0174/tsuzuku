#pragma once

#include <QElapsedTimer>
#include <QHash>
#include <QList>
#include <QObject>
#include <QStringList>
#include <QThreadPool>
#include <QTimer>

#include <atomic>
#include <memory>
#include <optional>

#include "vfs/Vfs.h"

namespace tsuzuku {

// Whether folders hold images of their own (Vfs::HoldsImages()), looked into
// in the background, for the search to leave out the folders without images
// (docs/milestones/M29-search-covers-sort.md, M29-01): the folders whose items
// the search has not listed, the location's own folders and those below the
// levels a search of the subfolders walks. Only those asked for: the folders
// a search matches. One at a time, in the order asked for; what was found is
// kept until forgotten.
class FolderImagesCheck : public QObject {
    Q_OBJECT

public:
    // Checked() at most this often while looking into folders.
    static constexpr int kBatchMs = 200;

    // vfs must outlive this object.
    explicit FolderImagesCheck(Vfs& vfs, QObject* parent = nullptr);
    ~FolderImagesCheck() override;  // stops and waits for the folder looked into

    // Whether folder holds images of its own: nothing until looked into.
    std::optional<bool> Get(const VfsPath& folder) const;
    // What Get() says of folder is to be looked into again (Recheck()).
    bool IsStale(const VfsPath& folder) const;
    // Looks into those of folders not known yet, or stale, in this order, in
    // place of those asked for before and not looked into yet; the one being
    // looked into goes on.
    void Request(const QList<VfsPath>& folders);
    // Folders are being looked into, or wait for it.
    bool IsLooking() const { return looking_.has_value() || !queue_.isEmpty(); }
    // Forgets what was found, and what was asked for.
    void Clear();
    // The folders on the disk at hosts and directly in them (a file
    // operation changed their items; and those inside archives there), or
    // every folder known (RecheckAll(): F5, the hidden items shown or not),
    // to be looked into again when asked for: what was found is kept
    // meanwhile, stale (IsStale()), so that a search does not lose them
    // while they are. Checked() at once when there are any, for the search
    // to ask for them.
    void Recheck(const QStringList& hosts);
    void RecheckAll();

    // Checked() at most every ms from now on (kBatchMs; 0 in tests: after
    // every folder).
    void SetBatchInterval(int ms) { batch_ms_ = ms; }
    // For tests: waits until the folder being looked into is. Its result
    // arrives with the next pass of the event loop.
    void WaitForBackground();

signals:
    // Folders were looked into: Get() knows them. At once when none is left
    // to look into (IsLooking() false), else at most every kBatchMs. Also
    // when folders are to be looked into again (Recheck()).
    void Checked();

private:
    // The next folder of the queue looked into, unless one is.
    void LookIntoNext();
    void OnLookedInto(const std::shared_ptr<std::atomic<bool>>& stopped, const VfsPath& folder,
                      std::optional<bool> holds);

    // What was found of a folder.
    struct Known {
        bool holds = false;
        bool stale = false;  // to be looked into again
    };

    Vfs& vfs_;
    QThreadPool pool_;
    QHash<VfsPath, Known> known_;
    QList<VfsPath> queue_;
    std::optional<VfsPath> looking_;
    // looking_ changed meanwhile (Recheck(), RecheckAll()): what is found is
    // stale (docs/milestones/M31-bug-fixes.md).
    bool looking_changed_ = false;
    // Set to drop what is being looked into (Clear()); a new one for the next.
    std::shared_ptr<std::atomic<bool>> stopped_ = std::make_shared<std::atomic<bool>>(false);
    QTimer batch_timer_;
    QElapsedTimer since_checked_;
    int batch_ms_ = kBatchMs;
};

}  // namespace tsuzuku
