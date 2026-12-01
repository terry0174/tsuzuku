#include "core/UndoHistory.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSet>

#include <algorithm>

#include "core/FileJob.h"
#include "diagnostics/LogCategories.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

QString Native(const QString& path)
{
    return QDir::toNativeSeparators(path);
}

// Whether an item other than the one at self is at path: where the case of
// a name does not count, the old name of a change of case is the item itself.
bool IsTakenByAnother(const QString& path, const QString& self)
{
    return ItemExists(path) && QFileInfo(path) != QFileInfo(self);
}

QString NotThere(const QString& path)
{
    return QCoreApplication::translate("UndoHistory", "\"%1\" is not there any more.")
        .arg(Native(path));
}

QString Taken(const QString& path)
{
    return QCoreApplication::translate("UndoHistory", "Another item is at \"%1\" now.")
        .arg(Native(path));
}

QString NotInTrash(const QString& path)
{
#ifdef Q_OS_WIN
    return QCoreApplication::translate("UndoHistory", "\"%1\" is not in the Recycle Bin any more.")
        .arg(Native(path));
#else
    return QCoreApplication::translate("UndoHistory", "\"%1\" is not in the Trash any more.")
        .arg(Native(path));
#endif
}

const char* KindName(UndoEntry::Kind kind)
{
    switch (kind) {
        case UndoEntry::Kind::Rename:
            return "rename";
        case UndoEntry::Kind::Trash:
            return "deletion";
        case UndoEntry::Kind::Copy:
            return "copy";
        case UndoEntry::Kind::Move:
            return "move";
        case UndoEntry::Kind::NewFolder:
            return "new folder";
    }
    return "";
}

// The items of trashed that can be restored: the system told where they are.
QList<TrashedItem> Restorable(const QList<TrashedItem>& trashed)
{
    QList<TrashedItem> restorable;
    std::copy_if(trashed.cbegin(), trashed.cend(), std::back_inserter(restorable),
                 [](const TrashedItem& item) { return !item.trash_path.isEmpty(); });
    return restorable;
}

}  // namespace

UndoHistory::UndoHistory(IFileSystemShell& shell, FileTransfer::SameVolumeCheck same_volume)
    : shell_(shell), same_volume_(std::move(same_volume))
{
}

void UndoHistory::AddNewFolder(const QString& path)
{
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::NewFolder;
    entry.items.append({QString(), path});
    Add(entry);
}

void UndoHistory::AddRename(const QString& old_path, const QString& new_path)
{
    if (old_path == new_path) {
        return;  // the same name: nothing changed
    }
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::Rename;
    entry.items.append({old_path, new_path});
    Add(entry);
}

void UndoHistory::AddDeletion(const DeleteResult& result)
{
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::Trash;
    entry.trashed = Restorable(result.trashed);
    Add(entry);
}

void UndoHistory::AddTransfer(const TransferResult& result)
{
    UndoEntry entry;
    entry.kind = result.mode == TransferMode::Move ? UndoEntry::Kind::Move : UndoEntry::Kind::Copy;
    entry.items = result.done;
    entry.trashed = Restorable(result.replaced);
    Add(entry);
}

const UndoEntry* UndoHistory::GetLast() const
{
    return entries_.isEmpty() ? nullptr : &entries_.last();
}

UndoEntry UndoHistory::TakeLast()
{
    return entries_.isEmpty() ? UndoEntry() : entries_.takeLast();
}

QString UndoHistory::Check(const UndoEntry& entry)
{
    // The places the items leave before the items replaced go back there.
    QStringList freed;
    for (const TransferredItem& item : entry.items) {
        if (!ItemExists(item.target)) {
            return NotThere(item.target);
        }
        const bool goes_back =
            entry.kind == UndoEntry::Kind::Rename || entry.kind == UndoEntry::Kind::Move;
        if (goes_back && IsTakenByAnother(item.source, item.target)) {
            return Taken(item.source);
        }
        freed << item.target;
    }
    for (const TrashedItem& item : entry.trashed) {
        if (item.trash_path.isEmpty() || !ItemExists(item.trash_path)) {
            return NotInTrash(item.path);
        }
        const bool freed_first = std::any_of(
            freed.cbegin(), freed.cend(),
            [&item](const QString& path) { return path.compare(item.path, kPathCase) == 0; });
        if (ItemExists(item.path) && !freed_first) {
            return Taken(item.path);
        }
    }
    return QString();
}

