#include "core/UndoHistory.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSet>
#include <QTimeZone>

#include <algorithm>
#include <numeric>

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
    return ItemExists(path) && !IsSameItem(path, self);
}

QString NotThere(const QString& path)
{
    return QCoreApplication::translate("UndoHistory", "\"%1\" is not there any more.")
        .arg(Native(path));
}

QString Changed(const QString& path)
{
    return QCoreApplication::translate("UndoHistory", "\"%1\" was changed after it was undone.")
        .arg(Native(path));
}

// The item at path as it is now (ItemStamp).
ItemStamp StampOf(const QString& path)
{
    const QFileInfo info(path);
    return ItemStamp{path, info.isDir(), info.size(), info.lastModified(QTimeZone::UTC)};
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

// Whether paths has path, as the system compares them.
bool HasPath(const QStringList& paths, const QString& path)
{
    return std::any_of(paths.cbegin(), paths.cend(),
                       [&path](const QString& at) { return at.compare(path, kPathCase) == 0; });
}

// The stamps of those of stamps that left still does: the items not done
// again (RedoResult::left).
QList<ItemStamp> StampsLeft(const QList<ItemStamp>& stamps, const RedoEntry& left)
{
    QList<ItemStamp> kept;
    for (const ItemStamp& stamp : stamps) {
        const bool still = HasPath(left.put_back, stamp.path) ||
                           std::any_of(left.items.cbegin(), left.items.cend(),
                                       [&stamp](const TransferredItem& item) {
                                           return item.source.compare(stamp.path, kPathCase) == 0;
                                       });
        if (still) {
            kept << stamp;
        }
    }
    return kept;
}

// The order to go through paths in, as given except that a path held by
// another of them comes after it (outer first), or before it (not outer
// first): an item in a folder also deleted (docs/milestones/M31-bug-fixes.md).
// Paths gone to the trash: compared as written.
QList<qsizetype> NestedOrder(const QStringList& paths, bool outer_first)
{
    QStringList keys;
    keys.reserve(paths.size());
    for (const QString& path : paths) {
        const QString key = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
        keys << (kPathCase == Qt::CaseInsensitive ? key.toCaseFolded() : key);
    }
    const QSet<QString> all(keys.cbegin(), keys.cend());
    QList<int> depth;  // how many of the others hold it
    depth.reserve(keys.size());
    for (const QString& key : std::as_const(keys)) {
        int held = 0;
        for (qsizetype slash = key.lastIndexOf(u'/'); slash > 0;
             slash = key.lastIndexOf(u'/', slash - 1)) {
            held += all.contains(key.left(slash)) ? 1 : 0;
        }
        depth << held;
    }
    QList<qsizetype> order(paths.size());
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&depth, outer_first](qsizetype a, qsizetype b) {
        return outer_first ? depth.at(a) < depth.at(b) : depth.at(a) > depth.at(b);
    });
    return order;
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
    entry.made << FileTransfer::ItemIdentity(path, false);
    AddNew(entry, true);
}

void UndoHistory::AddRename(const QString& old_path, const QString& new_path)
{
    if (old_path == new_path) {
        return;  // the same name: nothing changed
    }
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::Rename;
    entry.items.append({old_path, new_path});
    AddNew(entry, true);
}

void UndoHistory::AddDeletion(const DeleteResult& result)
{
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::Trash;
    entry.trashed = Restorable(result.trashed);
    // Deleted for good too: changed, though it cannot be undone.
    AddNew(entry, !result.deleted.isEmpty() || !result.trashed.isEmpty());
}

void UndoHistory::AddTransfer(const TransferResult& result)
{
    UndoEntry entry;
    entry.kind = result.mode == TransferMode::Move ? UndoEntry::Kind::Move : UndoEntry::Kind::Copy;
    entry.items = result.done;
    entry.trashed = Restorable(result.replaced);
    if (entry.kind == UndoEntry::Kind::Copy) {
        for (const TransferredItem& item : result.done) {
            entry.made << FileTransfer::ItemIdentity(item.target, false);
        }
    }
    AddNew(entry, !result.done.isEmpty());
}

