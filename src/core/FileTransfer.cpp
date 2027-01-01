#include "core/FileTransfer.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QSet>
#include <QStorageInfo>

#include <algorithm>
#include <filesystem>
#include <optional>
#include <system_error>
#include <utility>

#include "archive/SharedFile.h"
#include "core/FileJob.h"
#include "core/FileOperations.h"
#include "diagnostics/LogCategories.h"
#include "utils/Paths.h"
#include "vfs/VfsPath.h"

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/stat.h>
#endif

namespace tsuzuku {

namespace {

// How much of a file is copied at a time: the progress moves, and canceling
// works, within a large file (an archive).
constexpr qint64 kCopyBlockBytes = 1024 * 1024;

QString Native(const QString& path)
{
    return QDir::toNativeSeparators(path);
}

// A link to a folder is not followed when copying: it could lead anywhere,
// even to a folder that holds it. A shortcut of Windows is a file.
bool IsFolderLink(const QFileInfo& info)
{
    return info.isDir() && (info.isSymbolicLink() || info.isJunction());
}

bool IsFolder(const QFileInfo& info)
{
    return info.isDir() && !info.isShortcut();
}

// The path with its links resolved, to compare paths; as given when it is
// not there.
QString CanonicalPath(const QString& path)
{
    const QFileInfo info(path);
    const QString canonical = info.canonicalFilePath();
    return canonical.isEmpty() ? info.absoluteFilePath() : canonical;
}

// The path of the item itself, the links of its folders resolved: a link
// leads elsewhere, but goes alone (moved, deleted as a link).
QString ItemPath(const QString& path)
{
    const QFileInfo info(path);
    const QString folder = info.absolutePath();
    if (folder == info.absoluteFilePath()) {
        return CanonicalPath(path);  // the root
    }
    return QDir(CanonicalPath(folder)).filePath(info.fileName());
}

// Whether path is folder, or inside it, by their paths: what is at path as it
// is reached, folder the item itself (a link not followed: code review).
bool IsInsideByPath(const QString& path, const QString& folder)
{
    const QString child = CanonicalPath(path);
    QString parent = ItemPath(folder);
    if (child.compare(parent, kPathCase) == 0) {
        return true;
    }
    if (!parent.endsWith(u'/')) {
        parent += u'/';
    }
    return child.startsWith(parent, kPathCase);
}

// The ids of the item at path (FileTransfer::ItemIds): the system's, unless
// a test set its own.
std::function<std::optional<FileTransfer::ItemIds>(const QString&, bool)>& ItemIdsForTesting()
{
    static std::function<std::optional<FileTransfer::ItemIds>(const QString&, bool)> lookup;
    return lookup;
}

// The system's ids of the item at path: the volume and the item's number
// there. A link followed to what it leads to, or the link itself; nothing
// when it cannot be opened.
std::optional<FileTransfer::ItemIds> SystemItemIds(const QString& path, bool follow)
{
#ifdef Q_OS_WIN
    // A folder too.
    const HANDLE handle = CreateFileW(
        WindowsPath(path).c_str(), FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | (follow ? 0 : FILE_FLAG_OPEN_REPARSE_POINT), nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        return std::nullopt;
    }
    std::optional<FileTransfer::ItemIds> ids;
    FILE_ID_INFO id{};
    BY_HANDLE_FILE_INFORMATION information{};
    if (GetFileInformationByHandleEx(handle, FileIdInfo, &id, sizeof(id))) {
        ids =
            FileTransfer::ItemIds{QByteArray(reinterpret_cast<const char*>(&id.VolumeSerialNumber),
                                             sizeof(id.VolumeSerialNumber)),
                                  QByteArray(reinterpret_cast<const char*>(id.FileId.Identifier),
                                             sizeof(id.FileId.Identifier))};
    } else if (GetFileInformationByHandle(handle, &information)) {
        // A file system without numbers of 128 bits
        QByteArray item(reinterpret_cast<const char*>(&information.nFileIndexHigh),
                        sizeof(information.nFileIndexHigh));
        item.append(reinterpret_cast<const char*>(&information.nFileIndexLow),
                    sizeof(information.nFileIndexLow));
        ids = FileTransfer::ItemIds{
            QByteArray(reinterpret_cast<const char*>(&information.dwVolumeSerialNumber),
                       sizeof(information.dwVolumeSerialNumber)),
            item};
    }
    CloseHandle(handle);
    return ids;
#else
    struct stat status{};
    const QByteArray native = QFile::encodeName(path);
    if ((follow ? ::stat(native.constData(), &status) : ::lstat(native.constData(), &status)) !=
        0) {
        return std::nullopt;
    }
    return FileTransfer::ItemIds{
        QByteArray(reinterpret_cast<const char*>(&status.st_dev), sizeof(status.st_dev)),
        QByteArray(reinterpret_cast<const char*>(&status.st_ino), sizeof(status.st_ino))};
#endif
}

// What tells the item at path from all others: its volume and its number
// there, the same by any path to it (a link, a junction, which Qt's canonical
// path does not follow, a drive of subst, a short name, a mapped network
// drive; docs/milestones/M31-bug-fixes.md). Empty when it cannot be opened.
QByteArray IdentityOf(const QString& path, bool follow = true)
{
    const std::optional<FileTransfer::ItemIds> ids =
        ItemIdsForTesting() ? ItemIdsForTesting()(path, follow) : SystemItemIds(path, follow);
    // Some file systems number no item (SMB servers, WebDAV, FUSE): all are 0
    // there, which would make every item the same one (code review).
    if (!ids || std::all_of(ids->item.cbegin(), ids->item.cend(), [](char c) { return c == 0; })) {
        return {};
    }
    return ids->volume + ids->item;
}

// The identities of the item at path and of the folders it is in.
QSet<QByteArray> IdentitiesUpFrom(const QString& path)
{
    QSet<QByteArray> identities;
    QString at = QFileInfo(path).absoluteFilePath();
    for (int depth = 0; depth < 256; ++depth) {  // whatever a share's top does
        if (const QByteArray identity = IdentityOf(at); !identity.isEmpty()) {
            identities.insert(identity);
        }
        const QString parent = QFileInfo(at).absolutePath();
        if (parent == at) {
            break;  // the root
        }
        at = parent;
    }
    return identities;
}

// Whether path is folder, or inside it: by their paths, or as items of the
// file system (another path to folder, R2-B08). folder is what goes when it
// is replaced: its entry, the same name in the same folder (a hard link
// elsewhere is another entry); a link to a folder goes alone, a real folder
// with all it holds (code review).
bool IsInside(const QString& path, const QString& folder)
{
    if (IsInsideByPath(path, folder)) {
        return true;
    }
    const QFileInfo item(path);
    const QFileInfo target(folder);
    if (item.fileName().compare(target.fileName(), kPathCase) == 0) {
        const QByteArray at = IdentityOf(item.absolutePath());
        if (!at.isEmpty() && at == IdentityOf(target.absolutePath())) {
            return true;
        }
    }
    if (!IsFolder(target) || IsFolderLink(target)) {
        return false;
    }
    const QByteArray identity = IdentityOf(folder);
    return !identity.isEmpty() && IdentitiesUpFrom(item.absolutePath()).contains(identity);
}

// A name split where a number goes: a file's before its extension ("001"
// and ".jpg"), unless the name starts with the dot; a folder's at the end.
std::pair<QString, QString> SplitName(const QString& name, bool is_folder)
{
    const qsizetype dot = is_folder ? -1 : name.lastIndexOf(u'.');
    if (dot <= 0) {
        return {name, QString()};
    }
    return {name.left(dot), name.mid(dot)};
}

// Whether name is free in folder and not among taken (folded names of the
// items being pasted). Names that differ in case only count as the same:
// they are on Windows and, mostly, on macOS.
bool IsFree(const QString& folder, const QString& name, const QSet<QString>& taken)
{
    return !taken.contains(name.toCaseFolded()) && !ItemExists(QDir(folder).filePath(name));
}

// "001 - Copy.jpg", then "001 - Copy (2).jpg", as Explorer names a copy in the
// folder of the original.
QString FreeCopyName(const QString& folder, const QString& name, bool is_folder,
                     const QSet<QString>& taken)
{
    const auto [base, extension] = SplitName(name, is_folder);
    for (int number = 1;; ++number) {
        const QString candidate =
            (number == 1 ? QCoreApplication::translate("FileTransfer", "%1 - Copy").arg(base)
                         : QCoreApplication::translate("FileTransfer", "%1 - Copy (%2)")
                               .arg(base, QString::number(number))) +
            extension;
        if (IsFree(folder, candidate, taken)) {
            return candidate;
        }
    }
}

// "001 (2).jpg", "001 (3).jpg", ...: the item is kept next to one of the same
// name.
QString FreeNumberedName(const QString& folder, const QString& name, bool is_folder,
                         const QSet<QString>& taken)
{
    const auto [base, extension] = SplitName(name, is_folder);
    for (int number = 2;; ++number) {
        const QString candidate =
            QStringLiteral("%1 (%2)").arg(base, QString::number(number)) + extension;
        if (IsFree(folder, candidate, taken)) {
            return candidate;
        }
    }
}

// A file or folder of an item to copy.
struct Entry {
    QString path;  // inside the item, with '/'; empty for the item itself
    qint64 size = 0;
    QDateTime modified;  // a file's
    bool is_folder = false;
    bool is_folder_link = false;
    // Linux, macOS (M31.5): a pipe, a socket or a device, not copied (reading
    // a pipe waits for ever); a link leading nowhere, made again as it is.
    bool special = false;
    QString link_target;
    QString list_error;  // a folder whose items could not be listed: why
    // A folder's items left out of the listing: their names are not UTF-8
    // (FindNamesNotUtf8(), Linux)
    int names_not_utf8 = 0;
};

// Why the folder cannot be listed; empty when it can. QDir does not report
// errors: such a folder looks empty (M22: copied as an empty folder, its
// original was then deleted with all it held).
QString ListingError(const QFileInfo& folder)
{
    std::error_code code;
#ifdef Q_OS_WIN
    // As Qt lists it (M22's review: past 260 characters, an empty folder was
    // taken as one that cannot be listed).
    const std::filesystem::path path(WindowsPath(folder.absoluteFilePath()));
#else
    const std::filesystem::path path = folder.filesystemFilePath();
#endif
    const std::filesystem::directory_iterator items(path, code);
    // The message is in the system's language and code page.
    return code ? QString::fromLocal8Bit(code.message()) : QString();
}

// Lists the item at root (relative empty) and all it holds, each folder
// before what it holds.
void Scan(const QString& root, const QString& relative, QList<Entry>& entries)
{
    const QFileInfo info(relative.isEmpty() ? root : root + u'/' + relative);
    Entry entry;
    entry.path = relative;
    if (IsFolderLink(info)) {
        entry.is_folder_link = true;
        entries << entry;
        return;
    }
#ifndef Q_OS_WIN
    // As the item is, not what a link leads to (M31.5, 現況 2.4, 2.15).
    const QByteArray native = QFile::encodeName(info.filePath());
    struct stat status{};
    if (::lstat(native.constData(), &status) == 0) {
        struct stat target{};
        const bool leads = ::stat(native.constData(), &target) == 0;
        if (S_ISLNK(status.st_mode) && !leads) {
            entry.link_target = info.readSymLink();
            entries << entry;
            return;
        }
        if (leads && !S_ISREG(target.st_mode) && !S_ISDIR(target.st_mode)) {
            entry.special = true;
            entries << entry;
            return;
        }
    }
#endif
    if (!IsFolder(info)) {
        entry.size = info.size();
        entry.modified = info.lastModified();
        entries << entry;
        return;
    }
    entry.is_folder = true;
    if (QtChangesPath(info.filePath())) {
        entries << entry;  // Windows would list another: left out (CopyEntries())
        return;
    }
    const QStringList names =
        QDir(info.filePath())
            .entryList(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                       QDir::Name);
    if (names.isEmpty()) {
        entry.list_error = ListingError(info);
    }
    if (entry.list_error.isEmpty()) {
        // Not copied: a failure, as the folder that cannot be listed (R2-P23).
        entry.names_not_utf8 = FindNamesNotUtf8(info.filePath(), true).count;
    }
    entries << entry;
    for (const QString& name : names) {
        Scan(root, relative.isEmpty() ? name : relative + u'/' + name, entries);
    }
}

// Whether the file of entry is not as it was listed, and copied: another
// size or time, or a folder now. A link to a folder is never copied.
bool ChangedSince(const Entry& entry, const QFileInfo& info)
{
    return entry.is_folder_link || IsFolder(info) || info.size() != entry.size ||
           info.lastModified() != entry.modified;
}

// Writes all size bytes of data: a write cut short (a full disk, a file
// larger than FAT32 takes) is tried again for the rest, which fails with the
// system's reason; Qt sets none for one cut short (M31.5, 現況 2.2: "Unknown
// error").
bool WriteAll(QFile& file, const char* data, qint64 size)
{
    while (size > 0) {
        const qint64 written = file.write(data, size);
        if (written <= 0) {
            return false;
        }
        data += written;
        size -= written;
    }
    return true;
}

#ifdef Q_OS_WIN
// The hidden and system attributes of the item at from, given to the copy at
// to, as Explorer does (M31.5, 現況 2.3): Folder.jpg, desktop.ini stay
// hidden. Read-only goes with the permissions.
void KeepAttributes(const QString& from, const QString& to)
{
    const DWORD source = GetFileAttributesW(WindowsPath(from).c_str());
    if (source == INVALID_FILE_ATTRIBUTES) {
        return;
    }
    const DWORD keep = source & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM);
    const std::wstring copy = WindowsPath(to);
    const DWORD target = GetFileAttributesW(copy.c_str());
    if (keep != 0 && target != INVALID_FILE_ATTRIBUTES) {
        SetFileAttributesW(copy.c_str(), target | keep);
    }
}
#endif

// Deletes what was copied of the item at source, moved to another volume:
// its entries as listed before copying, what a folder holds before the
// folder, a folder only once it is empty (M22: listed again and deleted for
// good, what was put in it meanwhile went too, never copied), a file by
// itself and only as it was copied (M22's review: one still being written
// went, and one made a folder since went with all it held). False when
// anything is left: with the first reason in error, or with none when only
// what was put in or changed since stays.
bool DeleteCopied(const QString& source, const QList<Entry>& entries, QString* error)
{
    bool deleted = true;
    for (auto entry = entries.crbegin(); entry != entries.crend(); ++entry) {
        const QString path = entry->path.isEmpty() ? source : source + u'/' + entry->path;
        QString reason;
        bool kept = false;  // put in or changed since: stays, without a reason
        bool gone = false;
        if (entry->is_folder) {
            gone = RemoveEmptyFolder(path, &reason, &kept);
        } else if (entry->special) {
            kept = true;  // not copied: stays, the item says why (CopyEntries())
        } else if (!ItemExists(path)) {
            gone = true;  // deleted meanwhile
        } else if (ChangedSince(*entry, QFileInfo(path))) {
            kept = true;
        } else {
            gone = DeleteFileForGood(path, &reason);
        }
        if (gone) {
            continue;
        }
        deleted = false;
        if (!kept && error->isEmpty()) {
            *error =
                entry->path.isEmpty() ? reason : QStringLiteral("%1: %2").arg(Native(path), reason);
        }
    }
    return deleted;
}

// What an item takes: a change of its path, or copying it entry by entry.
struct ItemWork {
    const TransferItem* item = nullptr;
    bool rename = false;
    QList<Entry> entries;
    qint64 items = 0;
    qint64 bytes = 0;
};

// Lists the entries of the item of work, to copy them, and counts them.
void ListEntries(ItemWork& work)
{
    work.entries.clear();
    Scan(work.item->source, QString(), work.entries);
    work.items = work.entries.size();
    work.bytes = 0;
    for (const Entry& entry : std::as_const(work.entries)) {
        work.bytes += entry.size;
    }
}

// Pastes the items of one plan.
class Runner {
public:
    Runner(IFileSystemShell& shell, const FileTransfer::RenameFunction& rename,
           IJobControl& control, TransferResult& result)
        : shell_(shell),
          rename_(rename),
          control_(control),
          result_(result),
          move_(result.mode == TransferMode::Move)
    {
    }

