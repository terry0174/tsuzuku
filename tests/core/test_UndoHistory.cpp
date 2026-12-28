#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>

#include <algorithm>
#include <memory>
#include <optional>

#include "FakeJobControl.h"
#include "FakeShell.h"
#include "core/FileOperations.h"
#include "core/FileTransfer.h"
#include "core/UndoHistory.h"

namespace tsuzuku {

namespace {

// Writes a file of size bytes of fill, so that a wrong item shows.
void CreateFile(const QString& path, qint64 size = 3, char fill = 'x')
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    QCOMPARE(file.write(QByteArray(size, fill)), size);
}

QByteArray Content(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

bool Exists(const QString& path)
{
    return QFileInfo::exists(path);
}

// What folder holds, at any depth: the paths inside it, a folder ending with
// "/" and a file with its size.
QStringList Tree(const QString& folder)
{
    QStringList entries;
    QDirIterator it(folder, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System,
                    QDirIterator::Subdirectories);
    const QDir base(folder);
    while (it.hasNext()) {
        const QFileInfo info = it.nextFileInfo();
        const QString path = base.relativeFilePath(info.filePath());
        entries << (info.isDir() ? path + QLatin1Char('/')
                                 : QStringLiteral("%1 %2").arg(path).arg(info.size()));
    }
    entries.sort();
    return entries;
}

QString Native(const QString& path)
{
    return QDir::toNativeSeparators(path);
}

FileTransfer::SameVolumeCheck SameVolume(bool same)
{
    return [same](const QString&, const QString&) {
        return same;
    };
}

}  // namespace

class TestUndoHistory : public QObject {
    Q_OBJECT

private slots:
    void init();
    void add_nothingChanged_keepsNothing();
    void getLast_isTheLatestOperation();
    void undo_rename_givesTheOldNameBack();
    void undo_renameFromANameWithASpaceAround_givesItBackAsItWas();
    void undo_trash_restoresEachItem();
    void undo_copy_movesTheCopiesToTheTrash();
    void undo_newFolder_movesItToTheTrash();
    void undo_move_movesTheItemsBack();
    void undo_moveToAnotherVolume_movesTheItemsBack();
    void undo_pasteThatReplaced_restoresTheItemsReplaced_data();
    void undo_pasteThatReplaced_restoresTheItemsReplaced();
    void undo_oneAfterAnother_goesBackStepByStep();
    void undo_failure_isReportedAndTheRestUndone();
    void undo_canceled_leavesTheRestToUndo();
    void check_itemNotThere_explains();
    void check_placeTaken_explains();
    void check_notInTheTrash_explains();
    void check_copyNotThere_explains();
    void check_newFolderNotThere_explains();
    void check_copyReplacedSince_explains();
    void check_newFolderReplacedSince_explains();
    void check_copyReplacedAfterARedo_explains();
    void check_copyLeftByAnUndoInPartReplaced_explains();
    void check_renameOfTheCaseOnly_canBeUndone();
    void redo_rename_namedAgainThenUndoneAgain();
    void redo_trash_deletedAgain();
    void redo_copy_theCopiesBackFromTheTrash();
    void redo_newFolder_backFromTheTrash();
    void redo_move_movedAgain();
    void redo_pasteThatReplaced_theReplacedToTheTrashFirst_data();
    void redo_pasteThatReplaced_theReplacedToTheTrashFirst();
    void redo_newOperation_nothingToRedo_sameNameKeepsIt();
    void redo_failure_reportedTheRestRedoneTheFailedLeft();
    void checkRedo_itemGoneOrPlaceTaken_explains();
    void checkRedo_itemChangedAfterTheUndo_saysWhy_data();
    void checkRedo_itemChangedAfterTheUndo_saysWhy();
    void checkRedo_folderChangedInsideAfterTheUndo_canBeDone();
    void undoAndRedo_toldWhatLeftItsPlace();
    void undo_folderAndAnItemInsideDeleted_allPutBack();

private:
    QString Path(const QString& name) const { return dir_->filePath(name); }
    // Pastes as the user would: plans, answers the conflicts with choice and
    // runs.
    TransferResult Paste(FakeShell& shell, const QStringList& sources, const QString& folder,
                         TransferMode mode, ConflictChoice choice = ConflictChoice::KeepBoth,
                         bool same_volume = true) const;

