#include "core/FileOperations.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QUrl>

#include "core/FileJob.h"
#include "diagnostics/LogCategories.h"
#include "utils/Paths.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <shlobj.h>
#include <windows.h>

#include <vector>
#else
#include <fcntl.h>     // AT_FDCWD
#include <sys/stat.h>  // lstat()
#include <unistd.h>    // linkat(), unlink()

#include <cerrno>
#include <cstdio>  // renameat2(), renamex_np()
#endif

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#endif

namespace tsuzuku {

namespace {

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
// ShowItemsCall over the session bus: the file manager may be started for it
// first, which D-Bus waits for (its default time).
bool CallShowItems(const QStringList& uris, std::function<void(bool)> done)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) {
        return false;
    }
    QDBusMessage message = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.FileManager1"),
        QStringLiteral("/org/freedesktop/FileManager1"),
        QStringLiteral("org.freedesktop.FileManager1"), QStringLiteral("ShowItems"));
    message << uris << QString();  // no startup notification
    auto* watcher =
        new QDBusPendingCallWatcher(bus.asyncCall(message), QCoreApplication::instance());
    QObject::connect(watcher, &QDBusPendingCallWatcher::finished, watcher,
                     [done = std::move(done)](QDBusPendingCallWatcher* call) {
                         if (call->isError()) {
                             qCInfo(lcVfs).noquote() << "The file manager did not show the items:"
                                                     << call->error().message();
                         }
                         done(!call->isError());
                         call->deleteLater();
                     });
    return true;
}
#endif

QStringList NativePaths(const QStringList& paths)
{
    QStringList native;
    native.reserve(paths.size());
    for (const QString& path : paths) {
        native << QDir::toNativeSeparators(path);
    }
    return native;
}

// What the trash keeps of the item at trash_path so that it lists it, if
// anything: it goes when the item leaves the trash.
QString TrashRecordOf(const QString& trash_path)
{
#if defined(Q_OS_WIN)
    // $R... is the item, $I... with the same name otherwise its record.
    const QFileInfo info(trash_path);
    if (!info.fileName().startsWith(QLatin1String("$R"))) {
        return QString();
    }
    return info.dir().filePath(QStringLiteral("$I") + info.fileName().mid(2));
#elif defined(Q_OS_MACOS)
    Q_UNUSED(trash_path);
    return QString();
#else
    // freedesktop.org: files/<name> is the item, info/<name>.trashinfo its record.
    const QFileInfo info(trash_path);
    QDir trash = info.dir();
    if (trash.dirName() != QLatin1String("files") || !trash.cdUp()) {
        return QString();
    }
    return trash.filePath(QStringLiteral("info/%1.trashinfo").arg(info.fileName()));
#endif
}

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
// Where the item at trash_path came from, as its record says (freedesktop.org:
// "Path=", URL-encoded; absolute in the home trash, from the top folder of
// the volume in a volume's own).
struct TrashRecord {
    QString path;  // as written; empty when it does not say
    QString top;   // the top folder of the volume whose trash it is
};

TrashRecord ReadTrashRecord(const QString& trash_path)
{
    const QString record = TrashRecordOf(trash_path);
    QFile file(record);
    if (record.isEmpty() || !file.open(QIODevice::ReadOnly)) {
        return {};
    }
    const QList<QByteArray> lines = file.read(64 * 1024).split('\n');
    for (const QByteArray& line : lines) {
        if (!line.startsWith("Path=")) {
            continue;
        }
        // <top>/.Trash-<uid>/info or <top>/.Trash/<uid>/info.
        QDir top = QFileInfo(record).dir();
        top.cdUp();
        top.cdUp();
        if (top.dirName() == QLatin1String(".Trash")) {
            top.cdUp();
        }
        return {QUrl::fromPercentEncoding(line.mid(5).trimmed()), top.absolutePath()};
    }
    return {};
}