    // Counts what the items hold, then pastes them.
    void Run(const QList<TransferItem>& items, const FileTransfer::SameVolumeCheck& same_volume,
             const QString& folder);

private:
    enum class Outcome { Done, Failed, Canceled };

    // work changes when an item to move by a change of its path is copied
    // after all: its entries, counted.
    Outcome RunItem(ItemWork& work);
    // Copies the entries of item. Failures are logged and the first is kept
    // in error; false when canceled. made: whether the copy of the item
    // itself was made by this run (and not by another program meanwhile).
    bool CopyEntries(const TransferItem& item, const QList<Entry>& entries, QString* error,
                     bool* made);
    // made: set once the file at to is made, before anything is written.
    Outcome CopyFile(const QString& from, const QString& to, QString* reason, bool* made);
    void Done(const TransferItem& item, bool in_part = false);
    Outcome Fail(const TransferItem& item, const QString& reason);

    IFileSystemShell& shell_;
    const FileTransfer::RenameFunction& rename_;
    IJobControl& control_;
    TransferResult& result_;
    const bool move_;
    FileProgress progress_;
    QByteArray buffer_;
};

void Runner::Run(const QList<TransferItem>& items, const FileTransfer::SameVolumeCheck& same_volume,
                 const QString& folder)
{
    qCInfo(lcVfs).noquote() << (move_ ? "Moving" : "Copying") << items.size() << "items to"
                            << Native(folder);
    QList<ItemWork> works;
    works.reserve(items.size());
    qint64 total_items = 0;  // not reported until all is counted
    // The volumes, by the folders an item goes from and to: asking the
    // system takes a while, and the items mostly share their folders.
    QHash<QString, bool> same_volumes;
    qint64 total_bytes = 0;
    for (const TransferItem& item : items) {
        if (control_.IsCanceled()) {
            break;
        }
        progress_.current = item.source;
        control_.Report(progress_);
        ItemWork work;
        work.item = &item;
        if (move_) {
            // Each to its own folder: moving back (undo) goes to several.
            const QString to = QFileInfo(item.target).absolutePath();
            const QString key = QFileInfo(item.source).absolutePath() + QChar(0) + to;
            auto known = same_volumes.constFind(key);
            if (known == same_volumes.cend()) {
                known = same_volumes.insert(key, same_volume(item.source, to));
            }
            work.rename = known.value();
        }
        if (work.rename) {
            work.items = 1;
        } else {
            ListEntries(work);
        }
        total_items += work.items;
        total_bytes += work.bytes;
        works << work;
    }
    if (control_.IsCanceled()) {
        result_.canceled = true;
        qCInfo(lcVfs) << (move_ ? "Moving" : "Copying") << "canceled before it started";
        return;
    }
    progress_.total_items = total_items;
    progress_.total_bytes = total_bytes;
    for (ItemWork& work : works) {
        const qint64 items_before = progress_.done_items;
        const qint64 bytes_before = progress_.done_bytes;
        if (control_.IsCanceled() || RunItem(work) == Outcome::Canceled) {
            result_.canceled = true;
            break;
        }
        // Through with the item, done or not: all of it counts.
        progress_.done_items = items_before + work.items;
        progress_.done_bytes = bytes_before + work.bytes;
        control_.Report(progress_);
    }
    if (result_.canceled) {
        qCInfo(lcVfs).noquote() << (move_ ? "Moving" : "Copying")
                                << "canceled:" << result_.done.size() << "of" << items.size()
                                << "items done";
    }
}

Runner::Outcome Runner::RunItem(ItemWork& work)
{
    const TransferItem& item = *work.item;
    progress_.current = item.source;
    control_.Report(progress_);
    // The item of the same name: to the trash when it is replaced, else it
    // is never written over (it took the name since the plan).
    if (ItemExists(item.target)) {
        if (!item.replace) {
            return Fail(item, QCoreApplication::translate(
                                  "FileTransfer", "An item with the same name is there already."));
        }
        if (IsInside(item.source, item.target)) {
            return Fail(item, QCoreApplication::translate(
                                  "FileTransfer", "It is inside the item it would replace."));
        }
        // The shell would trash the item of the name without the dot or space
        // at its end (docs/milestones/M31-bug-fixes.md).
        if (WindowsChangesPath(item.target)) {
            return Fail(item, NameChangedByWindowsText(item.target));
        }
        QString trash_path;
        QString error;
        if (!shell_.MoveToTrash(item.target, &trash_path, &error)) {
            return Fail(item, QCoreApplication::translate(
                                  "FileTransfer", "Cannot replace the item of the same name: %1")
                                  .arg(error));
        }
        result_.replaced.append({item.target, trash_path});
        qCInfo(lcVfs).noquote() << "Replaced, moved to the trash:" << Native(item.target);
    }
    if (work.rename) {
        // A change of its path, never a copy (M22: QFile::rename() copies a
        // file the system cannot rename, without progress or cancel).
        QString reason;
        bool cross_device = false;
        if (rename_(item.source, item.target, &reason, &cross_device)) {
            Done(item);
            return Outcome::Done;
        }
        if (!cross_device) {
            return Fail(item, reason);
        }
        // On another device all the same (M22's review: a subvolume of btrfs,
        // a folder of overlayfs): copied, as to another volume.
        qCInfo(lcVfs).noquote() << "Cannot move by a change of path, copying it:"
                                << Native(item.source) << "-" << reason;
        const qint64 counted = work.items;
        ListEntries(work);
        work.rename = false;
        progress_.total_items += work.items - counted;
        progress_.total_bytes += work.bytes;
        control_.Report(progress_);
    }

    QString error;
    // What is at the target is this run's only when it made it: another
    // program may take the name after the check above.
    bool made = false;
    const bool finished = CopyEntries(item, work.entries, &error, &made);
    const bool part_there = made && ItemExists(item.target);
    if (move_ && (!finished || !error.isEmpty())) {
        // Not all of it moved: none of it does. The source is as it was.
        QString cleanup_error;
        if (part_there && !DeleteForGood(item.target, &cleanup_error)) {
            qCWarning(lcVfs).noquote()
                << "Cannot delete the part copied:" << Native(item.target) << "-" << cleanup_error;
        }
        return finished ? Fail(item, error) : Outcome::Canceled;
    }
    if (!finished) {
        // What a canceled folder copy made stays; a file half copied is gone.
        if (part_there) {
            Done(item, true);
        }
        return Outcome::Canceled;
    }
    if (!error.isEmpty()) {
        if (part_there) {
            Done(item, true);  // the rest of the folder
        }
        return Fail(item, error);
    }
    if (move_) {
        // All of it is at the target: the source goes, not to the trash; what
        // was copied of it only.
        QString delete_error;
        if (!DeleteCopied(item.source, work.entries, &delete_error)) {
            // At both places now, the original perhaps in part: not moved,
            // and left as it is (the copy may hold what the original lost).
            if (delete_error.isEmpty()) {
                const bool folder = !work.entries.isEmpty() && work.entries.first().is_folder;
                return Fail(item, folder ? QCoreApplication::translate(
                                               "FileTransfer",
                                               "Copied. The original folder was not deleted "
                                               "because items in it were added or changed in "
                                               "the meantime.")
                                         : QCoreApplication::translate(
                                               "FileTransfer",
                                               "Copied. The original file was not deleted "
                                               "because it changed in the meantime."));
            }
            return Fail(item, QCoreApplication::translate(
                                  "FileTransfer", "Copied, but the original cannot be deleted: %1")
                                  .arg(delete_error));
        }
    }
    Done(item);
    return Outcome::Done;
}

bool Runner::CopyEntries(const TransferItem& item, const QList<Entry>& entries, QString* error,
                         bool* made)
{
    QStringList failed_folders;  // inside the item, ending with '/': what they hold is left out
    for (const Entry& entry : entries) {
        if (control_.IsCanceled()) {
            return false;
        }
        const QString from = entry.path.isEmpty() ? item.source : item.source + u'/' + entry.path;
        const QString to = entry.path.isEmpty() ? item.target : item.target + u'/' + entry.path;
        progress_.current = from;
        control_.Report(progress_);
        const bool left_out =
            std::any_of(failed_folders.cbegin(), failed_folders.cend(),
                        [&entry](const QString& folder) { return entry.path.startsWith(folder); });
        QString reason;
        if (left_out) {
            // Its folder failed, and says why.
        } else if (QtChangesPath(from)) {
            // Windows would write it as another, and a move delete another
            // (docs/milestones/M31-bug-fixes.md).
            reason = NameChangedByWindowsText(from);
            if (entry.is_folder) {
                failed_folders << entry.path + u'/';
            }
        } else if (entry.is_folder_link) {
            reason =
                QCoreApplication::translate("FileTransfer", "Links to folders are not copied.");
        } else if (entry.special) {
            reason = QCoreApplication::translate("FileTransfer",
                                                 "Pipes, sockets and devices are not copied.");
        } else if (!entry.link_target.isEmpty()) {
            if (QFile::link(entry.link_target, to)) {
                *made = *made || entry.path.isEmpty();
            } else {
                reason = qt_error_string();
            }
        } else if (entry.is_folder) {
            if (QDir().mkdir(to)) {
#ifdef Q_OS_WIN
                KeepAttributes(from, to);
#endif
                *made = *made || entry.path.isEmpty();
                if (!entry.list_error.isEmpty()) {
                    // Copied as it looked, empty: not all of it (M22).
                    reason = QCoreApplication::translate("FileTransfer",
                                                         "Its contents cannot be listed: %1")
                                 .arg(entry.list_error);
                } else if (entry.names_not_utf8 > 0) {
                    // The rest of it is copied; a move keeps all of it.
                    reason = NamesNotUtf8Text(entry.names_not_utf8);
                }
            } else {
                reason = qt_error_string();
                if (entry.path.isEmpty()) {
                    *error = reason;  // the item itself: nothing to copy into
                    return true;
                }
                failed_folders << entry.path + u'/';
            }
        } else {
            bool file_made = false;
            const Outcome copied = CopyFile(from, to, &reason, &file_made);
            *made = *made || (entry.path.isEmpty() && file_made);
            if (copied == Outcome::Canceled) {
                return false;
            }
        }
        if (!reason.isEmpty()) {
            if (!entry.path.isEmpty()) {
                qCWarning(lcVfs).noquote() << "Cannot copy" << Native(from) << ":" << reason;
            }
            if (error->isEmpty()) {
                *error = entry.path.isEmpty() ? reason
                                              : QStringLiteral("%1: %2").arg(Native(from), reason);
            }
        }
        ++progress_.done_items;
        progress_.done_bytes += left_out ? entry.size : 0;
    }
    return true;
}

Runner::Outcome Runner::CopyFile(const QString& from, const QString& to, QString* reason,
                                 bool* made)
{
    // Others may still rename, move and delete it while it is read (docs/
    // milestones/M29-search-covers-sort.md, 設計重點 7): its time and
    // permissions taken first.
    const QFileInfo source(from);
    const QDateTime modified = source.lastModified();
    const QFile::Permissions permissions = source.permissions();
    QFile in;
    VfsError error;
    if (!OpenSharedForReading(in, from, &error)) {
        *reason = error.detail;
        return Outcome::Failed;
    }
    QFile out(to);
    // Never over an item there.
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        *reason = out.errorString();
        return Outcome::Failed;
    }
    *made = true;
    if (buffer_.isEmpty()) {
        buffer_.resize(kCopyBlockBytes);
    }
    for (;;) {
        if (control_.IsCanceled()) {
            out.remove();
            return Outcome::Canceled;
        }
        const qint64 read = in.read(buffer_.data(), buffer_.size());
        if (read == 0) {
            break;
        }
        if (read < 0 || !WriteAll(out, buffer_.constData(), read)) {
            *reason = read < 0 ? in.errorString() : out.errorString();
            out.remove();
            return Outcome::Failed;
        }
        progress_.done_bytes += read;
        control_.Report(progress_);
    }
    // All written before the time is set, or writing would change it.
    if (!out.flush()) {
        *reason = out.errorString();
        out.remove();
        return Outcome::Failed;
    }
    if (modified.isValid() && !out.setFileTime(modified, QFileDevice::FileModificationTime)) {
        qCDebug(lcVfs).noquote() << "Cannot keep the time of" << Native(to);
    }
    out.close();
    if (out.error() != QFileDevice::NoError) {
        *reason = out.errorString();
        out.remove();
        return Outcome::Failed;
    }
    // A read-only original gives a read-only copy, as in Explorer.
    QFile::setPermissions(to, permissions);
#ifdef Q_OS_WIN
    KeepAttributes(from, to);
#endif
    return Outcome::Done;
}

