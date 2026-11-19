#include "vfs/ArchiveBackend.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QTimeZone>

#include <algorithm>
#include <mutex>

#include "archive/ArchiveFactory.h"
#include "diagnostics/LogCategories.h"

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
    if (!segments.isEmpty()) {
        const QString& first = segments.first();
        if (first.size() == 2 && first[0].isLetter() && first[1] == u':') {
            segments.removeFirst();  // C:
        }
    }
    return segments;
}

QString CleanPath(const QString& name)
{
    return CleanSegments(name).join(u'/');
}

// name, or "name (2).jpg", "name (3).jpg", ... when it is taken.
QString UniqueName(const QString& folder, const QString& name, const QSet<QString>& taken)
{
    if (!taken.contains(JoinPath(folder, name))) {
        return name;
    }
    const qsizetype dot = name.lastIndexOf(u'.');
    const bool has_extension = dot > 0;
    const QString stem = has_extension ? name.left(dot) : name;
    const QString extension = has_extension ? name.mid(dot) : QString();
    for (int number = 2;; ++number) {
        const QString candidate = QStringLiteral("%1 (%2)%3").arg(stem).arg(number).arg(extension);
        if (!taken.contains(JoinPath(folder, candidate))) {
            return candidate;
        }
    }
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

    QSet<QString> taken;  // the paths of all folders and files
    folders.insert(QString(), {});
    // Makes the folders of segments[0, count) that are missing; their path.
    const auto make_folders = [&](const QStringList& segments, qsizetype count,
                                  const ArchiveEntry& entry) {
        QString parent;
        for (qsizetype i = 0; i < count; ++i) {
            const QString path = JoinPath(parent, segments[i]);
            if (!folders.contains(path)) {
                folders.insert(path, {});
                taken.insert(path);
                VfsNode node;
                node.path = VfsPath{host, path};
                node.name = segments[i];
                node.kind = NodeKind::Folder;
                node.modified = folder_dates.value(path, file_modified);
                if (segments[i].contains(QChar::ReplacementCharacter)) {
                    node.undecoded_name = entry.raw_name;
                    node.name_encoding = FilenameDecoder::DisplayNameOf(entry.name_encoding);
                }
                folders[parent].append(node);
            }
            parent = path;
        }
        return parent;
    };

    int undecoded = 0;
    for (qsizetype index = 0; index < entries.size(); ++index) {
        const ArchiveEntry& entry = entries[index];
        const QStringList segments = CleanSegments(entry.name);
        if (segments.isEmpty() || segments.first() == u"__MACOSX" ||
            std::any_of(segments.cbegin(), segments.cend(),
                        [](const QString& segment) { return IsHiddenName(segment); })) {
            continue;  // macOS's resource forks, hidden and system files
        }
        if (!entry.name_complete) {
            ++undecoded;
        }
        if (entry.folder) {
            make_folders(segments, segments.size(), entry);
            continue;
        }
        const QString parent = make_folders(segments, segments.size() - 1, entry);
        // Two entries with one path (or a file where a folder is): both stay,
        // the second numbered.
        const QString name = UniqueName(parent, segments.last(), taken);
        const QString path = JoinPath(parent, name);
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
        if (!entry.name_complete) {
            node.undecoded_name = entry.raw_name;
            node.name_encoding = FilenameDecoder::DisplayNameOf(entry.name_encoding);
        }
        folders[parent].append(node);
    }
    if (undecoded > 0) {
        qCWarning(lcArchive).noquote()
            << QStringLiteral("%1 names in %2 cannot be decoded completely as %3")
                   .arg(undecoded)
                   .arg(QDir::toNativeSeparators(host))
                   .arg(FilenameDecoder::DisplayNameOf(
                       std::find_if(entries.cbegin(), entries.cend(),
                                    [](const ArchiveEntry& entry) { return !entry.name_complete; })
                           ->name_encoding));
    }
}

ArchiveBackend::ArchiveBackend(const ArchiveOptions& options, int max_open,
                               std::chrono::milliseconds max_idle)
    : options_(options), max_open_(std::max(1, max_open)), max_idle_(max_idle)
{
    idle_timer_.setInterval(std::max(std::chrono::milliseconds(1000), max_idle_ / 2));
    QObject::connect(&idle_timer_, &QTimer::timeout, [this] { CloseIdle(); });
    idle_timer_.start();
}

ArchiveBackend::~ArchiveBackend() = default;

VfsListing ArchiveBackend::List(const VfsPath& container)
{
    VfsError error;
    const std::shared_ptr<Archive> archive = Get(container.host, &error);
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
    VfsData data;
    {
        const std::lock_guard lock(archive->reading);
        data = archive->reader->Read(*found, max_size);
    }
    if (data.error) {
        data.error->path = path;
    }
    return data;
}

void ArchiveBackend::SetOptions(const ArchiveOptions& options)
{
    QList<std::shared_ptr<Archive>> closing;  // closed outside the lock
    {
        const QMutexLocker lock(&mutex_);
        options_ = options;
        ++options_generation_;
        closing.swap(open_);
    }
}

ArchiveOptions ArchiveBackend::GetOptions() const
{
    const QMutexLocker lock(&mutex_);
    return options_;
}

void ArchiveBackend::CloseIdle()
{
    QList<std::shared_ptr<Archive>> closing;  // closed outside the lock
    {
        const QMutexLocker lock(&mutex_);
        const Clock::time_point now = Clock::now();
        for (qsizetype i = open_.size() - 1; i >= 0; --i) {
            // In use when another thread holds it too.
            if (open_[i].use_count() == 1 && now - open_[i]->last_used >= max_idle_) {
                closing.append(open_.takeAt(i));
            }
        }
    }
    if (!closing.isEmpty()) {
        qCDebug(lcArchive) << "Closing" << closing.size() << "archives not used for a while";
    }
}

int ArchiveBackend::GetOpenCount() const
{
    const QMutexLocker lock(&mutex_);
    return static_cast<int>(open_.size());
}

std::shared_ptr<ArchiveBackend::Archive> ArchiveBackend::Get(const QString& host, VfsError* error)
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
            break;
        }
        options = options_;
        generation = options_generation_;
    }

    // Opening may take long (a network drive): outside the lock, so that
    // the other archives can be used meanwhile.
    auto archive = std::make_shared<Archive>();
    archive->host = host;
    archive->file_size = size;
    archive->file_modified = modified;
    archive->reader = ArchiveFactory::Open(host, options, error);
    if (!archive->reader) {
        return nullptr;
    }
    archive->Build();

    const QMutexLocker lock(&mutex_);
    archive->last_used = Clock::now();
    if (generation != options_generation_) {
        return archive;  // made with options changed meanwhile: not kept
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
    return archive;
}

}  // namespace tsuzuku