    std::unique_ptr<QTemporaryDir> dir_;
};

void TestUndoHistory::init()
{
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a"))));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("b"))));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("c"))));
}

TransferResult TestUndoHistory::Paste(FakeShell& shell, const QStringList& sources,
                                      const QString& folder, TransferMode mode,
                                      ConflictChoice choice, bool same_volume) const
{
    TransferPlan plan = FileTransfer::Plan(sources, folder, mode);
    FileTransfer::ResolveConflicts(
        plan, [choice](const TransferItem&, int) { return std::optional<ConflictChoice>(choice); });
    FileTransfer transfer(shell, SameVolume(same_volume));
    FakeJobControl control;
    return transfer.Run(plan, control);
}

void TestUndoHistory::add_nothingChanged_keepsNothing()
{
    FakeShell shell;
    UndoHistory history(shell);
    history.AddTransfer(TransferResult());  // nothing pasted
    // Deleted for good: cannot be undone.
    DeleteResult for_good;
    for_good.deleted << Path(QStringLiteral("a/001.jpg"));
    history.AddDeletion(for_good);
    // In the trash, but the system did not tell where.
    DeleteResult unknown;
    unknown.deleted << Path(QStringLiteral("a/002.jpg"));
    unknown.trashed.append({Path(QStringLiteral("a/002.jpg")), QString()});
    history.AddDeletion(unknown);
    QVERIFY(!history.CanUndo());
    QVERIFY(history.GetLast() == nullptr);
}

void TestUndoHistory::getLast_isTheLatestOperation()
{
    FakeShell shell;
    UndoHistory history(shell);
    history.AddRename(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/封面.jpg")));
    DeleteResult deleted;
    deleted.deleted << Path(QStringLiteral("a/002.jpg"));
    deleted.trashed.append({Path(QStringLiteral("a/002.jpg")), Path(QStringLiteral("trash/1"))});
    history.AddDeletion(deleted);
    QVERIFY(history.CanUndo());
    QCOMPARE(history.GetLast()->kind, UndoEntry::Kind::Trash);
    const UndoEntry last = history.TakeLast();
    QCOMPARE(last.trashed.size(), 1);
    QCOMPARE(last.trashed[0].path, Path(QStringLiteral("a/002.jpg")));
    QCOMPARE(last.trashed[0].trash_path, Path(QStringLiteral("trash/1")));
    QCOMPARE(history.GetLast()->kind, UndoEntry::Kind::Rename);
    QCOMPARE(history.GetLast()->items.size(), 1);
    QCOMPARE(history.GetLast()->items[0].source, Path(QStringLiteral("a/001.jpg")));
    QCOMPARE(history.GetLast()->items[0].target, Path(QStringLiteral("a/封面.jpg")));
    history.TakeLast();
    QVERIFY(!history.CanUndo());
}

void TestUndoHistory::undo_rename_givesTheOldNameBack()
{
    CreateFile(Path(QStringLiteral("a/封面.jpg")));  // renamed from 001.jpg
    FakeShell shell;
    UndoHistory history(shell);
    history.AddRename(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/封面.jpg")));
    const UndoEntry entry = history.TakeLast();
    QCOMPARE(UndoHistory::Check(entry), QString());
    FakeJobControl control;
    QTest::ignoreMessage(QtInfoMsg,
                         QRegularExpression(QStringLiteral("Renamed.*封面\\.jpg.*001\\.jpg")));
    const UndoResult result = history.Undo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.restored, QStringList{Path(QStringLiteral("a/001.jpg"))});
    QVERIFY(Exists(Path(QStringLiteral("a/001.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("a/封面.jpg"))));
}

void TestUndoHistory::undo_renameFromANameWithASpaceAround_givesItBackAsItWas()
{
    // M22: undone with the checks of a new name, the old name lost its space
    // and was the name now: "undone", but nothing changed.
    CreateFile(Path(QStringLiteral("a/001.jpg")));  // renamed from " 001.jpg"
    FakeShell shell;
    UndoHistory history(shell);
    history.AddRename(Path(QStringLiteral("a/ 001.jpg")), Path(QStringLiteral("a/001.jpg")));
    const UndoEntry entry = history.TakeLast();
    FakeJobControl control;
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Renamed")));
    const UndoResult result = history.Undo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.restored, QStringList{Path(QStringLiteral("a/ 001.jpg"))});
    QVERIFY(Exists(Path(QStringLiteral("a/ 001.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("a/001.jpg"))));
}

void TestUndoHistory::undo_trash_restoresEachItem()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")));
    const QStringList before = Tree(Path(QStringLiteral("a")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell);
    history.AddDeletion(operations.Delete(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))}, true));
    QVERIFY(Tree(Path(QStringLiteral("a"))).isEmpty());
    const UndoEntry entry = history.TakeLast();
    QCOMPARE(entry.kind, UndoEntry::Kind::Trash);
    QCOMPARE(UndoHistory::Check(entry), QString());
    FakeJobControl control;
    const UndoResult result = history.Undo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.restored,
             (QStringList{Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))}));
    QCOMPARE(Tree(Path(QStringLiteral("a"))), before);
    QCOMPARE(shell.restored.size(), 2);
    QVERIFY(Tree(Path(QStringLiteral("trash"))).isEmpty());
}

void TestUndoHistory::undo_copy_movesTheCopiesToTheTrash()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    const TransferResult pasted =
        Paste(shell, {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))},
              Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(pasted.done.size(), 2);
    UndoHistory history(shell);
    history.AddTransfer(pasted);
    QCOMPARE(history.GetLast()->kind, UndoEntry::Kind::Copy);
    const UndoEntry entry = history.TakeLast();
    QCOMPARE(UndoHistory::Check(entry), QString());
    FakeJobControl control;
    const UndoResult result = history.Undo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QVERIFY(result.restored.isEmpty());
    QVERIFY(Tree(Path(QStringLiteral("b"))).isEmpty());
    // To the trash, where they can be taken back from; not deleted for good.
    QCOMPARE(shell.trashed,
             (QStringList{Path(QStringLiteral("b/001.jpg")), Path(QStringLiteral("b/002.jpg"))}));
    QVERIFY(shell.deleted.isEmpty());
    QVERIFY(Exists(Path(QStringLiteral("a/001.jpg"))));
    QVERIFY(Exists(Path(QStringLiteral("a/002.jpg"))));
}

void TestUndoHistory::undo_newFolder_movesItToTheTrash()
{
    // M10-03: to the trash, as a copy undone: it may hold something by now.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/新增資料夾"))));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    UndoHistory history(shell);
    history.AddNewFolder(Path(QStringLiteral("a/新增資料夾")));
    QCOMPARE(history.GetLast()->kind, UndoEntry::Kind::NewFolder);
    const UndoEntry entry = history.TakeLast();
    QCOMPARE(UndoHistory::Check(entry), QString());

    FakeJobControl control;
    const UndoResult result = history.Undo(entry, control);

    QVERIFY(result.failed.isEmpty());
    QVERIFY(result.restored.isEmpty());
    QCOMPARE(shell.trashed, QStringList{Path(QStringLiteral("a/新增資料夾"))});
    QVERIFY(shell.deleted.isEmpty());
    QVERIFY(!Exists(Path(QStringLiteral("a/新增資料夾"))));
}

void TestUndoHistory::undo_move_movesTheItemsBack()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 7);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 9);
    const QStringList before = Tree(Path(QStringLiteral("a")));
    FakeShell shell;
    const TransferResult pasted =
        Paste(shell, {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
              Path(QStringLiteral("b")), TransferMode::Move);
    QCOMPARE(pasted.done.size(), 2);
    UndoHistory history(shell, SameVolume(true));
    history.AddTransfer(pasted);
    QCOMPARE(history.GetLast()->kind, UndoEntry::Kind::Move);
    const UndoEntry entry = history.TakeLast();
    QCOMPARE(UndoHistory::Check(entry), QString());
    FakeJobControl control;
    const UndoResult result = history.Undo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.restored,
             (QStringList{Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))}));
    QCOMPARE(Tree(Path(QStringLiteral("a"))), before);
    QVERIFY(Tree(Path(QStringLiteral("b"))).isEmpty());
}