// Whether record says its item came from path: the same path. Qt writes the
// path given, in a volume's trash cut by the length of the volume's top folder,
// also when it leads there through a link from elsewhere (QFileSystemEngine::
// moveFileToTrash()); another program may write where the link leads, the
// same folder by another path (code review).
bool RecordSaysFrom(const TrashRecord& record, const QString& path)
{
    if (record.path.isEmpty()) {
        return true;  // it does not say
    }
    const QString cleaned = QDir::cleanPath(path);
    const bool absolute = QDir::isAbsolutePath(record.path);
    const QString from =
        QDir::cleanPath(absolute ? record.path : QDir(record.top).filePath(record.path));
    if (from == cleaned) {
        return true;
    }
    if (!absolute && cleaned.mid(record.top.size() + 1) == record.path) {
        return true;
    }
    const QFileInfo item(cleaned);
    const QFileInfo recorded(from);
    if (item.fileName() != recorded.fileName()) {
        return false;
    }
    const QString folder = QFileInfo(item.absolutePath()).canonicalFilePath();
    return !folder.isEmpty() && folder == QFileInfo(recorded.absolutePath()).canonicalFilePath();
}
#endif

// Whether the file system takes name as the name of an item (not empty).
bool IsValidName(const QString& name)
{
    if (name == QLatin1String(".") || name == QLatin1String("..") || name.contains(u'/')) {
        return false;
    }
#ifdef Q_OS_WIN
    for (const QChar c : name) {
        if (c.unicode() < 0x20 || QStringLiteral("\\:*?\"<>|").contains(c)) {
            return false;
        }
    }
    // Windows drops a dot at the end, and keeps the names of devices, also
    // with an extension (nul.txt).
    if (name.endsWith(u'.')) {
        return false;
    }
    const QString base = name.section(u'.', 0, 0).toUpper();
    if (base == QLatin1String("CON") || base == QLatin1String("PRN") ||
        base == QLatin1String("AUX") || base == QLatin1String("NUL")) {
        return false;
    }
    if (base.size() == 4 &&
        (base.startsWith(QLatin1String("COM")) || base.startsWith(QLatin1String("LPT"))) &&
        base.back().isDigit()) {
        return false;
    }
#else
    if (name.contains(QChar(0))) {
        return false;
    }
#endif
    return true;
}

#ifdef Q_OS_WIN
// Windows refuses to delete a read-only file or folder; the user asked for
// it. False when it was not read-only, or stays so. The attribute itself:
// Qt does not report it for folders.
bool MakeWritable(const QString& path)
{
    const std::wstring native = WindowsPath(path);  // also past 260 characters (M22's review)
    const wchar_t* name = native.c_str();
    const DWORD attributes = GetFileAttributesW(name);
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_READONLY) != 0 &&
           SetFileAttributesW(name, attributes & ~DWORD(FILE_ATTRIBUTE_READONLY)) != 0;
}
#endif

