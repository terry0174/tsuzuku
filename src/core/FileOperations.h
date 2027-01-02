#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

namespace tsuzuku {

class IJobControl;

// An item moved to the trash, and where it is there.
struct TrashedItem {
    QString path;        // where it was
    QString trash_path;  // where it is in the trash; empty when the system did not tell
};

// What the file operations ask of the operating system. The program uses
// SystemShell; the tests use a fake, so that running them moves nothing to
// the trash, starts no program and opens no window.
class IFileSystemShell {
public:
    virtual ~IFileSystemShell() = default;

    // Moves the file or folder at path to the trash, and tells where it is
    // there in trash_path (empty when the system does not tell). When the
    // system cannot (a network drive, a removable drive without a trash),
    // false with the reason in error: the item is never deleted for good
    // instead.
    virtual bool MoveToTrash(const QString& path, QString* trash_path, QString* error) = 0;
    // Puts the item that MoveToTrash() moved to trash_path back at path, where
    // it was, and takes it off the trash's list; the folder of path is made
    // again when it is gone. Fails when an item has the name already, or the
    // item is not in the trash any more.
    virtual bool RestoreFromTrash(const QString& trash_path, const QString& path,
                                  QString* error) = 0;
    // Deletes the file or folder at path for good, a folder with all it
    // holds. Links (symbolic links, junctions) are deleted themselves, never
    // what they point to. False with the reason when anything is left.
    virtual bool DeletePermanently(const QString& path, QString* error) = 0;
    // Opens folder in the file manager with files (all in folder) selected;
    // with none, just the folder.
    virtual bool ShowInFileManager(const QString& folder, const QStringList& files) = 0;
    // Opens path with the program the system associates with it; a folder
    // with the file manager.
    virtual bool OpenWithAssociatedProgram(const QString& path) = 0;
    // Starts program with arguments, without waiting for it.
    virtual bool StartProgram(const QString& program, const QStringList& arguments) = 0;
};

// The operating system's trash, file manager and programs.
class SystemShell : public IFileSystemShell {
public:
    bool MoveToTrash(const QString& path, QString* trash_path, QString* error) override;
    // Windows: the item is $R... in the Recycle Bin of its drive, and $I...
    // beside it is what lists it. Elsewhere, by the freedesktop.org
    // specification: the item in files/, its .trashinfo in info/. macOS
    // keeps no record.
    bool RestoreFromTrash(const QString& trash_path, const QString& path, QString* error) override;
    bool DeletePermanently(const QString& path, QString* error) override;
    bool ShowInFileManager(const QString& folder, const QStringList& files) override;
    bool OpenWithAssociatedProgram(const QString& path) override;
    bool StartProgram(const QString& program, const QStringList& arguments) override;
};

// Deletes path for good: a folder with all it holds, a link by itself (never
// what it points to), read-only items too. Goes on after a failure, so that
// as much as possible is deleted; false when anything is left, with the first
// reason in error (starting with the path of the item inside path that
// failed).
bool DeleteForGood(const QString& path, QString* error);

// Deletes the file (or link) at path for good, a read-only one too; never a
// folder: false then, with the system's reason in error.
bool DeleteFileForGood(const QString& path, QString* error);

// Removes the folder at path when it is empty, a read-only one too. One that
// holds items stays: false with not_empty set and no error.
bool RemoveEmptyFolder(const QString& path, QString* error, bool* not_empty);

// Renames, or moves within its volume, the file or folder at path to
// target: never over an item there, and never by copying. (QFile::rename()
// copies a file the system cannot rename, then deletes the original: the
// whole file, on the thread that asked, M22.) False with the system's
// reason in error, and cross_device (when given) set if the system can only
// copy it there: another device, though on the same volume by what
// FileTransfer::OnSameVolume() asks (M22's review: a subvolume of btrfs, a
// folder of overlayfs).
bool RenameItem(const QString& path, const QString& target, QString* error,
                bool* cross_device = nullptr);

// Whether a and b, the same path but for the case of letters, are the same
// item: a change of case only, where the case does not count. Windows: as
// QFileInfo compares them. Elsewhere by the file system's ids (lstat(): a
// symbolic link is not what it points to), as QFile::rename() decides: where
// the case counts (on Linux but for FAT, exFAT and WSL's /mnt/c, M22-R2),
// another item or none. Two names of a file (hard links) are two items,
// unless they differ only in case: they pass for the same item then, as for
// QFile::rename(), and renaming one to the other fails with the system's
// reason (code review).
bool IsSameItem(const QString& a, const QString& b);

// Asks the file manager to show uris (freedesktop.org's
// FileManager1.ShowItems, over D-Bus) without waiting: false when it cannot
// be asked (no session bus); else done is called later, with whether it
// showed them.
using ShowItemsCall =
    std::function<bool(const QStringList& uris, std::function<void(bool shown)> done)>;

// What SystemShell::ShowInFileManager() does on Linux (docs/milestones/
// M24-core-fixes.md, 4.2): files shown by call, the folder opened by
// open_folder instead when there are none or they are not shown. Returns at
// once: false only when the folder could not be opened then (a failure later
// is logged). Public for tests.
bool ShowItemsInFileManager(const QString& folder, const QStringList& files,
                            const ShowItemsCall& call,
                            const std::function<bool(const QString&)>& open_folder);

#ifndef Q_OS_WIN
// What RenameItem() does where the file system cannot refuse to replace an
// item in a rename (NFS, 9p as WSL's drives; FAT, exFAT and SMB on macOS):
// a file gets target as a second link, which is refused when the name is
// taken, then loses path; a folder (no such links) is renamed when nothing
// is at target. False with errno set. Public for tests.
bool RenameWithoutReplacing(const QString& path, const QString& target);
#endif

// An item a file operation could not handle, and why (the system's message).
struct FileOperationFailure {
    QString path;
    QString reason;
};

// Whether reason, the system's message of a failure (after a path, maybe),
// says that access was denied: Windows' message for ERROR_ACCESS_DENIED,
// which E_ACCESSDENIED has too (docs/milestones/M25-fixes-and-release.md).
// Elsewhere false.
bool IsAccessDenied(const QString& reason);

struct DeleteResult {
    QStringList deleted;         // in the order given
    QList<TrashedItem> trashed;  // the items of deleted moved to the trash, to restore them
    QList<FileOperationFailure> failed;
    bool canceled = false;  // the items after it were left
};

// Why a new name was refused (FileOperations::Rename()).
enum class RenameProblem {
    None,
    EmptyName,    // nothing but spaces
    InvalidName,  // what the file system does not take in a name
    NameTaken,    // another item in the folder has the name
    Failed,       // the system refused; RenameResult::reason says why
};

struct RenameResult {
    RenameProblem problem = RenameProblem::None;
    QString new_path;  // when renamed, or when the name is the same
    QString reason;    // the system's message, when Failed
};

struct CreateFolderResult {
    QString path;    // the folder made; empty when none could be
    QString reason;  // the system's message, when none
};

// The file operations of the views (docs/milestones/M6-thumbnail-mode.md,
// 檔案操作) on paths of the file system, writing to the log what happened to
// each item. Asking the user first is up to the caller.
class FileOperations {
public:
    explicit FileOperations(IFileSystemShell& shell) : shell_(shell) {}