void TestUndoHistory::undo_moveToAnotherVolume_movesTheItemsBack()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 7);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 9);
    const QStringList before = Tree(Path(QStringLiteral("a")));
    FakeShell shell;
    const TransferResult pasted =
        Paste(shell, {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
              Path(QStringLiteral("b")), TransferMode::Move, ConflictChoice::KeepBoth, false);
    QCOMPARE(pasted.done.size(), 2);
    UndoHistory history(shell, SameVolume(false));
    history.AddTransfer(pasted);
    const UndoEntry entry = history.TakeLast();
    FakeJobControl control;
    const UndoResult result = history.Undo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(Tree(Path(QStringLiteral("a"))), before);
    QVERIFY(Tree(Path(QStringLiteral("b"))).isEmpty());
    // Copied back: the bytes counted.
    QVERIFY(std::any_of(control.reports.cbegin(), control.reports.cend(),
                        [](const FileProgress& progress) { return progress.total_bytes == 16; }));
}

void TestUndoHistory::undo_pasteThatReplaced_restoresTheItemsReplaced_data()
{
    QTest::addColumn<bool>("move");
    QTest::newRow("copy") << false;
    QTest::newRow("move") << true;
}

void TestUndoHistory::undo_pasteThatReplaced_restoresTheItemsReplaced()
{
    QFETCH(bool, move);
    CreateFile(Path(QStringLiteral("a/001.jpg")), 5, 'n');
    CreateFile(Path(QStringLiteral("b/001.jpg")), 3, 'o');
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    const TransferResult pasted =
        Paste(shell, {Path(QStringLiteral("a/001.jpg"))}, Path(QStringLiteral("b")),
              move ? TransferMode::Move : TransferMode::Copy, ConflictChoice::Replace);
    QCOMPARE(pasted.replaced.size(), 1);
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(5, 'n'));
    UndoHistory history(shell, SameVolume(true));
    history.AddTransfer(pasted);
    const UndoEntry entry = history.TakeLast();
    // The item replaced goes back where the pasted one is now: that one
    // goes first.
    QCOMPARE(UndoHistory::Check(entry), QString());
    FakeJobControl control;
    const UndoResult result = history.Undo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(3, 'o'));
    QCOMPARE(Content(Path(QStringLiteral("a/001.jpg"))), QByteArray(5, 'n'));
    QVERIFY(result.restored.contains(Path(QStringLiteral("b/001.jpg"))));
}

// docs/milestones/M29.5-tree-jump-redo.md, 設計重點 5: what was undone, done
// again (UndoResult::redo), and undone again after (RedoResult::undo).
void TestUndoHistory::redo_rename_namedAgainThenUndoneAgain()
{
    CreateFile(Path(QStringLiteral("a/封面.jpg")));  // renamed from 001.jpg
    FakeShell shell;
    UndoHistory history(shell);
    history.AddRename(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/封面.jpg")));
    QVERIFY(!history.CanRedo());
    FakeJobControl control;
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Renamed")));
    const UndoResult undone = history.Undo(history.TakeLast(), control);
    history.AddRedo(undone.redo);
    QVERIFY(!history.CanUndo());
    QVERIFY(history.CanRedo());
    QCOMPARE(history.GetLastRedo()->kind, UndoEntry::Kind::Rename);

    const RedoEntry entry = history.TakeLastRedo();
    QCOMPARE(UndoHistory::CheckRedo(entry), QString());
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Renamed")));
    const RedoResult result = history.Redo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.redone, QStringList{Path(QStringLiteral("a/封面.jpg"))});
    QVERIFY(Exists(Path(QStringLiteral("a/封面.jpg"))));
    QVERIFY(!Exists(Path(QStringLiteral("a/001.jpg"))));
    // Back on the list of what can be undone.
    history.Add(result.undo);
    QVERIFY(history.CanUndo());
    QCOMPARE(history.GetLast()->kind, UndoEntry::Kind::Rename);
    QCOMPARE(history.GetLast()->items[0].source, Path(QStringLiteral("a/001.jpg")));
    QCOMPARE(history.GetLast()->items[0].target, Path(QStringLiteral("a/封面.jpg")));
    QVERIFY(!history.CanRedo());
}