// Deletes path for good: a folder with all it holds, a link by itself. Goes on
// after a failure, so that as much as possible is deleted; error keeps the
// first failure, with the path of the item inside top that failed.
bool DeleteTree(const QString& path, const QString& top, QString* error)
{
    const auto fail = [&path, &top, error](const QString& reason) {
        if (error->isEmpty()) {
            *error = path == top
                         ? reason
                         : QStringLiteral("%1: %2").arg(QDir::toNativeSeparators(path), reason);
        }
        return false;
    };
    // Windows would delete the item of the name without the dot at its end
    // (docs/milestones/M31-bug-fixes.md).
    if (QtChangesPath(path)) {
        return fail(NameChangedByWindowsText(path));
    }
    const QFileInfo info(path);
    const bool link = info.isSymbolicLink() || info.isJunction();
    // A shortcut (.lnk) is a file, though QFileInfo follows it to the folder
    // it leads to (M22).
    if (info.isDir() && !link && !info.isShortcut()) {
        // Qt lists no name that is not UTF-8 (Linux): those items stay, and the
        // folder with them; the reason says why, not "Directory not empty"
        // (docs/milestones/M31-bug-fixes.md).
        const int not_utf8 = FindNamesNotUtf8(path, true).count;
        bool deleted = not_utf8 == 0 || fail(NamesNotUtf8Text(not_utf8));
        const QFileInfoList entries = QDir(path).entryInfoList(
            QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
        for (const QFileInfo& entry : entries) {
            deleted = DeleteTree(entry.filePath(), top, error) && deleted;
        }
        if (!deleted) {
            return false;
        }
        if (QDir().rmdir(path)) {
            return true;
        }
        const QString reason = qt_error_string();
#ifdef Q_OS_WIN
        if (MakeWritable(path) && QDir().rmdir(path)) {
            return true;
        }
#endif
        return fail(reason);
    }
    QFile file(path);
    if (file.remove()) {
        return true;
    }
    const QString reason = file.errorString();
#ifdef Q_OS_WIN
    // A link to a folder is removed as a folder (the link, not its target).
    if (link && QDir().rmdir(path)) {
        return true;
    }
    if (!link && MakeWritable(path) && file.remove()) {
        return true;
    }
#endif
    return fail(reason);
}

#ifdef Q_OS_WIN
// Opens folder in Explorer with files selected, which the command line of
// explorer.exe cannot do for more than one file.
bool ShowInExplorer(const QString& folder, const QStringList& files)
{
    const HRESULT com = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const auto item_of = [](const QString& path) {
        return ILCreateFromPathW(
            reinterpret_cast<const wchar_t*>(QDir::toNativeSeparators(path).utf16()));
    };
    bool shown = false;
    if (PIDLIST_ABSOLUTE folder_item = item_of(folder)) {
        std::vector<PIDLIST_ABSOLUTE> items;
        for (const QString& file : files) {
            if (PIDLIST_ABSOLUTE item = item_of(file)) {
                items.push_back(item);
            }
        }
        // The items to select, as the constant pointers the function takes.
        std::vector<PCUITEMID_CHILD> selected(items.begin(), items.end());
        shown = SUCCEEDED(SHOpenFolderAndSelectItems(
            folder_item, static_cast<UINT>(selected.size()), selected.data(), 0));
        for (PIDLIST_ABSOLUTE item : items) {
            ILFree(item);
        }
        ILFree(folder_item);
    }
    if (SUCCEEDED(com)) {
        CoUninitialize();
    }
    return shown;
}
#endif

}  // namespace

bool DeleteForGood(const QString& path, QString* error)
{
    error->clear();
    return DeleteTree(path, path, error);
}

bool IsAccessDenied(const QString& reason)
{
#ifdef Q_OS_WIN
    // Qt's file functions give the message only, not the code.
    static const QString denied = qt_error_string(ERROR_ACCESS_DENIED).trimmed();
    return !denied.isEmpty() && reason.contains(denied);
#else
    static_cast<void>(reason);
    return false;
#endif
}

bool DeleteFileForGood(const QString& path, QString* error)
{
    // QFile::remove() removes no folder.
    QFile file(path);
    if (file.remove()) {
        return true;
    }
    *error = file.errorString();
#ifdef Q_OS_WIN
    if (MakeWritable(path) && file.remove()) {
        error->clear();
        return true;
    }
#endif
    return false;
}

bool RemoveEmptyFolder(const QString& path, QString* error, bool* not_empty)
{
    *not_empty = false;
    if (QDir().rmdir(path)) {
        return true;
    }
    const QString reason = qt_error_string();
    if (!QDir(path).isEmpty(QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden |
                            QDir::System)) {
        *not_empty = true;
        return false;
    }
#ifdef Q_OS_WIN
    if (MakeWritable(path) && QDir().rmdir(path)) {
        return true;
    }
#endif
    *error = reason;
    return false;
}

