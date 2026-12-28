#include "vfs/ArchiveBackend.h"

#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QScopeGuard>
#include <QSet>
#include <QThread>
#include <QTimeZone>

#include <algorithm>
#include <mutex>

#include "archive/ArchiveDataCache.h"
#include "archive/ArchiveFactory.h"
#include "diagnostics/LogCategories.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

using Clock = std::chrono::steady_clock;

// Left out, as the file system backend leaves out hidden and system files:
// names starting with '.' (.DS_Store, and macOS's "._" files), Thumbs.db and
// desktop.ini.
bool IsHiddenName(QStringView name)
{
    return name.startsWith(u'.') || name.compare(u"Thumbs.db", Qt::CaseInsensitive) == 0 ||
           name.compare(u"desktop.ini", Qt::CaseInsensitive) == 0;
}

// The parts of a path in an archive, cleaned: either separator, and no
// leading '/', drive letter, "." or "..".
QStringList CleanSegments(const QString& name)
{
    QString path = name;
    path.replace(u'\\', u'/');
    QStringList segments;
    for (const QString& segment : path.split(u'/', Qt::SkipEmptyParts)) {
        if (segment != u"." && segment != u"..") {
            segments << segment;
        }
    }
    // C:, and any after it (C:/D:/, made so): cleaned once, it is cleaned
    // (M31.5, VFS-07: listing and reading clean the paths again).
    while (!segments.isEmpty() && segments.first().size() == 2 && segments.first()[0].isLetter() &&
           segments.first()[1] == u':') {
        segments.removeFirst();
    }
    return segments;
}

QString CleanPath(const QString& name)
{
    return CleanSegments(name).join(u'/');
}

// The bytes of each part of entry's path, as CleanSegments() splits the
// decoded name: an item whose name cannot be decoded completely shows the
// bytes of its own name. The parts end at the '/' and '\' bytes that are
// characters of their own (FilenameDecoder::SeparatorPositions()): in
// Shift-JIS, Big5 and GBK, '\' can also be the second byte of a character.
// RAR 4's '\' separators are '/' in the name decoded (LibarchiveReader).
// Each part is decoded once. Empty if the parts do not match.
QList<QByteArray> RawSegments(const ArchiveEntry& entry)
{
    const FilenameDecoder decoder(entry.name_encoding);
    const QByteArrayView raw(entry.raw_name);
    QList<qsizetype> ends = decoder.SeparatorPositions(raw);
    ends.append(raw.size());
    QList<QByteArray> parts;
    QStringList names;  // the parts decoded, to be cleaned as CleanSegments() cleans
    qsizetype start = 0;
    for (const qsizetype end : ends) {
        parts << raw.sliced(start, end - start).toByteArray();
        names << decoder.Decode(parts.last());
        start = end + 1;
    }
    QList<QByteArray> cleaned;
    QStringList cleaned_names;
    for (qsizetype i = 0; i < parts.size(); ++i) {
        if (!names[i].isEmpty() && names[i] != u"." && names[i] != u"..") {
            cleaned << parts[i];
            cleaned_names << names[i];
        }
    }
    if (!cleaned_names.isEmpty()) {
        const QString& first = cleaned_names.first();
        if (first.size() == 2 && first[0].isLetter() && first[1] == u':') {
            cleaned.removeFirst();  // C:
            cleaned_names.removeFirst();
        }
    }
    return cleaned_names == CleanSegments(entry.name) ? cleaned : QList<QByteArray>();
}

// name, or "name (2).jpg", "name (3).jpg", ... when it is taken. (*next)[path]
// is the number to try next for that path: a crafted archive can have 100,000
// entries of one name, each of which would otherwise count from 2.
QString UniqueName(const QString& folder, const QString& name, const QSet<QString>& taken,
                   QHash<QString, int>* next)
{
    const QString path = JoinPath(folder, name);
    if (!taken.contains(path)) {
        return name;
    }
    const qsizetype dot = name.lastIndexOf(u'.');
    const bool has_extension = dot > 0;
    const QString stem = has_extension ? name.left(dot) : name;
    const QString extension = has_extension ? name.mid(dot) : QString();
    int& number = (*next)[path];
    for (number = std::max(number, 2);; ++number) {
        // In one go: %1 in the name is not a place for the number.
        const QString candidate =
            QStringLiteral("%1 (%2)%3").arg(stem, QString::number(number), extension);
        if (!taken.contains(JoinPath(folder, candidate))) {
            ++number;
            return candidate;
        }
    }
}

