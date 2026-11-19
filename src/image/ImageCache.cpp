#include "image/ImageCache.h"

#include <iterator>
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
    entries_.push_front(Entry{key, std::move(page), bytes});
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

void ImageCache::SetKept(const QList<Key>& keys)
{
    kept_ = QSet<Key>(keys.begin(), keys.end());
    Trim();
}

void ImageCache::Retain(const QSet<Key>& keys)
{
    for (auto entry = entries_.begin(); entry != entries_.end();) {
        const auto next = std::next(entry);
        if (!keys.contains(entry->key)) {
            Erase(entry);
        }
        entry = next;
    }
    kept_.intersect(keys);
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
    entries_.clear();
    index_.clear();
    kept_.clear();
    bytes_ = 0;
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

void ImageCache::Trim()
{
    // From the least recently used: the entries from kept on are those kept,
    // passed over.
    auto kept = entries_.end();
    while (bytes_ > max_bytes_ && kept != entries_.begin()) {
        const auto older = std::prev(kept);
        if (kept_.contains(older->key)) {
            kept = older;
        } else {
            Erase(older);  // kept stays valid
        }
    }
}

}  // namespace tsuzuku