#ifndef Q_OS_WIN
namespace {

// rename() that refuses an item at target; errno set when false.
bool RenameNoReplace(const QString& path, const QString& target)
{
    const QByteArray from = QFile::encodeName(path);
    const QByteArray to = QFile::encodeName(target);
#ifdef Q_OS_MACOS
    if (renamex_np(from.constData(), to.constData(), RENAME_EXCL) == 0) {
        return true;
    }
    // FAT, exFAT, SMB (M22's review: nothing there could be renamed).
    if (errno != ENOTSUP && errno != EINVAL) {
        return false;
    }
#else
    if (renameat2(AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), RENAME_NOREPLACE) == 0) {
        return true;
    }
    // NFS, 9p (WSL's drives), file systems of FUSE.
    if (errno != EINVAL && errno != ENOSYS) {
        return false;
    }
#endif
    return RenameWithoutReplacing(path, target);
}

}  // namespace

bool RenameWithoutReplacing(const QString& path, const QString& target)
{
    const QByteArray from = QFile::encodeName(path);
    const QByteArray to = QFile::encodeName(target);
    // As Qt does (M22's review: checked first and then renamed, an item that
    // took the name in between was replaced). A link to a link, not to what
    // it points to.
    if (linkat(AT_FDCWD, from.constData(), AT_FDCWD, to.constData(), 0) == 0) {
        if (unlink(from.constData()) == 0) {
            return true;
        }
        const int error = errno;
        unlink(to.constData());
        errno = error;
        return false;
    }
    switch (errno) {
        case EACCES:
        case EEXIST:
        case ENAMETOOLONG:
        case ENOENT:
        case ENOTDIR:
        case EROFS:
        case EXDEV:
            return false;  // renaming fails the same way
        default:
            break;
    }
    // A folder, or a file system without such links: checked first.
    if (ItemExists(target)) {
        errno = EEXIST;
        return false;
    }
    return ::rename(from.constData(), to.constData()) == 0;
}
#endif

bool RenameItem(const QString& path, const QString& target, QString* error, bool* cross_device)
{
    if (cross_device) {
        *cross_device = false;
    }
#ifdef Q_OS_WIN
    // Without MOVEFILE_COPY_ALLOWED (no copy) or MOVEFILE_REPLACE_EXISTING.
    // Changing only the case is a rename of the same item.
    if (MoveFileExW(WindowsPath(path).c_str(), WindowsPath(target).c_str(), 0)) {
        return true;
    }
    const DWORD code = GetLastError();
    if (cross_device) {
        *cross_device = code == ERROR_NOT_SAME_DEVICE;
    }
    *error = qt_error_string(static_cast<int>(code));
    return false;
#else
    // Changing only the case where the case does not count (macOS, FAT): the
    // target is this item. Through another name, as Qt does: straight to it
    // is refused as taken, or does nothing.
    if (IsSameItem(target, path)) {
        for (int attempt = 0; attempt < 16; ++attempt) {
            const QString between =
                QStringLiteral("%1.%2.rename").arg(path, QString::number(attempt));
            if (!RenameNoReplace(path, between)) {
                continue;
            }
            if (RenameNoReplace(between, target)) {
                return true;
            }
            *error = qt_error_string(errno);
            RenameNoReplace(between, path);  // back
            return false;
        }
    }
    if (RenameNoReplace(path, target)) {
        return true;
    }
    const int code = errno;
    if (cross_device) {
        *cross_device = code == EXDEV;
    }
    *error = qt_error_string(code);
    return false;
#endif
}

bool IsSameItem(const QString& a, const QString& b)
{
#ifdef Q_OS_WIN
    return QFileInfo(a) == QFileInfo(b);
#else
    if (a.compare(b, Qt::CaseInsensitive) != 0) {
        return false;  // other names, even of the same file
    }
    struct stat first{};
    struct stat second{};
    return ::lstat(QFile::encodeName(a).constData(), &first) == 0 &&
           ::lstat(QFile::encodeName(b).constData(), &second) == 0 &&
           first.st_dev == second.st_dev && first.st_ino == second.st_ino;
#endif
}