// Drops what the solid archives' cache keeps of the archive at host: only the
// archive being read keeps it (M18.5-02).
void ForgetDecompressed(const QString& host)
{
    ArchiveDataCache::Instance().RemoveFile(QFileInfo(host).absoluteFilePath());
}

}  // namespace

// An open archive and its tree. Only the reader changes after it is made,
// under reading; last_used is guarded by the backend's mutex.
struct ArchiveBackend::Archive {
    QString host;
    qint64 file_size = -1;
    QDateTime file_modified;
    std::unique_ptr<ArchiveReader> reader;
    QHash<QString, QList<VfsNode>> folders;  // a folder's path ("" for the root) -> its items
    QHash<QString, qsizetype> files;         // a file's path -> its entry
    std::mutex reading;
    Clock::time_point last_used;

    // Makes the tree from the reader's entries.
    void Build();
};

void ArchiveBackend::Archive::Build()
{
    const QList<ArchiveEntry>& entries = reader->GetEntries();

    // The dates of the folders that have entries of their own; the others,
    // made from the paths of files, get the archive's.
    QHash<QString, QDateTime> folder_dates;
    for (const ArchiveEntry& entry : entries) {
        if (entry.folder && entry.modified.isValid()) {
            folder_dates.insert(CleanPath(entry.name), entry.modified);
        }
    }

    QSet<QString> taken;              // the paths of all folders and files
    QHash<QString, int> next_number;  // for UniqueName()
    // A folder's path as the entries give it -> its path, numbered when a
    // file has that path already.
    QHash<QString, QString> folder_paths;
    folders.insert(QString(), {});
    // The bytes of a part of an entry's path whose name cannot be decoded
    // completely, as its node keeps them; empty otherwise.
    const auto undecoded = [](const ArchiveEntry& entry, const QString& segment,
                              const QList<QByteArray>& raw_segments, qsizetype index) {
        if (entry.name_complete || !segment.contains(QChar::ReplacementCharacter)) {
            return QByteArray();
        }
        return raw_segments.value(index, entry.raw_name);
    };
    qsizetype folders_size = 0;  // up to kMaxFoldersSize
    // Makes the folders of segments[0, count) that are missing; the path of
    // the last, or nothing when they would be beyond kMaxFoldersSize.
    const auto make_folders = [&](const QStringList& segments, qsizetype count,
                                  const ArchiveEntry& entry,
                                  const QList<QByteArray>& raw_segments) -> std::optional<QString> {
        if (count == 0) {
            return QString();
        }
        // All made already (the other entries of a folder): at once, not
        // part by part.
        const auto made_all = folder_paths.constFind(segments.first(count).join(u'/'));
        if (made_all != folder_paths.cend()) {
            return *made_all;
        }
        QString given;   // as the entry gives it
        QString parent;  // as made
        for (qsizetype i = 0; i < count; ++i) {
            given = JoinPath(given, segments[i]);
            const auto made = folder_paths.constFind(given);
            if (made != folder_paths.cend()) {
                parent = *made;
                continue;
            }
            const QString name = UniqueName(parent, segments[i], taken, &next_number);
            QString path = JoinPath(parent, name);
            folders_size += path.size() + kFolderSize;
            if (folders_size > kMaxFoldersSize) {
                return std::nullopt;
            }
            if (path == given) {
                path = given;  // one string for both
            }
            folder_paths.insert(given, path);
            folders.insert(path, {});
            taken.insert(path);
            VfsNode node;
            node.path = VfsPath{host, path};
            node.name = name;
            node.kind = NodeKind::Folder;
            node.modified = folder_dates.value(given, file_modified);
            node.undecoded_name = undecoded(entry, segments[i], raw_segments, i);
            if (!node.undecoded_name.isEmpty()) {
                node.name_encoding = FilenameDecoder::DisplayNameOf(entry.name_encoding);
            }
            folders[parent].append(node);
            parent = path;
        }
        return parent;
    };

    int undecoded_names = 0;
    int left_out = 0;  // beyond the limits
    for (qsizetype index = 0; index < entries.size(); ++index) {
        const ArchiveEntry& entry = entries[index];
        if (entry.name.size() > kMaxNameLength) {
            ++left_out;
            continue;
        }
        const QStringList segments = CleanSegments(entry.name);
        if (segments.isEmpty() || segments.first() == u"__MACOSX" ||
            std::any_of(segments.cbegin(), segments.cend(),
                        [](const QString& segment) { return IsHiddenName(segment); })) {
            continue;  // macOS's resource forks, hidden and system files
        }
        if (segments.size() > kMaxPathParts) {
            ++left_out;
            continue;
        }
        QList<QByteArray> raw_segments;
        if (!entry.name_complete) {
            ++undecoded_names;
            raw_segments = RawSegments(entry);
        }
        if (entry.folder) {
            if (!make_folders(segments, segments.size(), entry, raw_segments)) {
                ++left_out;
            }
            continue;
        }
        const std::optional<QString> parent =
            make_folders(segments, segments.size() - 1, entry, raw_segments);
        if (!parent) {
            ++left_out;
            continue;
        }
        // Two entries with one path (or a file where a folder is, or a
        // folder where a file is): both stay, the second numbered.
        const QString name = UniqueName(*parent, segments.last(), taken, &next_number);
        const QString path = JoinPath(*parent, name);
        taken.insert(path);
        files.insert(path, index);

        VfsNode node;
        node.path = VfsPath{host, path};
        node.name = name;
        node.kind = KindFromFileName(name);
        if (node.kind == NodeKind::Archive) {
            node.kind = NodeKind::Other;  // archives in archives cannot be entered
        }
        node.size = entry.size;
        node.modified = entry.modified.isValid() ? entry.modified : file_modified;
        node.undecoded_name = undecoded(entry, segments.last(), raw_segments, segments.size() - 1);
        if (!node.undecoded_name.isEmpty()) {
            node.name_encoding = FilenameDecoder::DisplayNameOf(entry.name_encoding);
        }
        node.name_unreadable = entry.name_unreadable;
        folders[*parent].append(node);
    }
    if (left_out > 0) {
        qCWarning(lcArchive).noquote()
            << QStringLiteral("%1 entries of %2 left out: beyond the limits of the tree")
                   .arg(left_out)
                   .arg(QDir::toNativeSeparators(host));
    }
    if (undecoded_names > 0) {
        qCWarning(lcArchive).noquote()
            << QStringLiteral("%1 names in %2 cannot be decoded completely as %3")
                   .arg(
                       QString::number(undecoded_names), QDir::toNativeSeparators(host),
                       FilenameDecoder::DisplayNameOf(std::find_if(entries.cbegin(), entries.cend(),
                                                                   [](const ArchiveEntry& entry) {
                                                                       return !entry.name_complete;
                                                                   })
                                                          ->name_encoding));
    }
}