void Runner::Done(const TransferItem& item, bool in_part)
{
    result_.done.append({item.source, item.target});
    if (in_part) {
        qCInfo(lcVfs).noquote() << "Copied in part:" << Native(item.source) << "->"
                                << Native(item.target);
        return;
    }
    qCInfo(lcVfs).noquote() << (move_ ? "Moved:" : "Copied:") << Native(item.source) << "->"
                            << Native(item.target);
}

Runner::Outcome Runner::Fail(const TransferItem& item, const QString& reason)
{
    result_.failed.append({item.source, reason});
    qCWarning(lcVfs).noquote() << (move_ ? "Cannot move" : "Cannot copy") << Native(item.source)
                               << "to" << Native(item.target) << ":" << reason;
    return Outcome::Failed;
}

}  // namespace

QByteArray FileTransfer::ItemIdentity(const QString& path, bool follow)
{
    return IdentityOf(path, follow);
}

FileTransfer::FileTransfer(IFileSystemShell& shell, SameVolumeCheck same_volume,
                           RenameFunction rename)
    : shell_(shell), same_volume_(std::move(same_volume)), rename_(std::move(rename))
{
}

TransferPlan FileTransfer::Plan(const QStringList& sources, const QString& folder,
                                TransferMode mode)
{
    TransferPlan plan;
    plan.mode = mode;
    plan.folder = folder;
    // Named by the last part of the path, also with separators at its end
    // ("a/第1卷/" from another program). None is left of a whole drive or
    // share: it has no name to paste it as (M22: its name was empty, and its
    // target the folder pasted into).
    QStringList paths;
    for (const QString& source : sources) {
        const QString path = QDir::cleanPath(QDir::fromNativeSeparators(source));
        // A share keeps its name, "//server/share" (M22's review).
        if (QFileInfo(path).fileName().isEmpty() || IsRootPath(path)) {
            plan.problem = TransferProblem::RootOfAVolume;
            plan.problem_path = source;
            return plan;
        }
        paths << path;
    }
    // An item in a folder also given goes with it (docs/milestones/
    // M31-bug-fixes.md).
    paths = OutermostPaths(paths);
    // Windows would read, write and delete other items (docs/milestones/
    // M31-bug-fixes.md).
    QStringList named = paths;
    named << folder;
    for (const QString& path : std::as_const(named)) {
        if (QtChangesPath(path)) {
            plan.problem = TransferProblem::NameChangedByWindows;
            plan.problem_path = path;
            return plan;
        }
    }
    // The folder and those it is in, as items of the file system, looked up
    // once for all the items: also by another path to them (R2-B08).
    std::optional<QSet<QByteArray>> folder_and_up;
    for (const QString& source : std::as_const(paths)) {
        if (!QFileInfo(source).isDir()) {
            continue;
        }
        bool into_itself = IsInsideByPath(folder, source);
        if (!into_itself) {
            if (!folder_and_up) {
                folder_and_up = IdentitiesUpFrom(folder);
            }
            // The item itself: a link goes alone (code review).
            const QByteArray identity = IdentityOf(source, false);
            into_itself = !identity.isEmpty() && folder_and_up->contains(identity);
        }
        if (into_itself) {
            plan.problem = TransferProblem::IntoItself;
            plan.problem_path = source;
            return plan;
        }
    }
    const QByteArray folder_identity = IdentityOf(folder);
    QHash<QString, bool> same_folder;  // the folders of the items: most items share one
    QSet<QString> taken;               // the names given to the items, folded
    for (const QString& source : std::as_const(paths)) {
        const QFileInfo info(source);
        const QString from = info.absolutePath();
        auto known = same_folder.constFind(from);
        if (known == same_folder.constEnd()) {
            known = same_folder.insert(
                from, CanonicalPath(from).compare(CanonicalPath(folder), kPathCase) == 0 ||
                          (!folder_identity.isEmpty() && IdentityOf(from) == folder_identity));
        }
        const bool next_to_itself = *known;
        if (next_to_itself && mode == TransferMode::Move) {
            continue;  // where it is already
        }
        TransferItem item;
        item.source = source;
        QString name = info.fileName();
        if (next_to_itself) {
            name = FreeCopyName(folder, name, info.isDir(), taken);
        } else if (taken.contains(name.toCaseFolded())) {
            // Two items of the same name from different folders.
            name = FreeNumberedName(folder, name, info.isDir(), taken);
        } else {
            item.conflict = ItemExists(QDir(folder).filePath(name));
        }
        item.target = QDir(folder).filePath(name);
        taken.insert(name.toCaseFolded());
        plan.items << item;
    }
    return plan;
}