bool ShowItemsInFileManager(const QString& folder, const QStringList& files,
                            const ShowItemsCall& call,
                            const std::function<bool(const QString&)>& open_folder)
{
    if (!files.isEmpty()) {
        QStringList uris;
        for (const QString& file : files) {
            uris << QString::fromLatin1(QUrl::fromLocalFile(file).toEncoded());
        }
        const auto shown = [folder, open_folder](bool done) {
            if (!done && !open_folder(folder)) {
                qCWarning(lcVfs).noquote()
                    << "Cannot open the folder" << QDir::toNativeSeparators(folder);
            }
        };
        if (call(uris, shown)) {
            return true;
        }
    }
    return open_folder(folder);
}

bool SystemShell::MoveToTrash(const QString& path, QString* trash_path, QString* error)
{
    // Qt does not delete for good what the system cannot put in the trash
    // (docs/milestones/M6-thumbnail-mode.md, 檔案操作).
    trash_path->clear();
    QFile file(path);
    if (file.moveToTrash()) {
        // Now the item in the trash, when the system told where it went.
        if (file.fileName() != path) {
            *trash_path = file.fileName();
        }
        return true;
    }
    *error = file.errorString();
    return false;
}

bool SystemShell::RestoreFromTrash(const QString& trash_path, const QString& path, QString* error)
{
    error->clear();
    if (trash_path.isEmpty() || !ItemExists(trash_path)) {
#ifdef Q_OS_WIN
        *error =
            QCoreApplication::translate("FileOperations", "It is not in the Recycle Bin any more.");
#else
        *error = QCoreApplication::translate("FileOperations", "It is not in the Trash any more.");
#endif
        return false;
    }
    if (ItemExists(path)) {
        *error = QCoreApplication::translate("FileOperations",
                                             "An item with the same name is there already.");
        return false;
    }
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
    // Another item of the same name, which went in after the trash was
    // emptied (docs/milestones/M31-bug-fixes.md): its record says it came
    // from elsewhere.
    if (!RecordSaysFrom(ReadTrashRecord(trash_path), path)) {
        *error = QCoreApplication::translate("FileOperations", "It is not in the Trash any more.");
        return false;
    }
#endif
    if (!QDir().mkpath(QFileInfo(path).absolutePath())) {
        *error = qt_error_string();
        return false;
    }
    // In the trash of its own volume: a change of path, never a copy (M22).
    if (!RenameItem(trash_path, path, error)) {
        return false;
    }
    const QString record = TrashRecordOf(trash_path);
    if (!record.isEmpty() && QFileInfo::exists(record) && !QFile::remove(record)) {
        qCWarning(lcVfs).noquote()
            << "Restored, but the trash still lists it:" << QDir::toNativeSeparators(record);
    }
    return true;
}

bool SystemShell::DeletePermanently(const QString& path, QString* error)
{
    return DeleteForGood(path, error);
}

bool SystemShell::ShowInFileManager(const QString& folder, const QStringList& files)
{
#if defined(Q_OS_WIN)
    return ShowInExplorer(folder, files);
#elif defined(Q_OS_MACOS)
    if (files.isEmpty()) {
        return QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
    }
    return QProcess::startDetached(QStringLiteral("open"), {QStringLiteral("-R"), files.first()});
#else
    // The freedesktop.org interface that file managers offer; the folder
    // alone when none answers.
    return ShowItemsInFileManager(folder, files, CallShowItems, [](const QString& path) {
        return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
    });
#endif
}

bool SystemShell::OpenWithAssociatedProgram(const QString& path)
{
    return QDesktopServices::openUrl(QUrl::fromLocalFile(path));
}

bool SystemShell::StartProgram(const QString& program, const QStringList& arguments)
{
    return QProcess::startDetached(program, arguments);
}