ArchiveBackend::ArchiveBackend(const ArchiveOptions& options, int max_open,
                               std::chrono::milliseconds max_idle,
                               std::chrono::milliseconds reading_max_idle)
    : options_(options),
      max_open_(std::max(1, max_open)),
      max_idle_(max_idle),
      reading_max_idle_(reading_max_idle)
{
    idle_timer_.setInterval(std::max(std::chrono::milliseconds(1000), max_idle_ / 2));
    QObject::connect(&idle_timer_, &QTimer::timeout, [this] { CloseIdle(); });
    idle_timer_.start();
}

ArchiveBackend::~ArchiveBackend() = default;

VfsListing ArchiveBackend::List(const VfsPath& container)
{
    return ListIn(container, {});
}

VfsListing ArchiveBackend::ListNames(const VfsPath& container, const StopRequested& stop)
{
    return ListIn(container, stop);
}

VfsListing ArchiveBackend::ListIn(const VfsPath& container, const StopRequested& stop)
{
    VfsError error;
    const std::shared_ptr<Archive> archive = Get(container.host, &error, stop);
    if (!archive) {
        error.path = container;
        return VfsListing{{}, error};
    }
    const QString folder = CleanPath(container.inner);
    const auto found = archive->folders.constFind(folder);
    if (found == archive->folders.cend()) {
        const VfsError::Kind kind =
            archive->files.contains(folder) ? VfsError::Kind::NotAFolder : VfsError::Kind::NotFound;
        return VfsListing{{}, VfsError{kind, container, QString()}};
    }
    return VfsListing{*found, std::nullopt};
}