void UndoHistory::AddNew(const UndoEntry& entry, bool changed)
{
    if (changed) {
        redo_entries_.clear();
    }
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
    for (qsizetype i = 0; i < entry.items.size(); ++i) {
        const TransferredItem& item = entry.items[i];
        if (!ItemExists(item.target)) {
            return NotThere(item.target);
        }
        // Another item in the place of a copy or the folder made: not taken
        // to the trash (M31.5, CF 的觀察; the redo's, M31).
        if (i < entry.made.size() && !entry.made[i].isEmpty()) {
            const QByteArray now = FileTransfer::ItemIdentity(item.target, false);
            if (!now.isEmpty() && now != entry.made[i]) {
                return Taken(item.target);
            }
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
    result.redo.kind = entry.kind;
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
                    result.redo.items.append({renamed.new_path, item.target});
                    result.redo.stamps << StampOf(renamed.new_path);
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
                    for (qsizetype j = i; j < entry.items.size(); ++j) {
                        result.left.made << entry.made.value(j);  // as made (code review)
                    }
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
                    result.gone << item.target;
                    // Where it is in the trash: put back from there to do it
                    // again (unless the system did not tell).
                    if (!trash_path.isEmpty()) {
                        result.redo.items << item;
                        result.redo.in_trash.append({item.target, trash_path});
                    }
                } else {
                    result.failed.append({item.target, error});
                    result.left.items << item;
                    result.left.made << entry.made.value(i);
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
                    result.gone << item.source;  // where it went
                    back.insert(item.source);
                    result.redo.items.append({item.target, item.source});  // as it was moved
                    result.redo.stamps << StampOf(item.target);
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
    // A folder before an item in it deleted first (docs/milestones/
    // M31-bug-fixes.md); otherwise as deleted. What is left keeps the order.
    QStringList trashed_paths;
    for (const TrashedItem& item : entry.trashed) {
        trashed_paths << item.path;
    }
    const QList<qsizetype> order = NestedOrder(trashed_paths, true);
    QList<bool> left(entry.trashed.size(), false);
    for (qsizetype n = 0; n < order.size(); ++n) {
        const TrashedItem& item = entry.trashed[order[n]];
        if (!next(item.path)) {
            result.canceled = true;
            for (qsizetype m = n; m < order.size(); ++m) {
                left[order[m]] = true;
            }
            break;
        }
        QString error;
        if (operations.RestoreFromTrash(item, &error)) {
            result.restored << item.path;
            result.redo.put_back << item.path;
            result.redo.stamps << StampOf(item.path);
        } else {
            result.failed.append({item.path, error});
            left[order[n]] = true;
        }
        ++progress.done_items;
    }
    for (qsizetype i = 0; i < entry.trashed.size(); ++i) {
        if (left[i]) {
            result.left.trashed << entry.trashed[i];
        }
    }
    return result;
}

void UndoHistory::AddRedo(const RedoEntry& entry)
{
    // Nothing to do again: none of what it does was undone.
    const bool nothing =
        entry.kind == UndoEntry::Kind::Trash ? entry.put_back.isEmpty()
        : entry.kind == UndoEntry::Kind::Copy || entry.kind == UndoEntry::Kind::NewFolder
            ? entry.in_trash.isEmpty()
            : entry.items.isEmpty();
    if (!nothing) {
        redo_entries_ << entry;
    }
}

const RedoEntry* UndoHistory::GetLastRedo() const
{
    return redo_entries_.isEmpty() ? nullptr : &redo_entries_.last();
}

RedoEntry UndoHistory::TakeLastRedo()
{
    return redo_entries_.isEmpty() ? RedoEntry() : redo_entries_.takeLast();
}

QString UndoHistory::CheckRedo(const RedoEntry& entry)
{
    // The items put back by undoing leave their places first: the others
    // can take them.
    for (const QString& path : entry.put_back) {
        if (!ItemExists(path)) {
            return NotThere(path);
        }
    }
    // Another item since undoing left it there (docs/milestones/
    // M31-bug-fixes.md): its size or time of change differs, or its kind.
    for (const ItemStamp& stamp : entry.stamps) {
        const QFileInfo now(stamp.path);
        if (!now.exists()) {
            continue;  // as told below
        }
        const bool changed = stamp.folder ? !now.isDir()
                                          : now.isDir() || now.size() != stamp.size ||
                                                now.lastModified(QTimeZone::UTC) != stamp.modified;
        if (changed) {
            return Changed(stamp.path);
        }
    }
    switch (entry.kind) {
        case UndoEntry::Kind::Rename:
        case UndoEntry::Kind::Move:
            for (const TransferredItem& item : entry.items) {
                if (!ItemExists(item.source)) {
                    return NotThere(item.source);
                }
                if (IsTakenByAnother(item.target, item.source) &&
                    !HasPath(entry.put_back, item.target)) {
                    return Taken(item.target);
                }
            }
            break;
        case UndoEntry::Kind::Copy:
        case UndoEntry::Kind::NewFolder:
            for (const TrashedItem& item : entry.in_trash) {
                if (item.trash_path.isEmpty() || !ItemExists(item.trash_path)) {
                    return NotInTrash(item.path);
                }
                if (ItemExists(item.path) && !HasPath(entry.put_back, item.path)) {
                    return Taken(item.path);
                }
            }
            break;
        case UndoEntry::Kind::Trash:
            break;
    }
    return QString();
}

RedoResult UndoHistory::Redo(const RedoEntry& entry, IJobControl& control) const
{
    qCInfo(lcVfs).noquote() << "Redoing a" << KindName(entry.kind) << "of"
                            << entry.items.size() + entry.put_back.size() << "items";
    RedoResult result;
    result.left.kind = entry.kind;
    result.undo.kind = entry.kind;
    // What is left keeps the stamps of its items (CheckRedo()).
    const auto finish = [&result, &entry] {
        result.left.stamps = StampsLeft(entry.stamps, result.left);
        return result;
    };
    FileOperations operations(shell_);
    FileProgress progress;
    const bool from_trash =
        entry.kind == UndoEntry::Kind::Copy || entry.kind == UndoEntry::Kind::NewFolder;
    progress.total_items =
        entry.put_back.size() + (from_trash ? entry.in_trash.size() : entry.items.size());
    // Reports the item about to be done again; false once canceled, and
    // then what comes after it is left as it is.
    const auto next = [&progress, &control](const QString& path) {
        progress.current = path;
        control.Report(progress);
        return !control.IsCanceled();
    };
    // The items put back by undoing go to the trash again first: deleted
    // again, or the places of the items pasted freed. Where one stays, what
    // would take its place is left.
    // An item before the folder it is in, as deleted (docs/milestones/
    // M31-bug-fixes.md); otherwise as put back. What is left keeps the order.
    QStringList kept;
    const QList<qsizetype> order = NestedOrder(entry.put_back, false);
    QList<bool> left(entry.put_back.size(), false);
    const auto keep_left = [&result, &entry, &left] {
        for (qsizetype i = 0; i < entry.put_back.size(); ++i) {
            if (left[i]) {
                result.left.put_back << entry.put_back[i];
            }
        }
    };
    for (qsizetype n = 0; n < order.size(); ++n) {
        const QString& path = entry.put_back[order[n]];
        if (!next(path)) {
            result.canceled = true;
            for (qsizetype m = n; m < order.size(); ++m) {
                left[order[m]] = true;
            }
            keep_left();
            result.left.items = entry.items;
            result.left.in_trash = entry.in_trash;
            return finish();
        }
        QString trash_path;
        QString error;
        if (shell_.MoveToTrash(path, &trash_path, &error)) {
            qCInfo(lcVfs).noquote() << "Moved to the trash again:" << Native(path);
            if (entry.kind == UndoEntry::Kind::Trash) {
                result.gone << path;  // otherwise its place is taken again
            }
            if (!trash_path.isEmpty()) {
                result.undo.trashed.append({path, trash_path});
            }
        } else {
            result.failed.append({path, error});
            left[order[n]] = true;
            kept << path;
            qCWarning(lcVfs).noquote()
                << "Cannot move to the trash again:" << Native(path) << "-" << error;
        }
        ++progress.done_items;
    }
    keep_left();
    switch (entry.kind) {
        case UndoEntry::Kind::Rename:
            for (const TransferredItem& item : entry.items) {
                next(item.source);  // one name: not stopped halfway
                const RenameResult renamed =
                    operations.Rename(item.source, QFileInfo(item.target).fileName(), true);
                if (renamed.problem == RenameProblem::None) {
                    result.redone << renamed.new_path;
                    result.undo.items.append({item.source, renamed.new_path});
                } else {
                    result.failed.append({item.source, renamed.problem == RenameProblem::NameTaken
                                                           ? Taken(item.target)
                                                           : renamed.reason});
                    result.left.items << item;
                }
                ++progress.done_items;
            }
            break;
        case UndoEntry::Kind::Trash:
            break;  // deleted again above
        case UndoEntry::Kind::Copy:
        case UndoEntry::Kind::NewFolder:
            for (qsizetype i = 0; i < entry.in_trash.size(); ++i) {
                const TrashedItem& item = entry.in_trash[i];
                // The original of the copy, for undoing it again.
                const auto original = std::find_if(
                    entry.items.cbegin(), entry.items.cend(),
                    [&item](const TransferredItem& at) { return at.target == item.path; });
                const TransferredItem done = original != entry.items.cend()
                                                 ? *original
                                                 : TransferredItem{QString(), item.path};
                if (!next(item.path)) {
                    result.canceled = true;
                    for (qsizetype j = i; j < entry.in_trash.size(); ++j) {
                        result.left.in_trash << entry.in_trash[j];
                    }
                    result.left.items = entry.items;
                    return finish();
                }
                QString error;
                if (HasPath(kept, item.path)) {
                    result.failed.append({item.path, Taken(item.path)});
                    result.left.in_trash << item;
                    result.left.items << done;
                } else if (operations.RestoreFromTrash(item, &error)) {
                    result.redone << item.path;
                    result.undo.items << done;
                    // As it is back, to compare when undone again (code
                    // review, M31.5).
                    result.undo.made << FileTransfer::ItemIdentity(done.target, false);
                } else {
                    result.failed.append({item.path, error});
                    result.left.in_trash << item;
                    result.left.items << done;
                }
                ++progress.done_items;
            }
            break;
        case UndoEntry::Kind::Move: {
            // Where each item went, as a paste would move it; not where an
            // item kept its place.
            TransferPlan plan;
            plan.mode = TransferMode::Move;
            for (const TransferredItem& item : entry.items) {
                if (HasPath(kept, item.target)) {
                    result.failed.append({item.source, Taken(item.target)});
                    result.left.items << item;
                    continue;
                }
                QDir().mkpath(QFileInfo(item.target).absolutePath());
                TransferItem again;
                again.source = item.source;
                again.target = item.target;
                plan.items << again;
            }
            if (!plan.items.isEmpty()) {
                plan.folder = QFileInfo(plan.items.first().target).absolutePath();
                const TransferResult moved = FileTransfer(shell_, same_volume_).Run(plan, control);
                QSet<QString> done;  // where the items moved again were
                for (const TransferredItem& item : moved.done) {
                    result.redone << item.target;
                    result.gone << item.source;
                    result.undo.items << item;
                    done.insert(item.source);
                }
                result.failed << moved.failed;
                for (const TransferItem& item : plan.items) {
                    if (!done.contains(item.source)) {
                        result.left.items.append({item.source, item.target});
                    }
                }
                if (moved.canceled) {
                    result.canceled = true;
                    return finish();
                }
            }
            progress.done_items += entry.items.size();
            break;
        }
    }
    return finish();
}

void UndoHistory::Add(const UndoEntry& entry)
{
    if (entry.items.isEmpty() && entry.trashed.isEmpty()) {
        return;  // nothing changed
    }
    entries_ << entry;
}

}  // namespace tsuzuku