DeleteResult FileOperations::Delete(const QStringList& paths, bool use_trash, IJobControl* control)
{
    DeleteResult result;
    FileProgress progress;
    progress.total_items = paths.size();
    for (const QString& path : paths) {
        if (control != nullptr) {
            progress.current = path;
            control->Report(progress);
            if (control->IsCanceled()) {
                result.canceled = true;
                break;
            }
        }
        ++progress.done_items;
        QString error;
        QString trash_path;
        // Windows would delete the item of the name without the dot at its
        // end: the shell (the trash) also without a space at its end (docs/
        // milestones/M31-bug-fixes.md).
        const bool changed = use_trash ? WindowsChangesPath(path) : QtChangesPath(path);
        if (changed) {
            error = NameChangedByWindowsText(path);
        }
        const bool done = !changed && (use_trash ? shell_.MoveToTrash(path, &trash_path, &error)
                                                 : shell_.DeletePermanently(path, &error));
        if (done) {
            result.deleted << path;
            if (use_trash) {
                result.trashed.append({path, trash_path});
            }
            continue;
        }
        result.failed.append({path, error});
        qCWarning(lcVfs).noquote() << (use_trash ? "Cannot move to the trash:" : "Cannot delete:")
                                   << QDir::toNativeSeparators(path) << "-" << error;
    }
    if (!result.deleted.isEmpty()) {
        qCInfo(lcVfs).noquote() << (use_trash ? "Moved to the trash:" : "Deleted for good:")
                                << NativePaths(result.deleted).join(QStringLiteral("; "));
    }
    if (result.canceled) {
        qCInfo(lcVfs).noquote() << "Deleting canceled:" << result.deleted.size() << "of"
                                << paths.size() << "items deleted";
    }
    return result;
}

bool FileOperations::ShowInFileManager(const QString& folder, const QStringList& files)
{
    // Nothing chosen: the folder itself, opened, on every system (M31.5,
    // 現況 2.5: Explorer opened the one above it, the folder selected).
    if (files.isEmpty() ? shell_.OpenWithAssociatedProgram(folder)
                        : shell_.ShowInFileManager(folder, files)) {
        return true;
    }
    qCWarning(lcVfs).noquote() << "Cannot show in the file manager:"
                               << QDir::toNativeSeparators(folder);
    return false;
}

namespace {

// The program a shortcut to it points to: Windows starts programs, not
// shortcuts (docs/milestones/M24-core-fixes.md); program otherwise.
QString ProgramOf(const QString& program)
{
#ifdef Q_OS_WIN
    const QFileInfo info(program);
    if (info.isShortcut()) {
        return info.symLinkTarget();
    }
#endif
    return program;
}

}  // namespace

std::optional<FileOperations::ExternalProgram> FileOperations::ParseExternalProgram(
    const QString& setting)
{
    // The quotes around a path (Explorer's "Copy as path" gives them) are not
    // part of its name (docs/milestones/M30-startup-history.md, M30-07).
    const QString trimmed = setting.trimmed();
    ExternalProgram parsed;
    if (trimmed.startsWith(u'"')) {
        const qsizetype end = trimmed.indexOf(u'"', 1);
        if (end < 0) {
            return std::nullopt;
        }
        parsed.program = trimmed.mid(1, end - 1);
        parsed.arguments = QProcess::splitCommand(QStringView(trimmed).mid(end + 1));
    } else {
        parsed.program = trimmed;
    }
#ifdef Q_OS_WIN
    // Qt puts a program that starts or ends with a quote on the command line
    // as it is.
    if (parsed.program.contains(u'"')) {
        return std::nullopt;
    }
#endif
    return parsed;
}

bool FileOperations::CanBeExternalProgram(const QString& program)
{
#ifdef Q_OS_WIN
    if (program.isEmpty()) {
        return true;
    }
    const std::optional<ExternalProgram> parsed = ParseExternalProgram(program);
    if (!parsed) {
        return false;
    }
    QString name = QFileInfo(ProgramOf(parsed->program)).fileName();
    // Windows drops the dots and spaces at the end of a name.
    while (name.endsWith(u'.') || name.endsWith(u' ')) {
        name.chop(1);
    }
    const QString suffix = QFileInfo(name).suffix();
    return suffix.compare(QLatin1String("bat"), Qt::CaseInsensitive) != 0 &&
           suffix.compare(QLatin1String("cmd"), Qt::CaseInsensitive) != 0;
#else
    Q_UNUSED(program);
    return true;
#endif
}

