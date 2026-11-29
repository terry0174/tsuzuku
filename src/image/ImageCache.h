#pragma once

#include <QDateTime>
#include <QHash>
#include <QHashFunctions>
#include <QList>
#include <QSet>

#include <atomic>
#include <list>
#include <memory>
#include <optional>

#include "image/AnimationFrames.h"
#include "image/PageLoader.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// The pages of the preview mode kept in memory (docs/milestones/
// M8-cache-and-timing.md, 快取的內容、快取的釋放): each as it is drawn, the
// image scaled down for the screen, or the whole image when it is shown at
// 100% or more, with what was learned loading it; failures too. Keyed by the
// file's path, size and date, so that a changed file is read again. Past the
// limit the pages used least recently go, except those kept: the pages
// preloaded around the page shown go after the others, the farthest first,
// and only the pages shown stay even past it (docs/milestones/
// M18.5-memory.md, 工作項目 5). The frames of animations are kept with their
// pages, counted with them, and go first (docs/milestones/M12-animation.md,
// 記憶體與快取). Use it from one thread (the main thread); the pages let go
// all at once (Retain(), Clear()) are freed on another (M18.5-R3, M19.5).
class ImageCache {
public:
    // cache.memory_limit_mb, as the settings have it unless changed.
    static constexpr qint64 kDefaultMaxBytes = qint64(256) << 20;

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
    // The key of the page of node, as listed.
    static Key KeyFor(const VfsNode& node);
    // What a page takes: its images, an animation's file (LoadedImage::file),
    // and a little for the rest.
    static qint64 BytesOf(const LoadedPage& page);
    // What another page of the book is taken to take, from page (the pages
    // of a book are alike): BytesOf() without an animation's file, which is
    // page's own.
    static qint64 EstimateOf(const LoadedPage& page);

    explicit ImageCache(qint64 max_bytes = kDefaultMaxBytes);

    // Keeps page for key in place of what was kept for it, as the most
    // recently used; then the pages used least recently go while past the
    // limit. A failure is kept only when the file itself is at fault
    // (IsLasting()); otherwise what was kept for key goes.
    void Insert(const Key& key, LoadedPage page);
    // Whether a page that failed so fails again however often it is read:
    // the decoder's verdict on the file (corrupt, an unknown or unsupported
    // format, more pixels than the limit), not a reading error or memory
    // running out, which may pass.
    static bool IsLasting(const LoadError& error);
    // The page kept for key, now the most recently used; null when there is
    // none. Valid until the cache changes: copy what has to be kept.
    const LoadedPage* Find(const Key& key);
    // The same without using it (what preloading and the overlay look at).
    const LoadedPage* Peek(const Key& key) const;
    bool Contains(const Key& key) const { return index_.contains(key); }

    // The pages kept, in place of those kept before, which go then if past
    // the limit: shown, those that stay even past it (the pages shown);
    // preloaded, those that go after the others, the nearest first: past the
    // limit, the farthest go, and are not kept any more.
    void SetKept(const QList<Key>& shown, const QList<Key>& preloaded = {});
    // Drops the pages not of keys: the location was listed again, and those
    // of another location, or changed or gone, are of no use.
    void Retain(const QSet<Key>& keys);
    void Remove(const Key& key);
    // Drops every page (refreshing).
    void Clear();

    // A smaller limit drops the pages used least recently at once.
    void SetMaxBytes(qint64 bytes);
    // Memory low (MemoryWatch; docs/milestones/M19-linux-cross-platform.md,
    // 系統記憶體不足時): only the pages kept stay, without frames, whatever
    // the limit, and the cache does not grow, until it is not low.
    void SetLowMemory(bool low);
    bool IsLowMemory() const { return low_memory_; }
    qint64 GetMaxBytes() const { return max_bytes_; }
    // What the pages, the frames, the animation playing and the pages shown
    // take: within the limit, but for the pages shown.
    qint64 GetBytes() const { return bytes_ + reserved_ + shown_bytes_; }
    // What the pages let go take until they are freed on another thread
    // (FreeElsewhere()): cache memory still, which the memory check counts
    // with the cache, not with the program; the limit leaves it out.
    qint64 GetFreeingBytes() const { return freeing_->load(); }
    int GetCount() const { return static_cast<int>(index_.size()); }

    // Keeps the frames of the animation of the page at key while it is not
    // shown, with its page (nothing when the page is not in the cache): past
    // the limit, frames go first, the least recently used first, then
    // pages. Replacing the page drops them.
    void SetFrames(const Key& key, KeptFrames frames);
    // Takes the frames kept for key out (to play them); none if there are none.
    std::optional<KeptFrames> TakeFrames(const Key& key);
    bool HasFrames(const Key& key) const;
    // What the animation playing takes (its frames, out of the cache): counted
    // with the pages, so that pages and frames together keep within the limit.
    void SetReserved(qint64 bytes);
    qint64 GetReserved() const { return reserved_; }
    // What the pages shown hold besides what is kept for them (a page kept
    // scaled down, its whole image read to show it at 100%; 方案 B): counted
    // with the pages, never dropped, so that the others make room for it.
    void SetShownBytes(qint64 bytes);
    qint64 GetShownBytes() const { return shown_bytes_; }
    // What the pages kept take, without frames, and how many of them are not
    // loaded yet: what is left of the limit is the animation's room.
    qint64 GetKeptBytes() const;
    int GetKeptMissing() const;

private:
    struct Entry {
        Key key;
        LoadedPage page;
        qint64 bytes = 0;  // of the page and its frames
        std::optional<KeptFrames> frames;
        qint64 frame_bytes = 0;
    };
    using Entries = std::list<Entry>;

    void Erase(Entries::iterator entry);
    // Takes entry out as Erase() does, into gone, to be freed by FreeElsewhere().
    void Detach(Entries::iterator entry, Entries& gone);
    // Frees the pages let go on another thread: a full cache of 256 MB took
    // about 25 ms, which the interface's thread waited for (M18.5-R3,
    // measured in M19.5). They are out of the cache and its count already.
    void FreeElsewhere(Entries gone);
    void DropFrames(Entry& entry);
    // While past the limit: drops the frames of animations, the least
    // recently used first, then the pages used least recently, not kept,
    // then the pages preloaded, the farthest first.
    void Trim();
    bool IsKept(const Key& key) const { return shown_.contains(key) || preloaded_.contains(key); }

    Entries entries_;  // the most recently used first
    QHash<Key, Entries::iterator> index_;
    QSet<Key> shown_;
    QList<Key> preloaded_;  // the nearest first
    qint64 max_bytes_;
    bool low_memory_ = false;
    qint64 bytes_ = 0;
    qint64 reserved_ = 0;
    qint64 shown_bytes_ = 0;
    // Of the pages being freed on another thread, which lowers it once done.
    std::shared_ptr<std::atomic<qint64>> freeing_ = std::make_shared<std::atomic<qint64>>(0);
};

}  // namespace tsuzuku
