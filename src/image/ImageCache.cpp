#include "image/ImageCache.h"

#include <QThreadPool>

#include <algorithm>
#include <iterator>
#include <memory>
#include <utility>

namespace tsuzuku {

namespace {

// What an entry takes besides its images: the key, the page's text, an error.
constexpr qint64 kEntryBytes = 1024;

}  // namespace

ImageCache::Key ImageCache::KeyFor(const VfsNode& node)
{
    return Key{node.path, node.size, node.modified};
}

qint64 ImageCache::BytesOf(const LoadedPage& page)
{
    return EstimateOf(page) + (page.image ? page.image->file.size() : 0);  // an animation's file
}

qint64 ImageCache::EstimateOf(const LoadedPage& page)
{
    qint64 bytes = kEntryBytes + page.scaled.sizeInBytes();
    if (page.image) {
        bytes += page.image->image.sizeInBytes();
    }
    return bytes;
}

ImageCache::ImageCache(qint64 max_bytes) : max_bytes_(max_bytes) {}

bool ImageCache::IsLasting(const LoadError& error)
{
    if (error.stage != LoadError::Stage::Decode) {
        return false;
    }
    switch (error.reason) {
        case LoadError::Reason::UnknownFormat:
        case LoadError::Reason::UnsupportedFormat:
        case LoadError::Reason::TooLarge:
        case LoadError::Reason::Corrupt:
            return true;
        case LoadError::Reason::ReadFailed:
        case LoadError::Reason::OutOfMemory:
        case LoadError::Reason::Other:
            break;
    }
    return false;
}

void ImageCache::Insert(const Key& key, LoadedPage page)
{
    const auto found = index_.find(key);
    if (found != index_.end()) {
        Erase(found.value());
    }
    if (page.error && !IsLasting(*page.error)) {
        return;  // read again next time
    }
    const qint64 bytes = BytesOf(page);
    entries_.push_front(Entry{key, std::move(page), bytes, std::nullopt, 0});
    index_.insert(key, entries_.begin());
    bytes_ += bytes;
    Trim();
}

const LoadedPage* ImageCache::Find(const Key& key)
{
    const auto found = index_.find(key);
    if (found == index_.end()) {
        return nullptr;
    }
    // To the front: the most recently used. The iterator stays valid.
    entries_.splice(entries_.begin(), entries_, found.value());
    return &found.value()->page;
}

const LoadedPage* ImageCache::Peek(const Key& key) const
{
    const auto found = index_.find(key);
    return found != index_.end() ? &found.value()->page : nullptr;
}

void ImageCache::SetKept(const QList<Key>& shown, const QList<Key>& preloaded)
{
    shown_ = QSet<Key>(shown.begin(), shown.end());
    preloaded_ = preloaded;
    Trim();
}

void ImageCache::Retain(const QSet<Key>& keys)
{
    Entries gone;
    for (auto entry = entries_.begin(); entry != entries_.end();) {
        const auto next = std::next(entry);
        if (!keys.contains(entry->key)) {
            Detach(entry, gone);
        }
        entry = next;
    }
    shown_.intersect(keys);
    preloaded_.removeIf([&keys](const Key& key) { return !keys.contains(key); });
    FreeElsewhere(std::move(gone));
}

void ImageCache::Remove(const Key& key)
{
    const auto found = index_.find(key);
    if (found != index_.end()) {
        Erase(found.value());
    }
}

void ImageCache::Clear()
{
    Entries gone;
    gone.swap(entries_);
    FreeElsewhere(std::move(gone));
    index_.clear();
    shown_.clear();
    preloaded_.clear();
    bytes_ = 0;
}

void ImageCache::SetFrames(const Key& key, KeptFrames frames)
{
    const auto found = index_.find(key);
    if (found == index_.end()) {
        return;
    }
    Entry& entry = *found.value();
    DropFrames(entry);
    entry.frame_bytes = frames.GetBytes();
    entry.frames = std::move(frames);
    entry.bytes += entry.frame_bytes;
    bytes_ += entry.frame_bytes;
    Trim();
}

std::optional<KeptFrames> ImageCache::TakeFrames(const Key& key)
{
    const auto found = index_.find(key);
    if (found == index_.end() || !found.value()->frames) {
        return std::nullopt;
    }
    Entry& entry = *found.value();
    std::optional<KeptFrames> frames = std::move(entry.frames);
    DropFrames(entry);
    return frames;
}

bool ImageCache::HasFrames(const Key& key) const
{
    const auto found = index_.find(key);
    return found != index_.end() && found.value()->frames.has_value();
}

void ImageCache::SetReserved(qint64 bytes)
{
    reserved_ = std::max<qint64>(bytes, 0);
    Trim();
}

void ImageCache::SetShownBytes(qint64 bytes)
{
    shown_bytes_ = std::max<qint64>(bytes, 0);
    Trim();
}

qint64 ImageCache::GetKeptBytes() const
{
    qint64 bytes = 0;
    const auto add = [this, &bytes](const Key& key) {
        const auto found = index_.find(key);
        if (found != index_.end()) {
            bytes += found.value()->bytes - found.value()->frame_bytes;
        }
    };
    for (const Key& key : shown_) {
        add(key);
    }
    for (const Key& key : preloaded_) {
        add(key);
    }
    return bytes;
}

int ImageCache::GetKeptMissing() const
{
    int missing = 0;
    for (const Key& key : shown_) {
        missing += index_.contains(key) ? 0 : 1;
    }
    for (const Key& key : preloaded_) {
        missing += index_.contains(key) ? 0 : 1;
    }
    return missing;
}

void ImageCache::DropFrames(Entry& entry)
{
    entry.frames.reset();
    entry.bytes -= entry.frame_bytes;
    bytes_ -= entry.frame_bytes;
    entry.frame_bytes = 0;
}

void ImageCache::SetMaxBytes(qint64 bytes)
{
    max_bytes_ = bytes;
    Trim();
}

void ImageCache::Erase(Entries::iterator entry)
{
    bytes_ -= entry->bytes;
    index_.remove(entry->key);
    entries_.erase(entry);
}

void ImageCache::Detach(Entries::iterator entry, Entries& gone)
{
    bytes_ -= entry->bytes;
    index_.remove(entry->key);
    gone.splice(gone.end(), entries_, entry);
}

void ImageCache::FreeElsewhere(Entries gone)
{
    if (gone.empty()) {
        return;
    }
    qint64 bytes = 0;
    for (const Entry& entry : gone) {
        bytes += entry.bytes;
    }
    *freeing_ += bytes;
    // Shared, so that the task can be copied; emptied there, where the
    // pages' last references to their pixels go.
    auto pages = std::make_shared<Entries>(std::move(gone));
    QThreadPool::globalInstance()->start([pages, freeing = freeing_, bytes] {
        pages->clear();
        *freeing -= bytes;
    });
}

void ImageCache::SetLowMemory(bool low)
{
    low_memory_ = low;
    Trim();
}

void ImageCache::Trim()
{
    // Memory low: no frames, no page not kept, whatever the limit.
    const qint64 most = low_memory_ ? 0 : max_bytes_;
    // The frames first, from the least recently used: their pages stay, and
    // show at once when turned back to.
    for (auto entry = entries_.rbegin(); entry != entries_.rend() && GetBytes() > most; ++entry) {
        if (entry->frames) {
            DropFrames(*entry);
        }
    }
    // Then the pages, from the least recently used: the entries from kept on
    // are those kept, passed over.
    auto kept = entries_.end();
    while (GetBytes() > most && kept != entries_.begin()) {
        const auto older = std::prev(kept);
        if (IsKept(older->key)) {
            kept = older;
        } else {
            Erase(older);  // kept stays valid
        }
    }
    // Then the pages preloaded, the farthest first, loaded or not: only the
    // pages shown stay past the limit.
    while (GetBytes() > max_bytes_ && !preloaded_.isEmpty()) {
        Remove(preloaded_.takeLast());
    }
}

}  // namespace tsuzuku