    // Deletes paths: moves them to the trash, or deletes them for good when
    // use_trash is false (file_operations.use_trash). When one fails, the
    // others go on. control (in the background, FileJob): told of each item,
    // and stops it between items.
    DeleteResult Delete(const QStringList& paths, bool use_trash, IJobControl* control = nullptr);

    // Shows files (in folder) in the file manager; folder alone when files is
    // empty.
    bool ShowInFileManager(const QString& folder, const QStringList& files);

    // Opens each of paths: a folder with the file manager; a file with
    // program (file_operations.external_program) and its path as the
    // argument, or with the associated program when program is empty.
    // Returns the paths that could not be opened.
    QStringList OpenExternally(const QStringList& paths, const QString& program);
    // Whether program can be the external program (OpenExternally()): none
    // can, for the associated program; on Windows a batch file (.bat, .cmd),
    // or a shortcut to one, cannot (docs/milestones/M24-core-fixes.md,
    // 安全性的修正 2), with quotes around its path or not (M30-07), nor what
    // ParseExternalProgram() cannot read (M33.5-bug-fixes.md).
    static bool CanBeExternalProgram(const QString& program);
    // The external program a setting holds (docs/milestones/
    // M33.5-bug-fixes.md): a path, or a path in quotes, which arguments can
    // follow (1.5.0's setting could be typed so). Nothing when its quote is
    // not closed, or on Windows when the program still has one, which no
    // name has.
    struct ExternalProgram {
        QString program;
        QStringList arguments;
    };
    static std::optional<ExternalProgram> ParseExternalProgram(const QString& setting);
    // Renames the file or folder at path to new_name, a name in the same
    // folder; spaces at both ends are dropped, and the same name does
    // nothing. Refused: no name, a name the file system does not take (on
    // Windows also \ : * ? " < > |, device names such as CON or NUL, and a
    // dot at the end), or the name of another item there. Changing only the
    // case is a new name. as_given: new_name as it is, neither trimmed nor
    // checked (undoing a rename: the name the item had, M22).
    RenameResult Rename(const QString& path, const QString& new_name, bool as_given = false);
    // Puts item back from the trash, where it was (undoing Delete()).
    bool RestoreFromTrash(const TrashedItem& item, QString* error);

    // Makes a folder in folder called name, or as the file managers do
    // "name (2)", "name (3)"... when an item has the name already
    // (docs/milestones/M10-progress-diagnostics.md, 新增資料夾).
    CreateFolderResult CreateFolder(const QString& folder, const QString& name);

private:
    IFileSystemShell& shell_;
};

}  // namespace tsuzuku