void TestUndoHistory::redo_trash_deletedAgain()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell);
    history.AddDeletion(operations.Delete(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))}, true));
    FakeJobControl control;
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    QVERIFY(Exists(Path(QStringLiteral("a/001.jpg"))));

    const RedoEntry entry = history.TakeLastRedo();
    QCOMPARE(entry.kind, UndoEntry::Kind::Trash);
    QCOMPARE(UndoHistory::CheckRedo(entry), QString());
    const RedoResult result = history.Redo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QVERIFY(result.redone.isEmpty());  // nothing to select: gone
    QVERIFY(Tree(Path(QStringLiteral("a"))).isEmpty());
    QCOMPARE(shell.trashed.size(), 4);  // twice each
    // Undone again: put back from where they are in the trash now.
    QCOMPARE(result.undo.kind, UndoEntry::Kind::Trash);
    QCOMPARE(result.undo.trashed.size(), 2);
    QCOMPARE(UndoHistory::Check(result.undo), QString());
    history.Undo(result.undo, control);
    QVERIFY(Exists(Path(QStringLiteral("a/001.jpg"))));
    QVERIFY(Exists(Path(QStringLiteral("a/第1卷"))));
}

void TestUndoHistory::redo_copy_theCopiesBackFromTheTrash()
{
    // Undoing a copy keeps where its copies are in the trash (only logged
    // before): put back from there.
    CreateFile(Path(QStringLiteral("a/001.jpg")), 4);
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    UndoHistory history(shell);
    history.AddTransfer(Paste(shell, {Path(QStringLiteral("a/001.jpg"))}, Path(QStringLiteral("b")),
                              TransferMode::Copy));
    FakeJobControl control;
    const UndoResult undone = history.Undo(history.TakeLast(), control);
    QCOMPARE(undone.redo.in_trash.size(), 1);
    QCOMPARE(undone.redo.in_trash[0].path, Path(QStringLiteral("b/001.jpg")));
    history.AddRedo(undone.redo);

    const RedoEntry entry = history.TakeLastRedo();
    QCOMPARE(entry.kind, UndoEntry::Kind::Copy);
    QCOMPARE(UndoHistory::CheckRedo(entry), QString());
    const RedoResult result = history.Redo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.redone, QStringList{Path(QStringLiteral("b/001.jpg"))});
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(4, 'x'));
    QCOMPARE(result.undo.kind, UndoEntry::Kind::Copy);
    QCOMPARE(result.undo.items.size(), 1);
    QCOMPARE(result.undo.items[0].source, Path(QStringLiteral("a/001.jpg")));
    QCOMPARE(result.undo.items[0].target, Path(QStringLiteral("b/001.jpg")));
}

void TestUndoHistory::redo_newFolder_backFromTheTrash()
{
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/新增資料夾"))));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    UndoHistory history(shell);
    history.AddNewFolder(Path(QStringLiteral("a/新增資料夾")));
    FakeJobControl control;
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    QVERIFY(!Exists(Path(QStringLiteral("a/新增資料夾"))));

    const RedoEntry entry = history.TakeLastRedo();
    QCOMPARE(entry.kind, UndoEntry::Kind::NewFolder);
    QCOMPARE(UndoHistory::CheckRedo(entry), QString());
    const RedoResult result = history.Redo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.redone, QStringList{Path(QStringLiteral("a/新增資料夾"))});
    QVERIFY(QFileInfo(Path(QStringLiteral("a/新增資料夾"))).isDir());
    QCOMPARE(result.undo.kind, UndoEntry::Kind::NewFolder);
    QCOMPARE(result.undo.items[0].target, Path(QStringLiteral("a/新增資料夾")));
}

void TestUndoHistory::redo_move_movedAgain()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")), 7);
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")), 9);
    FakeShell shell;
    UndoHistory history(shell, SameVolume(true));
    history.AddTransfer(Paste(shell,
                              {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/第1卷"))},
                              Path(QStringLiteral("b")), TransferMode::Move));
    const QStringList moved = Tree(Path(QStringLiteral("b")));
    FakeJobControl control;
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    QVERIFY(Tree(Path(QStringLiteral("b"))).isEmpty());

    const RedoEntry entry = history.TakeLastRedo();
    QCOMPARE(entry.kind, UndoEntry::Kind::Move);
    QCOMPARE(UndoHistory::CheckRedo(entry), QString());
    const RedoResult result = history.Redo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(result.redone,
             (QStringList{Path(QStringLiteral("b/001.jpg")), Path(QStringLiteral("b/第1卷"))}));
    QCOMPARE(Tree(Path(QStringLiteral("b"))), moved);
    QVERIFY(Tree(Path(QStringLiteral("a"))).isEmpty());
    QCOMPARE(result.undo.kind, UndoEntry::Kind::Move);
    QCOMPARE(result.undo.items.size(), 2);
    QCOMPARE(UndoHistory::Check(result.undo), QString());
}

void TestUndoHistory::redo_pasteThatReplaced_theReplacedToTheTrashFirst_data()
{
    QTest::addColumn<bool>("move");
    QTest::newRow("copy") << false;
    QTest::newRow("move") << true;
}