QStringList FileTransfer::OutermostPaths(const QStringList& paths)
{
    // Each path looked up once: a selection of thousands of items.
    const auto key = [](const QString& path) {
        // As written, links not followed: a link goes alone (deleted as a
        // link, a folder's never copied), what its folder holds is not in it
        // (code review).
        const QString written = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        return kPathCase == Qt::CaseInsensitive ? written.toCaseFolded() : written;
    };
    QStringList keys;
    keys.reserve(paths.size());
    for (const QString& path : paths) {
        keys << key(path);
    }
    const QSet<QString> all(keys.cbegin(), keys.cend());
    QSet<QString> kept;
    QStringList outermost;
    for (qsizetype i = 0; i < paths.size(); ++i) {
        const QString& at = keys.at(i);
        bool inside = kept.contains(at);  // given again
        for (qsizetype slash = at.lastIndexOf(u'/'); !inside && slash > 0;
             slash = at.lastIndexOf(u'/', slash - 1)) {
            inside = all.contains(at.left(slash));
        }
        if (!inside) {
            outermost << paths.at(i);
            kept.insert(at);
        }
    }
    return outermost;
}

bool FileTransfer::ResolveConflicts(TransferPlan& plan, const ConflictDecider& decide)
{
    int others =
        static_cast<int>(std::count_if(plan.items.cbegin(), plan.items.cend(),
                                       [](const TransferItem& item) { return item.conflict; }));
    QSet<QString> taken;  // the names of all the items: a new one must differ
    for (const TransferItem& item : std::as_const(plan.items)) {
        taken.insert(QFileInfo(item.target).fileName().toCaseFolded());
    }
    QList<TransferItem> items;
    items.reserve(plan.items.size());
    for (TransferItem item : std::as_const(plan.items)) {
        if (!item.conflict) {
            items << item;
            continue;
        }
        --others;
        const std::optional<ConflictChoice> choice = decide(item, others);
        if (!choice) {
            return false;
        }
        if (*choice == ConflictChoice::Skip) {
            continue;
        }
        item.conflict = false;
        if (*choice == ConflictChoice::Replace) {
            item.replace = true;
        } else {
            const QString name = FreeNumberedName(plan.folder, QFileInfo(item.target).fileName(),
                                                  QFileInfo(item.source).isDir(), taken);
            taken.insert(name.toCaseFolded());
            item.target = QDir(plan.folder).filePath(name);
        }
        items << item;
    }
    plan.items = items;
    return true;
}

TransferResult FileTransfer::Run(const TransferPlan& plan, IJobControl& control)
{
    TransferResult result;
    result.mode = plan.mode;
    if (plan.problem != TransferProblem::None || plan.items.isEmpty()) {
        return result;
    }
    Runner(shell_, rename_, control, result).Run(plan.items, same_volume_, plan.folder);
    return result;
}

void FileTransfer::SetItemIdsForTesting(
    std::function<std::optional<ItemIds>(const QString& path, bool follow)> lookup)
{
    ItemIdsForTesting() = std::move(lookup);
}

bool FileTransfer::OnSameVolume(const QString& source, const QString& folder)
{
    // The volume of the folder that holds source: a link moves by itself.
    const QStorageInfo from(QFileInfo(source).absolutePath());
    const QStorageInfo to(folder);
    return from.isValid() && to.isValid() && from.device() == to.device() &&
           from.rootPath().compare(to.rootPath(), kPathCase) == 0;
}

}  // namespace tsuzuku
