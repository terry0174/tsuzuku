#include "archive/ArchiveDataCache.h"

#include <QMutexLocker>

#include <iterator>

namespace tsuzuku {

ArchiveDataCache& ArchiveDataCache::Instance()
{
    static ArchiveDataCache cache;
    return cache;
}

QString ArchiveDataCache::KeyOf(const QString& path, qint64 size, qint64 modified_ms)
{
    // In one go: a path with %1 or %2 in it stays as it is (RemoveFile()).
    return QStringLiteral("%1|%2|%3")
        .arg(path, QString::number(size), QString::number(modified_ms));
}

std::optional<QByteArray> ArchiveDataCache::Find(const QString& archive, int position,
                                                 bool read_there)
{
    const QMutexLocker lock(&mutex_);
    const auto found = by_key_.constFind(archive);
    if (found == by_key_.cend()) {
        return std::nullopt;
    }
    const ArchiveList::iterator it = *found;
    const auto content = it->contents.find(position);
    if (content == it->contents.end()) {
        return std::nullopt;
    }
    if (read_there) {
        archives_.splice(archives_.begin(), archives_, it);  // read last
        it->reading = position;
    }
    return content->second;
}

bool ArchiveDataCache::Contains(const QString& archive, int position) const
{
    const QMutexLocker lock(&mutex_);
    const auto found = by_key_.constFind(archive);
    return found != by_key_.cend() && (*found)->contents.contains(position);
}

std::optional<int> ArchiveDataCache::ReadingOf(const QString& archive) const
{
    const QMutexLocker lock(&mutex_);
    const auto found = by_key_.constFind(archive);
    return found != by_key_.cend() ? std::optional<int>((*found)->reading) : std::nullopt;
}

void ArchiveDataCache::Insert(const QString& archive, int position, const QByteArray& bytes,
                              int reading, bool read)
{
    const QMutexLocker lock(&mutex_);
    if (low_memory_ || bytes.size() > max_bytes_ / 4) {
        return;  // one page of a comic book is far smaller
    }
    ArchiveList::iterator it;
    if (const auto found = by_key_.constFind(archive); found != by_key_.cend()) {
        it = *found;
        if (read) {
            archives_.splice(archives_.begin(), archives_, it);  // read last
            it->reading = reading;
        }
    } else {
        it = archives_.insert(read ? archives_.begin() : archives_.end(),
                              Archive{archive, reading, {}});
        by_key_.insert(archive, it);
    }
    QByteArray& kept = it->contents[position];
    bytes_ += bytes.size() - kept.size();
    kept = bytes;
    Trim(max_bytes_);  // the new content too, when it is the farthest
}

void ArchiveDataCache::Remove(const QString& archive)
{
    const QMutexLocker lock(&mutex_);
    const auto found = by_key_.constFind(archive);
    if (found == by_key_.cend()) {
        return;
    }
    for (const auto& content : (*found)->contents) {
        bytes_ -= content.second.size();
    }
    archives_.erase(*found);
    by_key_.erase(found);
}

void ArchiveDataCache::RemoveFile(const QString& path)
{
    const QMutexLocker lock(&mutex_);
    const QString prefix = path + u'|';  // KeyOf()'s
    for (auto archive = archives_.begin(); archive != archives_.end();) {
        if (!archive->key.startsWith(prefix)) {
            ++archive;
            continue;
        }
        for (const auto& content : archive->contents) {
            bytes_ -= content.second.size();
        }
        by_key_.remove(archive->key);
        archive = archives_.erase(archive);
    }
}

std::optional<ArchiveDataCache::Index> ArchiveDataCache::FindIndex(const QString& archive,
                                                                   const QString& options)
{
    const QMutexLocker lock(&mutex_);
    const QString key = archive + u'|' + options;
    for (auto it = indexes_.begin(); it != indexes_.end(); ++it) {
        if (it->first == key) {
            indexes_.splice(indexes_.begin(), indexes_, it);
            return indexes_.front().second;
        }
    }
    return std::nullopt;
}

void ArchiveDataCache::InsertIndex(const QString& archive, const QString& options, Index index)
{
    const QMutexLocker lock(&mutex_);
    const QString key = archive + u'|' + options;
    indexes_.remove_if([&key](const auto& entry) { return entry.first == key; });
    indexes_.emplace_front(key, std::move(index));
    while (indexes_.size() > std::size_t(kMaxIndexes)) {
        indexes_.pop_back();
    }
}

qint64 ArchiveDataCache::GetBytes() const
{
    const QMutexLocker lock(&mutex_);
    return bytes_;
}

qint64 ArchiveDataCache::GetMaxBytes() const
{
    const QMutexLocker lock(&mutex_);
    return max_bytes_;
}

void ArchiveDataCache::SetMaxBytes(qint64 bytes)
{
    const QMutexLocker lock(&mutex_);
    max_bytes_ = bytes;
    Trim(max_bytes_);
}

void ArchiveDataCache::Clear()
{
    const QMutexLocker lock(&mutex_);
    archives_.clear();
    by_key_.clear();
    indexes_.clear();
    bytes_ = 0;
}

void ArchiveDataCache::SetLowMemory(bool low)
{
    const QMutexLocker lock(&mutex_);
    low_memory_ = low;
    if (low) {
        Trim(0);
    }
}

void ArchiveDataCache::Trim(qint64 max)
{
    while (bytes_ > max && !archives_.empty()) {
        Archive& oldest = archives_.back();  // the archive read least recently
        if (!oldest.contents.empty()) {
            // The farthest from where it is read: the first kept or the last.
            const auto first = oldest.contents.begin();
            const auto last = std::prev(oldest.contents.end());
            const auto farthest =
                oldest.reading - first->first >= last->first - oldest.reading ? first : last;
            bytes_ -= farthest->second.size();
            oldest.contents.erase(farthest);
        }
        if (oldest.contents.empty()) {
            by_key_.remove(oldest.key);
            archives_.pop_back();
        }
    }
}

}  // namespace tsuzuku