void TestUndoHistory::redo_pasteThatReplaced_theReplacedToTheTrashFirst()
{
    // The item replaced, put back by undoing, goes to the trash again before
    // the pasted one takes its place again.
    QFETCH(bool, move);
    CreateFile(Path(QStringLiteral("a/001.jpg")), 5, 'n');
    CreateFile(Path(QStringLiteral("b/001.jpg")), 3, 'o');
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    UndoHistory history(shell, SameVolume(true));
    history.AddTransfer(Paste(shell, {Path(QStringLiteral("a/001.jpg"))}, Path(QStringLiteral("b")),
                              move ? TransferMode::Move : TransferMode::Copy,
                              ConflictChoice::Replace));
    FakeJobControl control;
    const UndoResult undone = history.Undo(history.TakeLast(), control);
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(3, 'o'));
    QCOMPARE(undone.redo.put_back, QStringList{Path(QStringLiteral("b/001.jpg"))});
    history.AddRedo(undone.redo);

    const RedoEntry entry = history.TakeLastRedo();
    QCOMPARE(UndoHistory::CheckRedo(entry), QString());  // its place freed first
    const RedoResult result = history.Redo(entry, control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(5, 'n'));
    QCOMPARE(Exists(Path(QStringLiteral("a/001.jpg"))), !move);
    // Undone again: the one replaced back from the trash once more.
    QCOMPARE(result.undo.trashed.size(), 1);
    QCOMPARE(result.undo.trashed[0].path, Path(QStringLiteral("b/001.jpg")));
    QCOMPARE(UndoHistory::Check(result.undo), QString());
    history.Undo(result.undo, control);
    QCOMPARE(Content(Path(QStringLiteral("b/001.jpg"))), QByteArray(3, 'o'));
}

void TestUndoHistory::redo_newOperation_nothingToRedo_sameNameKeepsIt()
{
    // A new operation takes what can be redone away; one that changed
    // nothing (the same name) does not.
    CreateFile(Path(QStringLiteral("a/封面.jpg")));
    FakeShell shell;
    UndoHistory history(shell);
    history.AddRename(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/封面.jpg")));
    FakeJobControl control;
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Renamed")));
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    QVERIFY(history.CanRedo());
    history.AddRename(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/001.jpg")));
    history.AddTransfer(TransferResult());  // nothing pasted
    QVERIFY(history.CanRedo());
    // Put back on the list (UndoResult::left): not new.
    UndoEntry left;
    left.kind = UndoEntry::Kind::Rename;
    left.items.append({Path(QStringLiteral("a/x.jpg")), Path(QStringLiteral("a/y.jpg"))});
    history.Add(left);
    QVERIFY(history.CanRedo());
    history.AddNewFolder(Path(QStringLiteral("a/新增資料夾")));
    QVERIFY(!history.CanRedo());
    QVERIFY(history.GetLastRedo() == nullptr);
}

void TestUndoHistory::redo_failure_reportedTheRestRedoneTheFailedLeft()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell);
    history.AddDeletion(operations.Delete(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))}, true));
    FakeJobControl control;
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    shell.failing.insert(Path(QStringLiteral("a/001.jpg")));
    const RedoResult result = history.Redo(history.TakeLastRedo(), control);
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/001.jpg")));
    QVERIFY(!Exists(Path(QStringLiteral("a/002.jpg"))));
    QCOMPARE(result.undo.trashed.size(), 1);
    QCOMPARE(result.left.put_back, QStringList{Path(QStringLiteral("a/001.jpg"))});
    history.AddRedo(result.left);
    QVERIFY(history.CanRedo());
}