VfsData ArchiveBackend::Read(const VfsPath& path, qint64 max_size)
{
    return ReadEntry(path, max_size, false);
}

VfsData ArchiveBackend::ReadHead(const VfsPath& path, qint64 size)
{
    return ReadEntry(path, size, true);
}

VfsData ArchiveBackend::ReadEntry(const VfsPath& path, qint64 size, bool head)
{
    VfsError error;
    const std::shared_ptr<Archive> archive = Get(path.host, &error);
    if (!archive) {
        error.path = path;
        return VfsData{{}, error};
    }
    const QString inner = CleanPath(path.inner);
    const auto found = archive->files.constFind(inner);
    if (found == archive->files.cend()) {
        const VfsError::Kind kind =
            archive->folders.contains(inner) ? VfsError::Kind::NotAFile : VfsError::Kind::NotFound;
        return VfsData{{}, VfsError{kind, path, QString()}};
    }
    // The archives other than the one being read (covers) take turns, so that
    // one decompressor at a time is made for them, and let go of it when done.
    const bool in_turn = !IsReading(archive->host) && archive->reader->KeepsDecompressors();
    if (in_turn) {
        TakeTurn();
    }
    const auto give_back = qScopeGuard([this, in_turn] {
        if (in_turn) {
            GiveBackTurn();
        }
    });
    VfsData data;
    bool reading = true;  // being read when the read ended
    {
        const std::lock_guard lock(archive->reading);
        data = head ? archive->reader->ReadHead(*found, size) : archive->reader->Read(*found, size);
        reading = IsReading(archive->host);
        if (!reading) {
            archive->reader->ReleaseDecompressors();
            ForgetDecompressed(archive->host);
        }
    }
    // No longer being read since asked above: SetReading() could not take
    // the lock, which this read had, and left the decompressors to it
    // (M18.5's review). Asked again under the lock: being read again, kept.
    if (reading && !IsReading(archive->host)) {
        const std::lock_guard lock(archive->reading);
        if (!IsReading(archive->host)) {
            archive->reader->ReleaseDecompressors();
            ForgetDecompressed(archive->host);
        }
    }
    if (data.error) {
        data.error->path = path;
    }
    return data;
}

void ArchiveBackend::TakeTurn()
{
    others_.lock();
    const QMutexLocker lock(&mutex_);
    peak_other_reads_ = std::max(peak_other_reads_, ++other_reads_);
}

void ArchiveBackend::GiveBackTurn()
{
    {
        const QMutexLocker lock(&mutex_);
        --other_reads_;
    }
    others_.unlock();
}

void ArchiveBackend::SetOptions(const ArchiveOptions& options)
{
    QList<std::shared_ptr<Archive>> closing;  // closed outside the lock
    {
        const QMutexLocker lock(&mutex_);
        options_ = options;
        ++options_generation_;
        closing.swap(open_);
        RetireLocked(closing);
        for (NameEncoding& names : names_) {
            names.automatic.reset();  // the options gave it
        }
    }
}

ArchiveOptions ArchiveBackend::GetOptions() const
{
    const QMutexLocker lock(&mutex_);
    return options_;
}

void ArchiveBackend::SetNameEncoding(const QString& host,
                                     std::optional<FilenameDecoder::Encoding> encoding)
{
    std::shared_ptr<Archive> closing;  // closed outside the lock
    {
        const QMutexLocker lock(&mutex_);
        names_[host].chosen = encoding;
        ++options_generation_;  // opened meanwhile: not kept
        for (qsizetype i = 0; i < open_.size(); ++i) {
            if (open_[i]->host == host) {
                closing = open_.takeAt(i);
                RetireLocked({closing});
                break;
            }
        }
    }
}