UndoResult UndoHistory::Undo(const UndoEntry& entry, IJobControl& control) const
{
    qCInfo(lcVfs).noquote() << "Undoing a" << KindName(entry.kind) << "of"
                            << entry.items.size() + entry.trashed.size() << "items";
    UndoResult result;
    result.left.kind = entry.kind;
    FileOperations operations(shell_);
    FileProgress progress;
    progress.total_items = entry.items.size() + entry.trashed.size();
    // Reports the item about to be undone; false once canceled, and then
    // what comes after it is left as it is.
    const auto next = [&progress, &control](const QString& path) {
        progress.current = path;
        control.Report(progress);
        return !control.IsCanceled();
    };
    switch (entry.kind) {
        case UndoEntry::Kind::Rename:
            for (const TransferredItem& item : entry.items) {
                next(item.target);  // one name: not stopped halfway
                // The name it had, as it was (M22: trimmed, a space at its end
                // was lost, and nothing changed).
                const RenameResult renamed =
                    operations.Rename(item.target, QFileInfo(item.source).fileName(), true);
                if (renamed.problem == RenameProblem::None) {
                    result.restored << renamed.new_path;
                } else {
                    result.failed.append({item.target, renamed.problem == RenameProblem::NameTaken
                                                           ? Taken(item.source)
                                                           : renamed.reason});
                    result.left.items << item;
                }
                ++progress.done_items;
            }
            break;
        case UndoEntry::Kind::Trash:
            break;  // the items are restored below
        case UndoEntry::Kind::Copy:
        case UndoEntry::Kind::NewFolder:
            // To the trash, not deleted for good: they can be taken back (a
            // folder made may hold something by now).
            for (qsizetype i = 0; i < entry.items.size(); ++i) {
                const TransferredItem& item = entry.items[i];
                if (!next(item.target)) {
                    result.canceled = true;
                    result.left.items << entry.items.mid(i);
                    result.left.trashed = entry.trashed;
                    return result;
                }
                QString trash_path;
                QString error;
                const char* what =
                    entry.kind == UndoEntry::Kind::Copy ? "the copy" : "the new folder";
                if (shell_.MoveToTrash(item.target, &trash_path, &error)) {
                    qCInfo(lcVfs).noquote()
                        << "Moved" << what << "to the trash:" << Native(item.target);
                } else {
                    result.failed.append({item.target, error});
                    result.left.items << item;
                    qCWarning(lcVfs).noquote()
                        << "Cannot move" << what << "to the trash:" << Native(item.target) << "-"
                        << error;
                }
                ++progress.done_items;
            }
            break;
        case UndoEntry::Kind::Move:
            if (!entry.items.isEmpty()) {
                // Back where each item was, as a paste would move it.
                TransferPlan plan;
                plan.mode = TransferMode::Move;
                plan.folder = QFileInfo(entry.items.first().source).absolutePath();
                for (const TransferredItem& item : entry.items) {
                    QDir().mkpath(QFileInfo(item.source).absolutePath());
                    TransferItem back;
                    back.source = item.target;
                    back.target = item.source;
                    plan.items << back;
                }
                const TransferResult moved = FileTransfer(shell_, same_volume_).Run(plan, control);
                QSet<QString> back;  // where the items moved back were
                for (const TransferredItem& item : moved.done) {
                    result.restored << item.target;
                    back.insert(item.source);
                }
                result.failed << moved.failed;
                for (const TransferredItem& item : entry.items) {
                    if (!back.contains(item.target)) {
                        result.left.items << item;
                    }
                }
                if (moved.canceled) {
                    result.canceled = true;
                    result.left.trashed = entry.trashed;
                    return result;
                }
            }
            progress.done_items = entry.items.size();
            break;
    }
    // The items replaced go back once the items pasted left their places.
    for (qsizetype i = 0; i < entry.trashed.size(); ++i) {
        const TrashedItem& item = entry.trashed[i];
        if (!next(item.path)) {
            result.canceled = true;
            result.left.trashed << entry.trashed.mid(i);
            return result;
        }
        QString error;
        if (operations.RestoreFromTrash(item, &error)) {
            result.restored << item.path;
        } else {
            result.failed.append({item.path, error});
            result.left.trashed << item;
        }
        ++progress.done_items;
    }
    return result;
}

void UndoHistory::Add(const UndoEntry& entry)
{
    if (entry.items.isEmpty() && entry.trashed.isEmpty()) {
        return;  // nothing changed
    }
    entries_ << entry;
}

}  // namespace tsuzuku