void TestUndoHistory::checkRedo_itemGoneOrPlaceTaken_explains()
{
    // As Check(): an item gone, or a place taken, redoes nothing.
    CreateFile(Path(QStringLiteral("a/封面.jpg")));
    FakeShell shell;
    UndoHistory history(shell);
    history.AddRename(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/封面.jpg")));
    FakeJobControl control;
    QTest::ignoreMessage(QtInfoMsg, QRegularExpression(QStringLiteral("Renamed")));
    const RedoEntry entry = history.Undo(history.TakeLast(), control).redo;
    CreateFile(Path(QStringLiteral("a/封面.jpg")));  // another item where it goes again
    QCOMPARE(UndoHistory::CheckRedo(entry), QStringLiteral("Another item is at \"%1\" now.")
                                                .arg(Native(Path(QStringLiteral("a/封面.jpg")))));
    QVERIFY(QFile::remove(Path(QStringLiteral("a/001.jpg"))));
    QCOMPARE(UndoHistory::CheckRedo(entry), QStringLiteral("\"%1\" is not there any more.")
                                                .arg(Native(Path(QStringLiteral("a/001.jpg")))));
}

void TestUndoHistory::undo_oneAfterAnother_goesBackStepByStep()
{
    // As in the acceptance list: rename, delete, copy, move; then undo all.
    CreateFile(Path(QStringLiteral("a/001.jpg")), 4);
    CreateFile(Path(QStringLiteral("a/002.jpg")), 6);
    const QStringList before = Tree(Path(QStringLiteral("a")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell, SameVolume(true));
    const RenameResult renamed =
        operations.Rename(Path(QStringLiteral("a/001.jpg")), QStringLiteral("封面.jpg"));
    QCOMPARE(renamed.problem, RenameProblem::None);
    history.AddRename(Path(QStringLiteral("a/001.jpg")), renamed.new_path);
    history.AddDeletion(operations.Delete({Path(QStringLiteral("a/002.jpg"))}, true));
    history.AddTransfer(Paste(shell, {Path(QStringLiteral("a/封面.jpg"))},
                              Path(QStringLiteral("b")), TransferMode::Copy));
    history.AddTransfer(Paste(shell, {Path(QStringLiteral("b/封面.jpg"))},
                              Path(QStringLiteral("c")), TransferMode::Move));
    const QList<UndoEntry::Kind> expected{UndoEntry::Kind::Move, UndoEntry::Kind::Copy,
                                          UndoEntry::Kind::Trash, UndoEntry::Kind::Rename};
    for (const UndoEntry::Kind kind : expected) {
        QVERIFY(history.CanUndo());
        QCOMPARE(history.GetLast()->kind, kind);
        const UndoEntry entry = history.TakeLast();
        QCOMPARE(UndoHistory::Check(entry), QString());
        FakeJobControl control;
        QVERIFY(history.Undo(entry, control).failed.isEmpty());
    }
    QVERIFY(!history.CanUndo());
    QCOMPARE(Tree(Path(QStringLiteral("a"))), before);
    QVERIFY(Tree(Path(QStringLiteral("b"))).isEmpty());
    QVERIFY(Tree(Path(QStringLiteral("c"))).isEmpty());
}

void TestUndoHistory::undo_failure_isReportedAndTheRestUndone()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell);
    history.AddDeletion(operations.Delete(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))}, true));
    shell.failing.insert(Path(QStringLiteral("a/001.jpg")));  // restoring it fails
    const UndoEntry entry = history.TakeLast();
    FakeJobControl control;
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("001\\.jpg.*in use")));
    const UndoResult result = history.Undo(entry, control);
    QCOMPARE(result.failed.size(), 1);
    QCOMPARE(result.failed[0].path, Path(QStringLiteral("a/001.jpg")));
    QCOMPARE(result.failed[0].reason, QStringLiteral("in use"));
    QCOMPARE(result.restored, QStringList{Path(QStringLiteral("a/002.jpg"))});
    QVERIFY(Exists(Path(QStringLiteral("a/002.jpg"))));
    // Left to undo again, once it can be.
    QCOMPARE(result.left.kind, UndoEntry::Kind::Trash);
    QVERIFY(result.left.items.isEmpty());
    QCOMPARE(result.left.trashed.size(), 1);
    QCOMPARE(result.left.trashed[0].path, Path(QStringLiteral("a/001.jpg")));
}

void TestUndoHistory::undo_canceled_leavesTheRestToUndo()
{
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell);
    history.AddDeletion(operations.Delete(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))}, true));
    FakeJobControl control;
    control.cancel_when = [this](const FileProgress& progress) {
        return progress.current == Path(QStringLiteral("a/002.jpg"));
    };
    const UndoResult result = history.Undo(history.TakeLast(), control);
    QVERIFY(result.canceled);
    QCOMPARE(result.restored, QStringList{Path(QStringLiteral("a/001.jpg"))});
    QVERIFY(!Exists(Path(QStringLiteral("a/002.jpg"))));
    QCOMPARE(result.left.trashed.size(), 1);
    QCOMPARE(result.left.trashed[0].path, Path(QStringLiteral("a/002.jpg")));
    // What was left can be undone after.
    history.Add(result.left);
    QVERIFY(history.CanUndo());
    const UndoEntry rest = history.TakeLast();
    QCOMPARE(UndoHistory::Check(rest), QString());
    FakeJobControl again;
    QCOMPARE(history.Undo(rest, again).restored, QStringList{Path(QStringLiteral("a/002.jpg"))});
    QVERIFY(Exists(Path(QStringLiteral("a/002.jpg"))));
}

void TestUndoHistory::check_itemNotThere_explains()
{
    // Renamed, then deleted in Explorer.
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::Rename;
    entry.items.append({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/封面.jpg"))});
    const QString problem = UndoHistory::Check(entry);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("a/封面.jpg")))), qPrintable(problem));
}

void TestUndoHistory::check_placeTaken_explains()
{
    // Moved, and then a new item took its place.
    CreateFile(Path(QStringLiteral("b/001.jpg")));
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    UndoEntry moved;
    moved.kind = UndoEntry::Kind::Move;
    moved.items.append({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("b/001.jpg"))});
    QString problem = UndoHistory::Check(moved);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("a/001.jpg")))), qPrintable(problem));
    // Renamed, and then a new item took the old name.
    CreateFile(Path(QStringLiteral("a/封面.jpg")));
    UndoEntry renamed;
    renamed.kind = UndoEntry::Kind::Rename;
    renamed.items.append({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/封面.jpg"))});
    problem = UndoHistory::Check(renamed);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("a/001.jpg")))), qPrintable(problem));
    // Deleted, and then a new item took its place.
    QVERIFY(QDir().mkpath(Path(QStringLiteral("trash"))));
    CreateFile(Path(QStringLiteral("trash/1-001.jpg")));
    UndoEntry trashed;
    trashed.kind = UndoEntry::Kind::Trash;
    trashed.trashed.append(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("trash/1-001.jpg"))});
    problem = UndoHistory::Check(trashed);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("a/001.jpg")))), qPrintable(problem));
}