ArchiveBackend::NameEncoding ArchiveBackend::GetNameEncoding(const QString& host) const
{
    const QMutexLocker lock(&mutex_);
    return names_.value(host);
}

void ArchiveBackend::SetReading(const QString& host)
{
    std::shared_ptr<Archive> before;
    QString before_host;
    {
        const QMutexLocker lock(&mutex_);
        if (host == reading_) {
            return;
        }
        for (const std::shared_ptr<Archive>& archive : open_) {
            if (archive->host == reading_) {
                before = archive;
                break;
            }
        }
        before_host = reading_;
        reading_ = host;
    }
    // What it decompressed goes at once, as the pages of a folder left
    // (M18.5-02); a read in progress drops what it adds when it ends.
    if (!before_host.isEmpty()) {
        ForgetDecompressed(before_host);
    }
    // Not waiting for a read in progress (on the UI's thread): that read
    // lets go of the decompressors when it ends, the archive no longer
    // being read.
    if (before) {
        const std::unique_lock lock(before->reading, std::try_to_lock);
        if (lock.owns_lock()) {
            before->reader->ReleaseDecompressors();
        }
    }
}

QString ArchiveBackend::GetReading() const
{
    const QMutexLocker lock(&mutex_);
    return reading_;
}

bool ArchiveBackend::IsReading(const QString& host) const
{
    const QMutexLocker lock(&mutex_);
    return host == reading_;
}

ArchiveOptions ArchiveBackend::OptionsFor(const QString& host) const
{
    const auto it = names_.constFind(host);
    if (it == names_.cend() || !it->chosen) {
        return options_;
    }
    return ArchiveOptions{.detect_name_encoding = false, .fallback_name_encoding = *it->chosen};
}

void ArchiveBackend::CloseIdle()
{
    QList<std::shared_ptr<Archive>> closing;  // closed outside the lock
    {
        const QMutexLocker lock(&mutex_);
        const Clock::time_point now = Clock::now();
        for (qsizetype i = open_.size() - 1; i >= 0; --i) {
            // In use when another thread holds it too: then its reader is
            // not asked either.
            if (open_[i].use_count() != 1) {
                continue;
            }
            const bool reading = open_[i]->host == reading_;
            const bool costly = reading && open_[i]->reader->IsCostlyToReopen();
            if (now - open_[i]->last_used >= (costly ? reading_max_idle_ : max_idle_)) {
                closing.append(open_.takeAt(i));
            } else if (reading) {
                // Its other pass, once unused (用完就放). No thread has the
                // archive, nor can get it meanwhile: its mutex is free.
                const std::lock_guard read_lock(open_[i]->reading);
                open_[i]->reader->ReleaseIdleDecompressors(max_idle_);
            }
        }
    }
    if (!closing.isEmpty()) {
        qCDebug(lcArchive) << "Closing" << closing.size() << "archives not used for a while";
    }
}

namespace {

// The paths of a file operation as the hosts are written (VfsPath).
QStringList ItemsOf(const QStringList& paths)
{
    QStringList items;
    for (const QString& path : paths) {
        if (!path.isEmpty()) {
            items << QDir::cleanPath(QDir::fromNativeSeparators(path));
        }
    }
    return items;
}

// Whether host is one of items, or in a folder that is.
bool IsAtOrIn(const QString& host, const QStringList& items)
{
    for (const QString& item : items) {
        const QString folder = item.endsWith(u'/') ? item : item + u'/';  // "D:/" as it is
        if (host.compare(item, kPathCase) == 0 || host.startsWith(folder, kPathCase)) {
            return true;
        }
    }
    return false;
}

}  // namespace

void ArchiveBackend::CloseUnder(const QStringList& paths)
{
    const QStringList items = ItemsOf(paths);
    QList<std::shared_ptr<Archive>> closing;  // closed outside the lock
    {
        const QMutexLocker lock(&mutex_);
        for (qsizetype i = open_.size() - 1; i >= 0; --i) {
            // Held by another thread too: being read, it stays.
            if (open_[i].use_count() == 1 && IsAtOrIn(open_[i]->host, items)) {
                closing.append(open_.takeAt(i));
            }
        }
    }
    for (const std::shared_ptr<Archive>& archive : closing) {
        ForgetDecompressed(archive->host);
    }
    if (!closing.isEmpty()) {
        qCDebug(lcArchive) << "Closing" << closing.size() << "archives for a file operation";
    }
}

