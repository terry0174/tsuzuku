#include "core/FileOperations.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QUrl>

#include "diagnostics/LogCategories.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <shlobj.h>
#include <windows.h>

#include <vector>
#endif

namespace tsuzuku {

namespace {

#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
// How long to wait for the file manager to answer over D-Bus.
constexpr int kDbusTimeoutMs = 3000;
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
    const QString native = QDir::toNativeSeparators(path);
    const auto* name = reinterpret_cast<const wchar_t*>(native.utf16());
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
    const QFileInfo info(path);
    const bool link = info.isSymbolicLink() || info.isJunction();
    if (info.isDir() && !link) {
        bool deleted = true;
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

bool SystemShell::MoveToTrash(const QString& path, QString* error)
{
    // Qt does not delete for good what the system cannot put in the trash
    // (docs/milestones/M6-thumbnail-mode.md, 檔案操作).
    QFile file(path);
    if (file.moveToTrash()) {
        return true;
    }
    *error = file.errorString();
    return false;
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
    if (!files.isEmpty()) {
        QStringList uris;
        for (const QString& file : files) {
            uris << QString::fromLatin1(QUrl::fromLocalFile(file).toEncoded())
                        .replace(QLatin1Char(','), QStringLiteral("%2C"));
        }
        QProcess dbus;
        dbus.start(
            QStringLiteral("dbus-send"),
            {QStringLiteral("--session"), QStringLiteral("--print-reply"),
             QStringLiteral("--dest=org.freedesktop.FileManager1"),
             QStringLiteral("--type=method_call"), QStringLiteral("/org/freedesktop/FileManager1"),
             QStringLiteral("org.freedesktop.FileManager1.ShowItems"),
             QStringLiteral("array:string:") + uris.join(QLatin1Char(',')),
             QStringLiteral("string:")});
        if (dbus.waitForFinished(kDbusTimeoutMs) && dbus.exitStatus() == QProcess::NormalExit &&
            dbus.exitCode() == 0) {
            return true;
        }
    }
    return QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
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

DeleteResult FileOperations::Delete(const QStringList& paths, bool use_trash)
{
    DeleteResult result;
    for (const QString& path : paths) {
        QString error;
        const bool done =
            use_trash ? shell_.MoveToTrash(path, &error) : shell_.DeletePermanently(path, &error);
        if (done) {
            result.deleted << path;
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
    return result;
}

bool FileOperations::ShowInFileManager(const QString& folder, const QStringList& files)
{
    if (shell_.ShowInFileManager(folder, files)) {
        return true;
    }
    qCWarning(lcVfs).noquote() << "Cannot show in the file manager:"
                               << QDir::toNativeSeparators(folder);
    return false;
}

QStringList FileOperations::OpenExternally(const QStringList& paths, const QString& program)
{
    QStringList failed;
    for (const QString& path : paths) {
        const bool with_system = program.isEmpty() || QFileInfo(path).isDir();
        const bool opened = with_system
                                ? shell_.OpenWithAssociatedProgram(path)
                                : shell_.StartProgram(program, {QDir::toNativeSeparators(path)});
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

RenameResult FileOperations::Rename(const QString& path, const QString& new_name)
{
    RenameResult result;
    const QString name = new_name.trimmed();
    if (name.isEmpty()) {
        result.problem = RenameProblem::EmptyName;
        return result;
    }
    if (!IsValidName(name)) {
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
    if ((target_info.exists() || target_info.isSymLink()) && target_info != info) {
        result.problem = RenameProblem::NameTaken;
        return result;
    }
    QFile file(path);
    if (!file.rename(target)) {
        result.problem = RenameProblem::Failed;
        result.reason = file.errorString();
        qCWarning(lcVfs).noquote() << "Cannot rename" << QDir::toNativeSeparators(path) << "to"
                                   << name << ":" << result.reason;
        return result;
    }
    qCInfo(lcVfs).noquote() << "Renamed:" << QDir::toNativeSeparators(path) << "->" << name;
    result.new_path = target;
    return result;
}

}  // namespace tsuzuku