void TestUndoHistory::check_notInTheTrash_explains()
{
    // The trash was emptied.
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::Trash;
    entry.trashed.append(
        {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("trash/1-001.jpg"))});
    const QString problem = UndoHistory::Check(entry);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("a/001.jpg")))), qPrintable(problem));
}

void TestUndoHistory::check_copyNotThere_explains()
{
    // The copy was deleted in Explorer.
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::Copy;
    entry.items.append({Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("b/001.jpg"))});
    const QString problem = UndoHistory::Check(entry);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("b/001.jpg")))), qPrintable(problem));
}

void TestUndoHistory::check_newFolderNotThere_explains()
{
    // Deleted in Explorer.
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::NewFolder;
    entry.items.append({QString(), Path(QStringLiteral("a/新增資料夾"))});
    const QString problem = UndoHistory::Check(entry);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("a/新增資料夾")))), qPrintable(problem));
}

void TestUndoHistory::check_copyReplacedSince_explains()
{
    // Another item of the copy's name there since (the copy deleted and
    // another copied there, another program): not moved to the trash, which
    // would take the other; the undoing says why (M31.5, CF 的觀察; the redo's,
    // M31).
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    const TransferResult pasted = Paste(shell, {Path(QStringLiteral("a/001.jpg"))},
                                        Path(QStringLiteral("b")), TransferMode::Copy);
    QCOMPARE(pasted.done.size(), 1);
    UndoHistory history(shell);
    history.AddTransfer(pasted);
    const UndoEntry entry = history.TakeLast();
    QCOMPARE(UndoHistory::Check(entry), QString());
    // The copy kept elsewhere, so that the one in its place is another item.
    QVERIFY(QFile::rename(Path(QStringLiteral("b/001.jpg")), Path(QStringLiteral("b/kept.jpg"))));
    CreateFile(Path(QStringLiteral("b/001.jpg")));
    const QString problem = UndoHistory::Check(entry);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("b/001.jpg")))), qPrintable(problem));
}

void TestUndoHistory::check_newFolderReplacedSince_explains()
{
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/新增資料夾"))));
    FakeShell shell;
    UndoHistory history(shell);
    history.AddNewFolder(Path(QStringLiteral("a/新增資料夾")));
    const UndoEntry entry = history.TakeLast();
    QCOMPARE(UndoHistory::Check(entry), QString());
    QVERIFY(QDir(Path(QStringLiteral("a")))
                .rename(QStringLiteral("新增資料夾"), QStringLiteral("kept")));
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/新增資料夾"))));
    const QString problem = UndoHistory::Check(entry);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("a/新增資料夾")))), qPrintable(problem));
}

void TestUndoHistory::check_copyReplacedAfterARedo_explains()
{
    // Done again (back from the trash): the copy as it is then, compared when
    // undone again (code review, M31.5: not compared).
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    UndoHistory history(shell);
    history.AddTransfer(Paste(shell, {Path(QStringLiteral("a/001.jpg"))}, Path(QStringLiteral("b")),
                              TransferMode::Copy));
    FakeJobControl control;
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    const RedoResult redone = history.Redo(history.TakeLastRedo(), control);
    QCOMPARE(redone.redone, QStringList{Path(QStringLiteral("b/001.jpg"))});
    QCOMPARE(UndoHistory::Check(redone.undo), QString());
    QVERIFY(QFile::rename(Path(QStringLiteral("b/001.jpg")), Path(QStringLiteral("b/kept.jpg"))));
    CreateFile(Path(QStringLiteral("b/001.jpg")));
    const QString problem = UndoHistory::Check(redone.undo);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("b/001.jpg")))), qPrintable(problem));
}

void TestUndoHistory::check_copyLeftByAnUndoInPartReplaced_explains()
{
    // Undone in part (a copy that could not be moved to the trash): what is
    // left keeps the copies as made (code review, M31.5).
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    UndoHistory history(shell);
    history.AddTransfer(
        Paste(shell, {Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))},
              Path(QStringLiteral("b")), TransferMode::Copy));
    shell.failing.insert(Path(QStringLiteral("b/002.jpg")));
    FakeJobControl control;
    const UndoResult undone = history.Undo(history.TakeLast(), control);
    QCOMPARE(undone.left.items.size(), 1);
    QCOMPARE(UndoHistory::Check(undone.left), QString());
    QVERIFY(QFile::rename(Path(QStringLiteral("b/002.jpg")), Path(QStringLiteral("b/kept.jpg"))));
    CreateFile(Path(QStringLiteral("b/002.jpg")));
    const QString problem = UndoHistory::Check(undone.left);
    QVERIFY2(problem.contains(Native(Path(QStringLiteral("b/002.jpg")))), qPrintable(problem));
}

void TestUndoHistory::check_renameOfTheCaseOnly_canBeUndone()
{
    // Where the case does not count, the old name is the item itself.
    CreateFile(Path(QStringLiteral("a/Cover.jpg")));
    UndoEntry entry;
    entry.kind = UndoEntry::Kind::Rename;
    entry.items.append({Path(QStringLiteral("a/cover.jpg")), Path(QStringLiteral("a/Cover.jpg"))});
    QCOMPARE(UndoHistory::Check(entry), QString());
}