ArchiveBackend::Hold::Hold(ArchiveBackend& backend, quint64 id, QStringList items)
    : backend_(backend), id_(id), items_(std::move(items))
{
}

ArchiveBackend::Hold::~Hold()
{
    backend_.EndHold(id_);
}

bool ArchiveBackend::Hold::WaitUntilClosed(std::chrono::milliseconds timeout) const
{
    const QDeadlineTimer deadline(timeout);
    while (true) {
        backend_.CloseUnder(items_);  // those whose reads ended meanwhile
        if (!backend_.IsAnyOpenAt(items_)) {
            return true;
        }
        if (deadline.hasExpired()) {
            return false;
        }
        // A read, or a listing asked to stop, ends within a moment.
        QThread::msleep(10);
    }
}

std::shared_ptr<ArchiveBackend::Hold> ArchiveBackend::HoldOff(const QStringList& paths)
{
    QStringList items = ItemsOf(paths);
    quint64 id = 0;
    {
        const QMutexLocker lock(&mutex_);
        id = ++last_hold_;
        holds_.insert(id, items);
    }
    CloseUnder(items);  // those no thread reads, at once
    return std::shared_ptr<Hold>(new Hold(*this, id, std::move(items)));
}

void ArchiveBackend::EndHold(quint64 id)
{
    const QMutexLocker lock(&mutex_);
    holds_.remove(id);
}

bool ArchiveBackend::IsHeldOff(const QString& host) const
{
    const QMutexLocker lock(&mutex_);
    return IsHeldOffLocked(host);
}

bool ArchiveBackend::IsHeldOffLocked(const QString& host) const
{
    return std::any_of(holds_.cbegin(), holds_.cend(),
                       [&host](const QStringList& items) { return IsAtOrIn(host, items); });
}

bool ArchiveBackend::IsAnyOpenAt(const QStringList& items) const
{
    // Those of retired_ that were still read: let go of outside the lock,
    // where the last of them may close.
    QList<std::shared_ptr<Archive>> read_still;
    const QMutexLocker lock(&mutex_);
    const bool open = std::any_of(open_.cbegin(), open_.cend(), [&items](const auto& archive) {
        return IsAtOrIn(archive->host, items);
    });
    const QList<QString> opening = opening_.keys();
    if (open || std::any_of(opening.cbegin(), opening.cend(),
                            [&items](const QString& host) { return IsAtOrIn(host, items); })) {
        return true;
    }
    retired_.removeIf([](const std::weak_ptr<Archive>& weak) { return weak.expired(); });
    for (const std::weak_ptr<Archive>& weak : std::as_const(retired_)) {
        if (std::shared_ptr<Archive> archive = weak.lock()) {
            read_still.append(archive);
            if (IsAtOrIn(archive->host, items)) {
                return true;
            }
        }
    }
    return false;
}

void ArchiveBackend::RetireLocked(const QList<std::shared_ptr<Archive>>& archives)
{
    retired_.removeIf([](const std::weak_ptr<Archive>& weak) { return weak.expired(); });
    for (const std::shared_ptr<Archive>& archive : archives) {
        retired_.append(archive);
    }
}

int ArchiveBackend::GetOpenCount() const
{
    const QMutexLocker lock(&mutex_);
    return static_cast<int>(open_.size());
}

int ArchiveBackend::GetDecompressorCount() const
{
    QList<std::shared_ptr<Archive>> open;
    {
        const QMutexLocker lock(&mutex_);
        open = open_;
    }
    int count = 0;
    for (const std::shared_ptr<Archive>& archive : open) {
        const std::lock_guard lock(archive->reading);
        count += archive->reader->GetDecompressorCount();
    }
    return count;
}

int ArchiveBackend::GetPeakOtherReads() const
{
    const QMutexLocker lock(&mutex_);
    return peak_other_reads_;
}

