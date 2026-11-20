#pragma once

#include <QList>
#include <QString>
#include <QStringList>

#include "core/FileOperations.h"
#include "core/FileTransfer.h"

namespace tsuzuku {

class IJobControl;

// An operation that can be undone (docs/milestones/M6.5-file-management.md,
// 復原): one for each rename, deletion to the trash, paste or folder made
// (M10-03), however many items it had.
struct UndoEntry {
    enum class Kind { Rename, Trash, Copy, Move, NewFolder };

    Kind kind = Kind::Rename;
    // Rename: the old path (source) and the new one (target). Copy: each
    // original and its copy. Move: where each item was and where it went.
    // NewFolder: the folder made (target).
    QList<TransferredItem> items;
    // Trash: the items deleted. Copy and Move: the items replaced.
    QList<TrashedItem> trashed;
};

struct UndoResult {
    // The items back where they were, to select them: renamed back,
    // restored from the trash or moved back (not the copies: they went to
    // the trash).
    QStringList restored;
    QList<FileOperationFailure> failed;
    bool canceled = false;
    // The part not undone (failed, or canceled before it): it can be undone
    // again (UndoHistory::Add()).
    UndoEntry left;
};

// The operations of this session that can be undone, in order, and how to
// undo them. Deleting for good, and an operation that changed nothing, is
// not kept.
class UndoHistory {
public:
    // shell: the trash. same_volume: tests pretend that items moved to
    // another volume.
    explicit UndoHistory(IFileSystemShell& shell,
                         FileTransfer::SameVolumeCheck same_volume = FileTransfer::OnSameVolume);

    // Records an operation, or the part of one left to undo (UndoResult::
    // left); one that changed nothing is not kept.
    void Add(const UndoEntry& entry);
    void AddRename(const QString& old_path, const QString& new_path);
    // The items moved to the trash; none when they were deleted for good.
    void AddDeletion(const DeleteResult& result);
    // The items pasted, and the items they replaced.
    void AddTransfer(const TransferResult& result);
    // A folder made (FileOperations::CreateFolder()).
    void AddNewFolder(const QString& path);

    bool CanUndo() const { return !entries_.isEmpty(); }
    // What undoing undoes next (for the menu); null when nothing.
    const UndoEntry* GetLast() const;
    // Takes the last operation out, to undo it, or to drop it when it cannot
    // be undone (Check()).
    UndoEntry TakeLast();

    // Why entry cannot be undone, for the user: an item is not there any
    // more, or another item is where one goes back. Empty when it can. Quick,
    // before Undo(); nothing is undone when it fails.
    static QString Check(const UndoEntry& entry);
    // Undoes entry (from TakeLast()), reporting to control: renames back,
    // restores from the trash, moves the copies (or the folder made) to the
    // trash or the items moved back, and then restores the items replaced. An item that fails
    // does not stop the others. Uses no state of the history, so it can run
    // on a thread of its own (FileJob).
    UndoResult Undo(const UndoEntry& entry, IJobControl& control) const;

private:
    IFileSystemShell& shell_;
    FileTransfer::SameVolumeCheck same_volume_;
    QList<UndoEntry> entries_;
};

}  // namespace tsuzuku