QStringList FileOperations::OpenExternally(const QStringList& paths, const QString& program)
{
    // The program started by itself, its arguments (if any) before the file.
    const std::optional<ExternalProgram> parsed =
        program.isEmpty() ? std::nullopt : ParseExternalProgram(program);
    const bool can_start = parsed && CanBeExternalProgram(program);
    const QString to_start = parsed ? ProgramOf(parsed->program) : QString();
    QStringList failed;
    for (const QString& path : paths) {
        const bool with_system = program.isEmpty() || QFileInfo(path).isDir();
        const bool opened =
            with_system
                ? shell_.OpenWithAssociatedProgram(path)
                : can_start && shell_.StartProgram(
                                   to_start,
                                   parsed->arguments + QStringList{QDir::toNativeSeparators(path)});
        if (!opened) {
            failed << path;
            qCWarning(lcVfs).noquote()
                << "Cannot open" << QDir::toNativeSeparators(path)
                << (with_system ? QStringLiteral("with the associated program")
                                : QStringLiteral("with %1").arg(QDir::toNativeSeparators(program)));
        }
    }
    return failed;
}

bool FileOperations::RestoreFromTrash(const TrashedItem& item, QString* error)
{
    if (!shell_.RestoreFromTrash(item.trash_path, item.path, error)) {
        qCWarning(lcVfs).noquote() << "Cannot restore" << QDir::toNativeSeparators(item.path)
                                   << "from the trash:" << *error;
        return false;
    }
    qCInfo(lcVfs).noquote() << "Restored from the trash:" << QDir::toNativeSeparators(item.path);
    return true;
}

CreateFolderResult FileOperations::CreateFolder(const QString& folder, const QString& name)
{
    CreateFolderResult result;
    const QDir dir(folder);
    QString path = dir.filePath(name);
    // A link to nothing has the name too.
    const auto taken = [](const QString& candidate) {
        const QFileInfo info(candidate);
        return info.exists() || info.isSymLink();
    };
    for (int number = 2; taken(path); ++number) {
        path = dir.filePath(QStringLiteral("%1 (%2)").arg(name).arg(number));
    }
    if (!QDir().mkdir(path)) {
        result.reason = qt_error_string();
        qCWarning(lcVfs).noquote() << "Cannot create a folder in"
                                   << QDir::toNativeSeparators(folder) << ":" << result.reason;
        return result;
    }
    qCInfo(lcVfs).noquote() << "Created the folder:" << QDir::toNativeSeparators(path);
    result.path = path;
    return result;
}

RenameResult FileOperations::Rename(const QString& path, const QString& new_name, bool as_given)
{
    RenameResult result;
    const QString name = as_given ? new_name : new_name.trimmed();
    if (name.isEmpty()) {
        result.problem = RenameProblem::EmptyName;
        return result;
    }
    if (!as_given && !IsValidName(name)) {
        result.problem = RenameProblem::InvalidName;
        return result;
    }
    const QFileInfo info(path);
    if (name == info.fileName()) {
        result.new_path = path;
        return result;
    }
    const QString target = info.dir().filePath(name);
    const QFileInfo target_info(target);
    // The same item when only the case changes where the case does not count.
    if ((target_info.exists() || target_info.isSymLink()) && !IsSameItem(target, path)) {
        result.problem = RenameProblem::NameTaken;
        return result;
    }
    if (!RenameItem(path, target, &result.reason)) {
        result.problem = RenameProblem::Failed;
        qCWarning(lcVfs).noquote() << "Cannot rename" << QDir::toNativeSeparators(path) << "to"
                                   << name << ":" << result.reason;
        return result;
    }
    qCInfo(lcVfs).noquote() << "Renamed:" << QDir::toNativeSeparators(path) << "->" << name;
    result.new_path = target;
    return result;
}

}  // namespace tsuzuku