std::shared_ptr<ArchiveBackend::Archive> ArchiveBackend::Get(const QString& host, VfsError* error,
                                                             const StopRequested& stop)
{
    *error = VfsError{VfsError::Kind::Other, VfsPath{host, QString()}, QString()};
    const QFileInfo info(host);
    if (!info.exists()) {
        error->kind = VfsError::Kind::NotFound;
        return nullptr;
    }
    if (info.isDir()) {
        error->kind = VfsError::Kind::NotAFile;
        return nullptr;
    }
    const qint64 size = info.size();
    const QDateTime modified = info.lastModified(QTimeZone::UTC);
    const auto is_it = [&](const std::shared_ptr<Archive>& archive) {
        return archive->host == host && archive->file_size == size &&
               archive->file_modified == modified;
    };

    ArchiveOptions options;
    quint64 generation = 0;
    QList<std::shared_ptr<Archive>> closing;  // closed outside the lock
    {
        const QMutexLocker lock(&mutex_);
        // A file operation changes it (HoldOff()): not opened, for a moment.
        if (IsHeldOffLocked(host)) {
            error->kind = VfsError::Kind::Busy;
            return nullptr;
        }
        for (qsizetype i = 0; i < open_.size(); ++i) {
            if (open_[i]->host != host) {
                continue;
            }
            if (is_it(open_[i])) {
                open_.move(i, 0);
                open_[0]->last_used = Clock::now();
                return open_[0];
            }
            closing.append(open_.takeAt(i));  // the file changed
            RetireLocked(closing);
            break;
        }
        options = OptionsFor(host);
        generation = options_generation_;
        ++opening_[host];  // for a hold to wait for (IsAnyOpenAt())
    }
    const auto opened = qScopeGuard([this, &host] {
        const QMutexLocker lock(&mutex_);
        if (--opening_[host] <= 0) {
            opening_.remove(host);
        }
    });

    // Opening may take long (a network drive): outside the lock, so that
    // the other archives can be used meanwhile.
    auto archive = std::make_shared<Archive>();
    archive->host = host;
    archive->file_size = size;
    archive->file_modified = modified;
    // One decompressed to be listed (a solid RAR 5, a compressed TAR) takes
    // the others' turn, unless it is the one being read (M18.5's review).
    ListingTurn turn;
    // Held off meanwhile: decompressed to be listed, it stops between its
    // entries (docs/milestones/M25-fixes-and-release.md, M24-R5).
    turn.stop = [this, &host, &stop] {
        return (stop && stop()) || IsHeldOff(host);
    };
    if (!IsReading(host)) {
        turn.take = [this] {
            TakeTurn();
        };
        turn.give_back = [this] {
            GiveBackTurn();
        };
    }
    archive->reader = ArchiveFactory::Open(info, options, error, turn);  // looked at already
    if (!archive->reader) {
        if (IsHeldOff(host)) {
            error->kind = VfsError::Kind::Busy;  // stopped for it, or it began meanwhile
        }
        return nullptr;
    }
    if (!IsReading(host)) {
        ForgetDecompressed(host);  // what listing it decompressed (M18.5-02)
    }
    archive->Build();

    const QMutexLocker lock(&mutex_);
    // Held off while it was opened: closed, which the operation waits for.
    if (IsHeldOffLocked(host)) {
        error->kind = VfsError::Kind::Busy;
        return nullptr;
    }
    archive->last_used = Clock::now();
    if (generation != options_generation_) {
        RetireLocked({archive});
        return archive;  // made with options changed meanwhile: not kept
    }
    // What is known of its names, for choosing another encoding.
    NameEncoding& names = names_[host];
    names.legacy_names = archive->reader->HasLegacyNames();
    if (!names.chosen) {
        names.automatic = archive->reader->GetNameEncoding();
    }
    for (const std::shared_ptr<Archive>& other : open_) {
        if (is_it(other)) {
            other->last_used = archive->last_used;
            return other;  // another thread opened it meanwhile
        }
    }
    open_.prepend(archive);
    while (open_.size() > max_open_) {
        closing.append(open_.takeLast());
    }
    RetireLocked(closing);
    return archive;
}

}  // namespace tsuzuku
