#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

#include <functional>
#include <optional>

#include "core/FileOperations.h"

namespace tsuzuku {

class IJobControl;

// Pasting what was copied, or what was cut (moving it).
enum class TransferMode { Copy, Move };

// What to do with an item to paste when the folder has an item of the same
// name (docs/milestones/M6.5-file-management.md, 圖 5).
enum class ConflictChoice {
    Replace,   // the item there goes to the trash first
    Skip,      // this item is not pasted
    KeepBoth,  // this item gets a free name, such as "001 (2).jpg"
};

// Why nothing can be pasted.
enum class TransferProblem {
    None,
    IntoItself,     // a folder into itself, or into a folder it holds
    RootOfAVolume,  // a drive or a share as a whole: it has no name to paste it as
    // An item, or the folder, whose name Windows changes (WindowsChangesPath(),
    // docs/milestones/M31-bug-fixes.md): rename it first.
    NameChangedByWindows,
};

// An item to paste: a file, or a folder with all it holds.
struct TransferItem {
    QString source;
    QString target;  // the path it gets in the folder
    // The folder has an item named as target: ResolveConflicts() asks.
    bool conflict = false;
    // That item goes to the trash first.
    bool replace = false;
};

struct TransferPlan {
    TransferMode mode = TransferMode::Copy;
    QString folder;  // where the items go
    QList<TransferItem> items;
    TransferProblem problem = TransferProblem::None;
    QString problem_path;  // the item that causes the problem
};

// An item pasted: the copy made, or where the item was moved.
struct TransferredItem {
    QString source;
    QString target;
};

struct TransferResult {
    TransferMode mode = TransferMode::Copy;
    // In the order of the plan. A copied folder is here also when some of
    // what it holds failed or the copying was canceled: it holds what was
    // copied. An item moved is here once all of it is at the target.
    QList<TransferredItem> done;
    // The items replaced, now in the trash.
    QList<TrashedItem> replaced;
    // The items that failed, with the first reason; the reason starts with
    // the path of the item inside a folder that failed.
    QList<FileOperationFailure> failed;
    bool canceled = false;
};

// Copying and moving files and folders into a folder (docs/milestones/
// M6.5-file-management.md, 複製、剪下、貼上): Plan() and ResolveConflicts()
// decide where each item goes, quickly and without touching a file; Run()
// does it, on a thread of its own (FileJob). Each item is logged.
class FileTransfer {
public:
    // Whether an item can be moved from source into folder by a change of
    // its path (the same volume), rather than copied and deleted.
    using SameVolumeCheck = std::function<bool(const QString& source, const QString& folder)>;

    // Changes the path of an item, as RenameItem() does.
    using RenameFunction = std::function<bool(const QString& path, const QString& target,
                                              QString* error, bool* cross_device)>;

    // Answers for a conflict, or nothing to cancel the paste. others: how
    // many conflicts come after this one.
    using ConflictDecider =
        std::function<std::optional<ConflictChoice>(const TransferItem& item, int others)>;

    // shell: the trash, for the items replaced. same_volume and rename: tests
    // pretend that the items are on another volume, or another device.
    explicit FileTransfer(IFileSystemShell& shell, SameVolumeCheck same_volume = OnSameVolume,
                          RenameFunction rename = RenameItem);

    // Where sources (absolute paths) go in folder. A copy into the folder it
    // is in gets the name "001 - Copy.jpg" (then "001 - Copy (2).jpg");
    // moving an item into the folder it is in does nothing, so it is left
    // out. Refused when a folder would go into itself.
    static TransferPlan Plan(const QStringList& sources, const QString& folder, TransferMode mode);
    // paths without those in another one of them, or given again (docs/
    // milestones/M31-bug-fixes.md): a folder and an item in it, both
    // selected in the results of a search of the subfolders, are the folder.
    static QStringList OutermostPaths(const QStringList& paths);

    // Asks decide() about each conflict of plan, in order, and applies the
    // answers: Skip leaves the item out, KeepBoth gives it a free name. False
    // when decide() cancels; plan is not changed then.
    static bool ResolveConflicts(TransferPlan& plan, const ConflictDecider& decide);

    // Copies or moves the items of plan, in order, reporting to control.
    // Never writes over an item: one that took the name since the plan makes
    // the item fail. A failure inside a copied folder leaves the rest copied;
    // an item moved to another volume (or another device, where the system
    // cannot change its path) is deleted only once all of it is copied.
    // Canceled: what is done stays (a file half copied is deleted), and an
    // item being moved to another volume stays where it was.
    TransferResult Run(const TransferPlan& plan, IJobControl& control);

    static bool OnSameVolume(const QString& source, const QString& folder);

    // What tells an item from all others in the file system: its volume and
    // its number there (docs/milestones/M31-bug-fixes.md).
    struct ItemIds {
        QByteArray volume;
        QByteArray item;
    };
    // The tests: ids from lookup (path, whether a link is followed) in place
    // of the system's; none to go back to them.
    static void SetItemIdsForTesting(
        std::function<std::optional<ItemIds>(const QString& path, bool follow)> lookup);
    // The item at path as one of all (ItemIds), the target of a link when
    // follow; empty when it cannot be told (the item cannot be opened, or the
    // file system numbers none). An item replaced by another of its name
    // since has another (UndoHistory, M31.5).
    static QByteArray ItemIdentity(const QString& path, bool follow = true);

private:
    IFileSystemShell& shell_;
    SameVolumeCheck same_volume_;
    RenameFunction rename_;
};

}  // namespace tsuzuku