void TestUndoHistory::undoAndRedo_toldWhatLeftItsPlace()
{
    // What left its place, to select what comes after it (docs/milestones/
    // M31-bug-fixes.md): a copy undone, a move undone and done again, a
    // deletion done again.
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    CreateFile(Path(QStringLiteral("a/002.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell, SameVolume(true));
    FakeJobControl control;
    history.AddTransfer(Paste(shell, {Path(QStringLiteral("a/001.jpg"))}, Path(QStringLiteral("b")),
                              TransferMode::Copy));
    QCOMPARE(history.Undo(history.TakeLast(), control).gone,
             QStringList{Path(QStringLiteral("b/001.jpg"))});
    history.AddTransfer(Paste(shell, {Path(QStringLiteral("a/001.jpg"))}, Path(QStringLiteral("b")),
                              TransferMode::Move));
    const UndoResult moved_back = history.Undo(history.TakeLast(), control);
    QCOMPARE(moved_back.gone, QStringList{Path(QStringLiteral("b/001.jpg"))});
    history.AddRedo(moved_back.redo);
    QCOMPARE(history.Redo(history.TakeLastRedo(), control).gone,
             QStringList{Path(QStringLiteral("a/001.jpg"))});
    history.AddDeletion(operations.Delete({Path(QStringLiteral("a/002.jpg"))}, true));
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    QCOMPARE(history.Redo(history.TakeLastRedo(), control).gone,
             QStringList{Path(QStringLiteral("a/002.jpg"))});
}

void TestUndoHistory::undo_folderAndAnItemInsideDeleted_allPutBack()
{
    // The item deleted first, then its folder (as before the items in a
    // folder also selected were left out): put back in the reverse order,
    // the folder first, all is back; done again in the order deleted
    // (docs/milestones/M31-bug-fixes.md).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/特典"))));
    CreateFile(Path(QStringLiteral("a/特典/特典_01.jpg")));
    CreateFile(Path(QStringLiteral("a/特典/002.jpg")));
    const QStringList before = Tree(Path(QStringLiteral("a")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    shell.restore_makes_folders = true;
    FileOperations operations(shell);
    UndoHistory history(shell);
    history.AddDeletion(operations.Delete(
        {Path(QStringLiteral("a/特典/特典_01.jpg")), Path(QStringLiteral("a/特典"))}, true));
    QVERIFY(Tree(Path(QStringLiteral("a"))).isEmpty());
    FakeJobControl control;
    const UndoResult result = history.Undo(history.TakeLast(), control);
    QVERIFY(result.failed.isEmpty());
    QCOMPARE(Tree(Path(QStringLiteral("a"))), before);
    history.AddRedo(result.redo);
    const RedoResult redone = history.Redo(history.TakeLastRedo(), control);
    QVERIFY(redone.failed.isEmpty());
    QVERIFY(Tree(Path(QStringLiteral("a"))).isEmpty());
}

void TestUndoHistory::checkRedo_itemChangedAfterTheUndo_saysWhy_data()
{
    QTest::addColumn<QString>("kind");
    QTest::newRow("deleted") << QStringLiteral("deleted");
    QTest::newRow("renamed") << QStringLiteral("renamed");
    QTest::newRow("moved") << QStringLiteral("moved");
}

void TestUndoHistory::checkRedo_itemChangedAfterTheUndo_saysWhy()
{
    // Not the item undone any more: another program replaced it since
    // (docs/milestones/M31-bug-fixes.md), its size or time of change other
    // than undoing left them. Not done again, and why.
    QFETCH(QString, kind);
    CreateFile(Path(QStringLiteral("a/001.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell, SameVolume(true));
    if (kind == QLatin1String("deleted")) {
        history.AddDeletion(operations.Delete({Path(QStringLiteral("a/001.jpg"))}, true));
    } else if (kind == QLatin1String("renamed")) {
        QVERIFY(
            QFile::rename(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg"))));
        history.AddRename(Path(QStringLiteral("a/001.jpg")), Path(QStringLiteral("a/002.jpg")));
    } else {
        history.AddTransfer(Paste(shell, {Path(QStringLiteral("a/001.jpg"))},
                                  Path(QStringLiteral("b")), TransferMode::Move));
    }
    FakeJobControl control;
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    QVERIFY(Exists(Path(QStringLiteral("a/001.jpg"))));  // where undoing left it
    QCOMPARE(UndoHistory::CheckRedo(*history.GetLastRedo()), QString());
    QVERIFY(QFile::remove(Path(QStringLiteral("a/001.jpg"))));
    CreateFile(Path(QStringLiteral("a/001.jpg")), 5000);
    const QString why = UndoHistory::CheckRedo(history.TakeLastRedo());
    QVERIFY2(why.contains(QStringLiteral("changed")), qPrintable(why));
}

void TestUndoHistory::checkRedo_folderChangedInsideAfterTheUndo_canBeDone()
{
    // A folder's time of change follows what it holds: only whether it is
    // there (docs/milestones/M31-bug-fixes.md).
    QVERIFY(QDir().mkpath(Path(QStringLiteral("a/第1卷"))));
    CreateFile(Path(QStringLiteral("a/第1卷/001.jpg")));
    FakeShell shell;
    shell.trash_folder = Path(QStringLiteral("trash"));
    FileOperations operations(shell);
    UndoHistory history(shell);
    history.AddDeletion(operations.Delete({Path(QStringLiteral("a/第1卷"))}, true));
    FakeJobControl control;
    history.AddRedo(history.Undo(history.TakeLast(), control).redo);
    CreateFile(Path(QStringLiteral("a/第1卷/002.jpg")));
    QCOMPARE(UndoHistory::CheckRedo(*history.GetLastRedo()), QString());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestUndoHistory)
#include "test_UndoHistory.moc"
