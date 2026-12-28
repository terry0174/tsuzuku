#pragma once

#include <QDateTime>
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
    // Copy and NewFolder: each copy and the folder made as made
    // (FileTransfer::ItemIdentity()), empty when it cannot be told: another
    // in its place since is not undone (Check(); M31.5).
    QList<QByteArray> made;
};

// An item as undoing left it, to tell whether another program changed it
// since (docs/milestones/M31-bug-fixes.md): a file's size and time of
// change. A folder's follow what it holds: not compared.
struct ItemStamp {
    QString path;
    bool folder = false;
    qint64 size = 0;
    QDateTime modified;
};

// An operation undone, that can be done again (docs/milestones/
// M29.5-tree-jump-redo.md, 設計重點 5): what undoing it did, to do it again
// and undo it again after.
struct RedoEntry {
    UndoEntry::Kind kind = UndoEntry::Kind::Rename;
    // Rename: the old path (source) and the new one (target), named back to
    // the old one. Move: where each item was (source), moved back there, and
    // where it went (target). Copy: each original and its copy, which is in
    // the trash (in_trash). NewFolder: the folder made (target), in the
    // trash.
    QList<TransferredItem> items;
    // Copy and NewFolder: where the copies and the folder made are in the
    // trash, by their paths.
    QList<TrashedItem> in_trash;
    // Trash: the items put back, deleted again. Copy and Move: the items they
    // replaced, put back, to the trash again before the others take their
    // places.
    QStringList put_back;
    // The items undoing put back, named back or moved back, as it left them:
    // another item there since is not done again (CheckRedo()).
    QList<ItemStamp> stamps;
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
    // What was undone, to be done again (UndoHistory::AddRedo()).
    RedoEntry redo;
    // The items that left their places (the copies and the folder made to
    // the trash, the items moved back from where they went), to select
    // what comes after them (docs/milestones/M31-bug-fixes.md).
    QStringList gone;
};

struct RedoResult {
    // The items done again, to select them: named again, moved again, the
    // copies and the folder made back (not those deleted again).
    QStringList redone;
    QList<FileOperationFailure> failed;
    bool canceled = false;
    // What was done again, to be undone again (UndoHistory::Add()).
    UndoEntry undo;
    // The part not done again (failed, or canceled before it): it can be
    // done again later (UndoHistory::AddRedo()).
    RedoEntry left;
    // The items that left their places (deleted again, moved again from
    // where they were), as UndoResult::gone.
    QStringList gone;
};

// The operations of this session that can be undone, in order, and how to
// undo them; those undone, that can be done again, and how (docs/milestones/
// M29.5-tree-jump-redo.md, 設計重點 5). Deleting for good, and an operation
// that changed nothing, is not kept. A new operation that changed something
// takes what can be done again away.
class UndoHistory {
public:
    // shell: the trash. same_volume: tests pretend that items moved to
    // another volume.
    explicit UndoHistory(IFileSystemShell& shell,
                         FileTransfer::SameVolumeCheck same_volume = FileTransfer::OnSameVolume);

    // Records the part of an operation left to undo (UndoResult::left), or
    // done again (RedoResult::undo); one that changed nothing is not kept.
    // A new operation: AddRename() and the others.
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

    // Records what undoing did, to do it again (UndoResult::redo), or the
    // part of it left (RedoResult::left); one with nothing is not kept.
    void AddRedo(const RedoEntry& entry);
    bool CanRedo() const { return !redo_entries_.isEmpty(); }
    // What redoing does next (for the menu); null when nothing.
    const RedoEntry* GetLastRedo() const;
    // Takes the last operation undone out, to do it again, or to drop it
    // when it cannot be (CheckRedo()).
    RedoEntry TakeLastRedo();
    // Why entry cannot be done again, as Check(): an item is not there any
    // more, or changed since undoing left it, or another item is where one
    // goes (its place not freed first).
    static QString CheckRedo(const RedoEntry& entry);
    // Does entry again (from TakeLastRedo()), reporting to control: the
    // items put back by undoing to the trash again first, then names
    // again, moves again, or puts the copies and the folder made back from
    // the trash. An item that fails does not stop the others. As Undo(),
    // uses no state of the history.
    RedoResult Redo(const RedoEntry& entry, IJobControl& control) const;

private:
    // A new operation: what can be done again goes when it changed
    // something.
    void AddNew(const UndoEntry& entry, bool changed);

    IFileSystemShell& shell_;
    FileTransfer::SameVolumeCheck same_volume_;
    QList<UndoEntry> entries_;
    QList<RedoEntry> redo_entries_;
};

}  // namespace tsuzuku
