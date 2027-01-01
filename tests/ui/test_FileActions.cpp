#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDeadlineTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMessageBox>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>
#include <QTimer>

#include <atomic>
#include <functional>
#include <memory>
#include <new>
#include <optional>
#include <thread>
#include <utility>

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>  // ERROR_ACCESS_DENIED
#endif

#include "../archive/LibarchiveWriter.h"
#include "../archive/ZipWriter.h"
#include "../core/FakeShell.h"
#include "../image/TestImages.h"
#include "FakeClipboard.h"
#include "core/FileJob.h"
#include "core/FileTransfer.h"
#include "core/KeyboardShortcutManager.h"
#include "core/Settings.h"
#include "image/ImageLoader.h"
#include "ui/FileActions.h"
#include "ui/ThumbnailModel.h"
#include "ui/ThumbnailPanel.h"
#include "utils/TaskScheduler.h"
#include "vfs/ArchiveBackend.h"
#include "vfs/ContentNavigator.h"
#include "vfs/FileSystemBackend.h"
#include "vfs/SubfolderSearch.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

// Answers the questions as told and keeps what goes on the clipboard.
class FakeUi : public IFileActionsUi {
public:
    bool ConfirmDelete(const QList<VfsNode>& items, bool for_good, bool* dont_ask_again) override
    {
        confirmations.append({static_cast<int>(items.size()), for_good});
        *dont_ask_again = tick_dont_ask_again;
        if (on_confirm) {
            on_confirm();  // while asked
        }
        return answer;
    }
    void ShowDeleteFailures(const QList<FileOperationFailure>& failures, bool /*for_good*/) override
    {
        shown_failures = failures;
    }
    bool ConfirmOpenMany(int count) override
    {
        open_many_asked = count;
        return answer;
    }
    void SetClipboardImage(const QImage& image) override { clipboard = image; }
    void ShowRenameFailure(const QString& name, const QString& reason) override
    {
        rename_failures.append({name, reason});
    }
    std::optional<ConflictChoice> AskConflict(const TransferItem& item, int others,
                                              bool* for_all) override
    {
        conflicts.append({QFileInfo(item.target).fileName(), others});
        *for_all = answer_for_all;
        if (conflict_answers.isEmpty()) {
            return std::nullopt;  // cancel
        }
        return conflict_answers.takeFirst();
    }
    void ShowProgress(FileJob& job, const QString& title, const QString& doing) override
    {
        progress_titles << title;
        progress_doing << doing;
        // As the dialog: gone when the job finishes.
        progress_shown = true;
        QObject::connect(&job, &FileJob::Finished, [this] { progress_shown = false; });
        if (on_progress) {
            on_progress(job);
        }
    }
    void ShowCannotPaste(const QString& reason) override { cannot_paste << reason; }
    std::optional<ConflictChoice> AskMoveConflict(const TransferItem& item, int others,
                                                  bool* for_all) override
    {
        move_conflicts.append({QFileInfo(item.target).fileName(), others});
        *for_all = answer_for_all;
        if (conflict_answers.isEmpty()) {
            return std::nullopt;  // cancel
        }
        return conflict_answers.takeFirst();
    }
    void ShowCannotMove(const QString& reason) override { cannot_move << reason; }
    void ShowCannotUndo(const QString& reason) override { cannot_undo << reason; }
    bool ShowUndoFailures(const QList<FileOperationFailure>& failures, bool nothing_undone) override
    {
        undo_failures = failures;
        offered_to_take_off << nothing_undone;
        return nothing_undone && take_off;
    }
    void ShowCannotRedo(const QString& reason) override { cannot_redo << reason; }
    bool ShowRedoFailures(const QList<FileOperationFailure>& failures, bool nothing_redone) override
    {
        redo_failures = failures;
        offered_to_take_off << nothing_redone;
        return nothing_redone && take_off;
    }
    void ShowPasteFailures(const QList<FileOperationFailure>& failures, bool move) override
    {
        paste_failures = failures;
        paste_failures_moved = move;
        progress_shown_with_failures = progress_shown;
    }

    bool answer = true;
    std::function<void()> on_confirm;
    bool tick_dont_ask_again = false;
    QList<std::pair<int, bool>> confirmations;  // item count, for good
    QList<FileOperationFailure> shown_failures;
    int open_many_asked = 0;
    QImage clipboard;
    QList<std::pair<QString, QString>> rename_failures;  // name, reason
    QList<ConflictChoice> conflict_answers;              // in turn; when none is left, cancel
    bool answer_for_all = false;
    QList<std::pair<QString, int>> conflicts;  // name, how many after it
    QStringList progress_titles;
    bool progress_shown = false;
    bool progress_shown_with_failures = false;
    QStringList progress_doing;  // with %1 for the item
    std::function<void(FileJob&)> on_progress;
    QStringList cannot_paste;
    QList<std::pair<QString, int>> move_conflicts;  // AskMoveConflict()'s, as conflicts
    QStringList cannot_move;
    QList<FileOperationFailure> paste_failures;
    bool paste_failures_moved = false;
    QStringList cannot_undo;
    QList<FileOperationFailure> undo_failures;
    QStringList cannot_redo;
    QList<FileOperationFailure> redo_failures;
    // ShowUndoFailures(), ShowRedoFailures(): whether each offered to take
    // the entry off its list, and whether the user does when offered.
    QList<bool> offered_to_take_off;
    bool take_off = false;
};

void WriteFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    QVERIFY2(file.open(QIODevice::WriteOnly), qPrintable(path));
    file.write(data);
}

QByteArray Content(const QString& path)
{
    QFile file(path);
    return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
}

// The file system, whose reads throw std::bad_alloc while throw_on_read, as
// running out of memory does (M22-R1).
class ThrowingFileSystemBackend : public FileSystemBackend {
public:
    VfsData Read(const VfsPath& path, qint64 max_size) override
    {
        if (throw_on_read) {
            throw std::bad_alloc();
        }
        return FileSystemBackend::Read(path, max_size);
    }

    std::atomic<bool> throw_on_read = false;
};

}  // namespace

class TestFileActions : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();
    void actions_enabled_followTheSelection();
    void previewMode_actions_workOnThePageShown();
    void previewMode_delete_deletesThePageShown();
    void previewMode_copyImage_copiesThePageShown();
    void previewMode_copyImageOfAnAnimation_copiesTheFrameShown();
    void previewMode_copyImageAfterAnAnimation_copiesTheNextPageWhole();
    void previewMode_undo_notWhatChangesThePagesAHintInstead();
    void previewMode_undo_whatChangesNoPageUndone();
    void dialogUi_namesLikeHtml_shownAsWritten();
    void previewMode_undoFolderDeletion_showsNoPage();
    void delete_confirmed_movesToTrashAndSelectsTheNextItem();
    void delete_folderOfAnArchiveJustRead_deletesIt();
    void delete_runsInTheBackground_andTheFileActionsWait();
    void delete_cancelled_deletesNothing();
    void delete_dontAskAgain_turnsTheConfirmationOff();
    void delete_forGood_alwaysAsksAndHasNoDontAskAgain();
    void delete_lastItem_selectsThePreviousOne();
    void delete_whileSearching_selectsTheNextItemFoundAndKeepsTheSearch();
    void delete_someFail_showsTheFailuresAndKeepsThem();
    void deleteText_followsTheTrashSetting();
    void copyImage_currentImage_putsTheDecodedImageOnTheClipboard();
    void copyImage_brokenImage_saysWhyInTheStatusBar();
    void copyImage_readThrows_saysWhyInTheStatusBar();
    void copyImage_currentNotSelected_isDisabled();
    void copyImage_copying_isToldAsGoingOn();
    void copyImage_text_isCopyToClipboard();
    void inArchive_actions_onlyShowAndCopyImage();
    void inArchive_selectionChanged_doesNotLookAtTheArchiveAgain();
    void inArchive_operations_leaveTheArchiveAlone();
    void inArchive_copyImage_putsTheDecodedImageOnTheClipboard();
    void previewMode_pageInArchive_cannotBeDeleted();
    void archive_inItsFolder_isAFileLikeAnother();
    void openExternally_moreThanTen_asksFirst();
    void openExternally_programs_startsTheFirst();
    void openWithMenu_listsTheProgramsThenTheSystems();
    void openWithMenu_programOrTheSystems_opensWithIt();
    void openWithMenu_enabled_asOpenWithExternalProgram();
#ifdef Q_OS_WIN
    void openExternally_batchFile_saysWhyAndStartsNothing();
#endif
    void openExternally_programCannotStart_saysItIsTheProgram();
    void showInFileManager_givesTheFolderAndTheSelectedItems();
    void showInFileManager_resultsInSubfolders_theCurrentItemsFolder();
    void rename_enabled_onlyForOneSelectedItem();
    void rename_confirmed_renamesTheFileAndSelectsIt();
    void rename_nameTaken_saysWhyAndKeepsTheName();
    void rename_folderOfAnArchiveJustRead_renamesIt();
#ifdef Q_OS_WIN
    void rename_folderWhileAnArchiveInItIsOpened_renamesIt();
#endif
    void delete_folderWithAnArchive_holdsItOffUntilDone();
    void failuresText_accessDenied_saysWhyOnWindows();
#ifdef Q_OS_WIN
    void rename_folderWithAFileOpen_saysWhyAccessIsDenied();
#endif
    void rename_whileAnotherRuns_isRefused();
    void newFolder_inAFolder_makesItSelectsItAndEditsItsName();
    void newFolder_nameTaken_takesTheNextNumber();
    void newFolder_enabled_onlyInAFolderOfTheFileSystem();
    void newFolder_cannotBeMade_saysWhy();
    void newFolder_leftBeforeListed_editsNoName();
    void undo_newFolder_movesItToTheTrash();
    void cutCopyPaste_enabled_followTheSelectionAndTheClipboard();
    void copy_putsTheSelectedFilesOnTheClipboard();
    void cut_putsThemOnTheClipboardCutAndFaint();
    void paste_copied_copiesThemHereAndSelectsThem();
    void pasteAndNewFolder_resultsOfASearchOfTheSubfolders_disabled();
    void paste_cut_movesThemHereAndEmptiesTheClipboard();
    void paste_cut_theFoldersChangedTold();
    void paste_copiedIntoTheirOwnFolder_namesTheCopies();
    void paste_folderIntoItself_saysWhyAndPastesNothing();
    void paste_rootOfADrive_saysWhyAndPastesNothing();
    void paste_nameTaken_asksAndFollowsTheAnswers();
    void paste_nameTakenAnsweredForAll_asksOnce();
    void paste_questionCanceled_pastesNothing();
    void paste_whileItRuns_theFileActionsWait();
    void paste_someFail_showsTheFailures();
    void undo_nothingDone_isDisabled();
    void undo_rename_givesTheOldNameBackAndSelectsIt();
    void deleteItem_confirmed_deletedAndTold();
    void deleteItem_notConfirmed_nothingDone();
    void rename_pathMoved_listedAgainOnlyWhenInTheFolderShown();
    void undo_rename_pathMovedBack();
    void newFolderIn_givenFolder_madeThereAndUndone();
    void undo_delete_restoresThemFromTheTrash();
    void undo_deleteForGood_isNotPossible();
    void undo_copy_movesTheCopiesToTheTrash();
    void undo_move_movesThemBack();
    void undo_theFoldersChangedTold();
    void undo_oneAfterAnother_namesEachInTheMenu();
    void undo_itemGone_saysWhyAndDropsIt();
    void undo_someFail_canBeTriedAgain();
    void undo_changesTheLocation_notUndoneAHintKeptForLater();
    void undo_done_toldWhatWasUndone();
    void redo_undone_doneAgainNamedInTheMenuAndUndoneAgain();
    void redo_eachKind_toldWhatWasDoneAgain();
    void redo_newOperation_nothingToRedo();
    void redo_itemGone_saysWhyAndDropsIt();
    void redo_changesTheLocation_notDoneAHintKeptForLater();
    void redo_previewMode_notWhatChangesThePages();
    void paste_cutAndClipboardChangedMeanwhile_keepsTheNewContent();
    void busyChanged_pasteRuns_toldWhenItStartsAndEnds();
    void busyChanged_someFail_endedBeforeTheFailuresAreShown();
    void moveInto_aFolderShown_movesThemThereAndSelectsIt();
    void moveInto_aFolderNotShown_theItemAfterSelectedTheFoldersTold();
    void moveInto_nameTaken_asksAsMovingAndFollowsTheAnswer();
    void moveInto_undo_movesThemBack();
    void moveInto_fromElsewhere_theFolderShownListedOnlyWhenItChanged();
    void redo_delete_selectsTheItemAfterIt();
    void redo_moveIntoAFolderShown_selectsThatFolder();
    void undo_paste_selectsTheItemAfterTheCopies();
    void deleteItem_elsewhere_theFolderShownNotListedAgain();
    void delete_folderAndAnItemInItSelected_theItemLeftOut();
    void undo_nothingUndone_takenOffWhenAskedTheOneBeforeNext();
    void undo_nothingUndoneKept_triedAgain();
    void undo_partlyUndone_notOffered();
    void redo_nothingRedone_takenOffWhenAsked();
    void moveInto_previewMode_theTreesItemsMoved();
    void moveIntoOrDelete_theLocationOrAFolderHoldingIt_notDoneButTold();
    void moveInto_itemsInAnArchive_movesNothing();
    void moveInto_whileAnotherRuns_movesNothing();
    void moveInto_itemsCutBefore_theClipboardIsEmptied();

private:
    QString Data(const QString& name) const { return data_->filePath(name); }
    // Where the files to paste come from.
    QString Other(const QString& name) const { return other_->filePath(name); }
    // The fake trash (FakeShell::trash_folder), for the undo.
    QString Trash() const { return trash_->filePath(QStringLiteral("trash")); }
    QAction* Action(const char* name) const
    {
        return window_->findChild<QAction*>(QLatin1String(name));
    }
    QListView* List() const
    {
        return panel_->findChild<QListView*>(QStringLiteral("thumbnailList"));
    }
    void NavigateAndWait();
    void NavigateAndWait(const VfsPath& location);
    QString WriteArchive();
    // Selects these rows only; the first becomes the current item.
    void Select(const QList<int>& rows);
    // Deletes the selection and waits for the folder to be listed again.
    void DeleteAndWait();
    // Another program put files on the clipboard (the system tells of it).
    void PutOnClipboard(const QStringList& paths, bool cut)
    {
        clipboard_.files = {paths, cut};
        clipboard_.Changed();
    }
    // Pastes and waits for the folder to be listed again.
    void PasteAndWait();
    // Moves the items called names into the folder called folder (dragged
    // there, M18.3) and waits for the folder to be listed again.
    void MoveIntoAndWait(const QStringList& names, const QString& folder);
    // Renames the item at row, as the name editor does, and waits.
    void RenameAndWait(int row, const QString& name);
    // Undoes and waits for the folder to be listed again.
    void UndoAndWait();
    void RedoAndWait();
    // The names of the selected items, sorted.
    QStringList SelectedNames() const;
    // The item of the folder shown called name: the page of the preview mode.
    VfsNode NodeNamed(const QString& name) const
    {
        for (const VfsNode& node : navigator_->GetItems()) {
            if (node.name == name) {
                return node;
            }
        }
        return {};
    }
    bool IsCut(int row) const
    {
        return List()
            ->model()
            ->data(List()->model()->index(row, 0), ThumbnailModel::CutRole)
            .toBool();
    }

    std::unique_ptr<QTemporaryDir> data_;
    std::unique_ptr<QTemporaryDir> other_;
    std::unique_ptr<QTemporaryDir> trash_;
    std::unique_ptr<QTemporaryDir> config_;
    std::unique_ptr<Settings> settings_;
    ThrowingFileSystemBackend backend_;
    ArchiveBackend archives_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ContentNavigator> navigator_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<KeyboardShortcutManager> shortcuts_;
    std::unique_ptr<QWidget> window_;
    ThumbnailPanel* panel_ = nullptr;  // in window_
    FakeShell shell_;
    FakeClipboard clipboard_;
    FakeUi ui_;
    std::unique_ptr<FileActions> actions_;
    // Declared last, destroyed first: it waits for the tasks, which post
    // their results to the actions.
    std::unique_ptr<TaskScheduler> scheduler_;
};

void TestFileActions::rename_enabled_onlyForOneSelectedItem()
{
    QAction* rename = Action("action_global_rename");
    QVERIFY(rename != nullptr);
    NavigateAndWait();
    Select({2});
    QVERIFY(rename->isEnabled());
    Select({1, 2});
    QVERIFY(!rename->isEnabled());  // one at a time
    Select({});
    QVERIFY(!rename->isEnabled());
}

void TestFileActions::rename_confirmed_renamesTheFileAndSelectsIt()
{
    NavigateAndWait();
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    Select({2});  // 02.png
    Action("action_global_rename")->trigger();
    QLineEdit* editor = panel_->findChild<QLineEdit*>(QStringLiteral("nameEdit"));
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("cover"));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QTest::keyClick(editor, Qt::Key_Return);
    QVERIFY(ready.wait());
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("cover.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("cover.png"));
    QVERIFY(ui_.rename_failures.isEmpty());
}

void TestFileActions::rename_folderOfAnArchiveJustRead_renamesIt()
{
    // A cover read from an archive in a folder keeps it open a while, and
    // Windows does not rename a folder with a file in it open: it lets go
    // first (docs/milestones/M24-core-fixes.md).
    WriteFile(Data(QStringLiteral("Vol 1/a.zip")),
              test::WriteZip({test::ZipEntry{.name = "1.png", .data = "1"}}));
    NavigateAndWait();
    QVERIFY(!archives_.List(VfsPath{Data(QStringLiteral("Vol 1/a.zip")), QString()}).error);
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    Select({0});  // Vol 1
    Action("action_global_rename")->trigger();
    QLineEdit* editor = panel_->findChild<QLineEdit*>(QStringLiteral("nameEdit"));
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("Vol 2"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_VERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 2/a.zip"))) ||
                !ui_.rename_failures.isEmpty());
    QVERIFY2(ui_.rename_failures.isEmpty(), qPrintable(ui_.rename_failures.value(0).second));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
}

void TestFileActions::rename_nameTaken_saysWhyAndKeepsTheName()
{
    NavigateAndWait();
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    Select({2});  // 02.png
    Action("action_global_rename")->trigger();
    QLineEdit* editor = panel_->findChild<QLineEdit*>(QStringLiteral("nameEdit"));
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QTest::keyClicks(editor, QStringLiteral("03"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(ui_.rename_failures.size(), 1);
    QCOMPARE(ui_.rename_failures[0].first, QStringLiteral("02.png"));
    QVERIFY(ui_.rename_failures[0].second.contains(QLatin1String("03.png")));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
}

void TestFileActions::newFolder_inAFolder_makesItSelectsItAndEditsItsName()
{
    // docs/milestones/M10-progress-diagnostics.md, 新增資料夾 (M10-03): as
    // the file managers do.
    NavigateAndWait();
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);

    Action("action_global_new_folder")->trigger();

    QVERIFY(ready.wait());
    QVERIFY(QFileInfo(Data(QStringLiteral("New folder"))).isDir());
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("New folder")});
    QLineEdit* editor = panel_->findChild<QLineEdit*>(QStringLiteral("nameEdit"));
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    QCOMPARE(editor->text(), QStringLiteral("New folder"));
    QTest::keyClicks(editor, QStringLiteral("Vol 2"));  // keyClicks() types ASCII only
    QTest::keyClick(editor, Qt::Key_Return);
    QVERIFY(ready.wait());
    QVERIFY(QFileInfo(Data(QStringLiteral("Vol 2"))).isDir());
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("New folder"))));
    QVERIFY(ui_.rename_failures.isEmpty());
}

void TestFileActions::newFolder_nameTaken_takesTheNextNumber()
{
    QVERIFY(QDir().mkpath(Data(QStringLiteral("New folder"))));
    NavigateAndWait();
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);

    actions_->NewFolder();

    QVERIFY(ready.wait());
    QVERIFY(QFileInfo(Data(QStringLiteral("New folder (2)"))).isDir());
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("New folder (2)")});
}

void TestFileActions::newFolder_enabled_onlyInAFolderOfTheFileSystem()
{
    QAction* new_folder = Action("action_global_new_folder");
    QVERIFY(new_folder != nullptr);
    QVERIFY(!new_folder->isEnabled());  // nothing shown yet
    NavigateAndWait();
    QVERIFY(new_folder->isEnabled());
    Select({});
    QVERIFY(new_folder->isEnabled());  // whatever is selected

    // Not in an archive (M6-R2), nor in the preview mode.
    NavigateAndWait(VfsPath{WriteArchive(), QString()});
    QVERIFY(!new_folder->isEnabled());
    actions_->NewFolder();
    NavigateAndWait();
    actions_->SetPreviewMode(true);
    QVERIFY(!new_folder->isEnabled());
    actions_->SetPreviewMode(false);
    QVERIFY(new_folder->isEnabled());
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("New folder"))));
}

void TestFileActions::newFolder_cannotBeMade_saysWhy()
{
    // The folder shown was deleted in Explorer.
    QVERIFY(QDir().mkpath(Data(QStringLiteral("gone"))));
    NavigateAndWait(VfsPath{Data(QStringLiteral("gone")), QString()});
    QVERIFY(QDir(Data(QStringLiteral("gone"))).removeRecursively());
    QSignalSpy messages(actions_.get(), &FileActions::StatusMessage);
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Cannot create a folder")));

    actions_->NewFolder();

    QCOMPARE(messages.count(), 1);
    QVERIFY2(
        messages.first().first().toString().startsWith(QLatin1String("Cannot create a folder: ")),
        qPrintable(messages.first().first().toString()));
    QVERIFY(!Action("action_global_undo")->isEnabled());
}

void TestFileActions::newFolder_leftBeforeListed_editsNoName()
{
    // M23 (the full review): up a level before the new folder was listed (a
    // slow location): the name of the item selected there, the folder just
    // left, was edited.
    QVERIFY(QDir().mkpath(Data(QStringLiteral("sub"))));
    NavigateAndWait(VfsPath{Data(QStringLiteral("sub")), QString()});
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    actions_->NewFolder();
    QVERIFY(navigator_->GoUp());
    QVERIFY(ready.wait());
    QCOMPARE(navigator_->GetLocation().host, data_->path());
    QVERIFY(QFileInfo(Data(QStringLiteral("sub/New folder"))).isDir());
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("sub")});
    QVERIFY(panel_->findChild<QLineEdit*>(QStringLiteral("nameEdit")) == nullptr);
}

void TestFileActions::rename_whileAnotherRuns_isRefused()
{
    // One file operation at a time: a name confirmed in an editor opened
    // before a deletion started waits for nothing, and is refused.
    NavigateAndWait();
    Select({2});
    const VfsNode node = *panel_->GetCurrentNode();  // 02.png
    QSemaphore go;
    shell_.on_trash = [&go] {
        go.tryAcquire(1, 10000);
    };  // the deletion takes a while
    Select({1});
    actions_->DeleteSelected();
    QVERIFY(actions_->IsBusy());
    emit panel_->RenameRequested(node, QStringLiteral("cover.png"));
    QTRY_COMPARE(ui_.rename_failures.size(), 1);
    QCOMPARE(ui_.rename_failures[0].first, QStringLiteral("02.png"));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("cover.png"))));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    go.release();
    QVERIFY(ready.wait());
}

void TestFileActions::copyImage_text_isCopyToClipboard()
{
    // Not "Copy", which copies the files (M6-06, M6.5); its own access key,
    // as both are in the same menus.
    QCOMPARE(Action("action_global_copy_image")->text(), QStringLiteral("Cop&y Image"));
}

void TestFileActions::cutCopyPaste_enabled_followTheSelectionAndTheClipboard()
{
    QAction* cut = Action("action_global_cut");
    QAction* copy = Action("action_global_copy");
    QAction* paste = Action("action_global_paste");
    QVERIFY(cut && copy && paste);
    QVERIFY(!paste->isEnabled());  // no folder yet
    NavigateAndWait();
    Select({1});
    QVERIFY(cut->isEnabled() && copy->isEnabled());
    QVERIFY(!paste->isEnabled());  // no files on the clipboard
    // Another program copied files.
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    QVERIFY(paste->isEnabled());
    Select({});
    QVERIFY(!cut->isEnabled() && !copy->isEnabled());
    QVERIFY(paste->isEnabled());  // into the folder
    // Now an image, or text.
    clipboard_.files = {};
    clipboard_.Changed();
    QVERIFY(!paste->isEnabled());
}

void TestFileActions::copy_putsTheSelectedFilesOnTheClipboard()
{
    NavigateAndWait();
    Select({1, 2});  // 01.png, 02.png
    Action("action_global_copy")->trigger();
    QCOMPARE(clipboard_.files.paths,
             (QStringList{Data(QStringLiteral("01.png")), Data(QStringLiteral("02.png"))}));
    QVERIFY(!clipboard_.files.cut);
    QVERIFY(!IsCut(1));
}

void TestFileActions::cut_putsThemOnTheClipboardCutAndFaint()
{
    NavigateAndWait();
    Select({1, 2});
    Action("action_global_cut")->trigger();
    QCOMPARE(clipboard_.files.paths,
             (QStringList{Data(QStringLiteral("01.png")), Data(QStringLiteral("02.png"))}));
    QVERIFY(clipboard_.files.cut);
    QVERIFY(IsCut(1) && IsCut(2));
    QVERIFY(!IsCut(3));
    // Something else on the clipboard: they are not to be moved any more.
    clipboard_.files = {};
    clipboard_.Changed();
    QVERIFY(!IsCut(1));
}

void TestFileActions::paste_copied_copiesThemHereAndSelectsThem()
{
    PutOnClipboard({Other(QStringLiteral("a.png")), Other(QStringLiteral("第1卷"))}, false);
    NavigateAndWait();
    PasteAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("a.png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("第1卷/001.png"))));
    QVERIFY(QFileInfo::exists(Other(QStringLiteral("a.png"))));  // copied, not moved
    QCOMPARE(SelectedNames(), (QStringList{QStringLiteral("a.png"), QStringLiteral("第1卷")}));
    QCOMPARE(ui_.progress_titles, QStringList{QStringLiteral("Copying")});
    // Copied items can be pasted again.
    QVERIFY(!clipboard_.files.paths.isEmpty());
    QVERIFY(Action("action_global_paste")->isEnabled());
}

// docs/milestones/M29-search-covers-sort.md, 設計重點 2.9: which of their
// folders is not known.
void TestFileActions::pasteAndNewFolder_resultsOfASearchOfTheSubfolders_disabled()
{
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    NavigateAndWait();
    QVERIFY(Action("action_global_paste")->isEnabled());
    QVERIFY(Action("action_global_new_folder")->isEnabled());
    SubfolderSearch search(*vfs_);
    panel_->SetSubfolderSearch(&search);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("png"));
    QVERIFY(finished.wait());
    QVERIFY(panel_->IsShowingSubfolderResults());
    QVERIFY(!Action("action_global_paste")->isEnabled());
    QVERIFY(!Action("action_global_new_folder")->isEnabled());
    // No text: the folder's items, there.
    panel_->SetFilterText(QString());
    QVERIFY(Action("action_global_paste")->isEnabled());
    QVERIFY(Action("action_global_new_folder")->isEnabled());
    panel_->CloseSearch();  // before the search goes
}

void TestFileActions::paste_cut_movesThemHereAndEmptiesTheClipboard()
{
    PutOnClipboard({Other(QStringLiteral("a.png"))}, true);
    NavigateAndWait();
    PasteAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("a.png"))));
    QVERIFY(!QFileInfo::exists(Other(QStringLiteral("a.png"))));
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("a.png")});
    QCOMPARE(ui_.progress_titles, QStringList{QStringLiteral("Moving")});
    // As in Explorer: what was cut cannot be pasted a second time.
    QVERIFY(clipboard_.files.paths.isEmpty());
    QVERIFY(!Action("action_global_paste")->isEnabled());
}

void TestFileActions::paste_copiedIntoTheirOwnFolder_namesTheCopies()
{
    NavigateAndWait();
    Select({1});  // 01.png
    Action("action_global_copy")->trigger();
    PasteAndWait();
    QCOMPARE(Content(Data(QStringLiteral("01 - Copy.png"))),
             Content(Data(QStringLiteral("01.png"))));
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("01 - Copy.png")});
}

void TestFileActions::paste_folderIntoItself_saysWhyAndPastesNothing()
{
    PutOnClipboard({Data(QStringLiteral("Vol 1"))}, false);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{Data(QStringLiteral("Vol 1")), QString()});
    QVERIFY(ready.wait());
    actions_->Paste();
    QCOMPARE(ui_.cannot_paste.size(), 1);
    QVERIFY(ui_.cannot_paste[0].contains(QLatin1String("Vol 1")));
    QVERIFY(ui_.progress_titles.isEmpty());
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1/Vol 1"))));
}

void TestFileActions::paste_rootOfADrive_saysWhyAndPastesNothing()
{
    // M22: Explorer's copy of a drive (D:\): no name to paste it as. Of a
    // drive holding the folder too: that it is a drive, not "into itself".
    const QString root = QDir::rootPath();
    PutOnClipboard({root}, false);
    NavigateAndWait();
    actions_->Paste();
    QCOMPARE(ui_.cannot_paste.size(), 1);
    QVERIFY2(ui_.cannot_paste[0].contains(QDir::toNativeSeparators(root)),
             qPrintable(ui_.cannot_paste[0]));
    QVERIFY(ui_.progress_titles.isEmpty());
}

void TestFileActions::paste_nameTaken_asksAndFollowsTheAnswers()
{
    for (const char* name : {"01.png", "02.png", "03.png"}) {
        WriteFile(Other(QLatin1String(name)), "pasted");
    }
    const QByteArray original = Content(Data(QStringLiteral("02.png")));
    PutOnClipboard({Other(QStringLiteral("01.png")), Other(QStringLiteral("02.png")),
                    Other(QStringLiteral("03.png"))},
                   false);
    ui_.conflict_answers = {ConflictChoice::Replace, ConflictChoice::Skip,
                            ConflictChoice::KeepBoth};
    NavigateAndWait();
    PasteAndWait();
    const QList<std::pair<QString, int>> asked{{QStringLiteral("01.png"), 2},
                                               {QStringLiteral("02.png"), 1},
                                               {QStringLiteral("03.png"), 0}};
    QCOMPARE(ui_.conflicts, asked);
    // Replaced: the one there went to the trash first.
    QCOMPARE(Content(Data(QStringLiteral("01.png"))), QByteArray("pasted"));
    QCOMPARE(shell_.trashed, QStringList{Data(QStringLiteral("01.png"))});
    QCOMPARE(Content(Data(QStringLiteral("02.png"))), original);  // skipped
    QCOMPARE(Content(Data(QStringLiteral("03 (2).png"))), QByteArray("pasted"));
    QCOMPARE(SelectedNames(),
             (QStringList{QStringLiteral("01.png"), QStringLiteral("03 (2).png")}));
}

void TestFileActions::paste_nameTakenAnsweredForAll_asksOnce()
{
    for (const char* name : {"01.png", "02.png", "03.png"}) {
        WriteFile(Other(QLatin1String(name)), "pasted");
    }
    PutOnClipboard({Other(QStringLiteral("01.png")), Other(QStringLiteral("02.png")),
                    Other(QStringLiteral("03.png"))},
                   false);
    ui_.conflict_answers = {ConflictChoice::KeepBoth};
    ui_.answer_for_all = true;
    NavigateAndWait();
    PasteAndWait();
    QCOMPARE(ui_.conflicts.size(), 1);
    for (const char* name : {"01 (2).png", "02 (2).png", "03 (2).png"}) {
        QCOMPARE(Content(Data(QLatin1String(name))), QByteArray("pasted"));
    }
}

void TestFileActions::paste_questionCanceled_pastesNothing()
{
    WriteFile(Other(QStringLiteral("01.png")), "pasted");
    PutOnClipboard({Other(QStringLiteral("a.png")), Other(QStringLiteral("01.png"))}, false);
    NavigateAndWait();
    actions_->Paste();  // no answer: canceled
    QCOMPARE(ui_.conflicts.size(), 1);
    QVERIFY(ui_.progress_titles.isEmpty());
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("a.png"))));
    QVERIFY(Content(Data(QStringLiteral("01.png"))) != QByteArray("pasted"));
}

void TestFileActions::paste_whileItRuns_theFileActionsWait()
{
    // One file operation at a time (docs/milestones/M6.5-file-management.md).
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    NavigateAndWait();
    Select({1});
    QList<bool> enabled_while_running;
    ui_.on_progress = [this, &enabled_while_running](FileJob& /*job*/) {
        for (const char* name : {"action_global_cut", "action_global_copy", "action_global_paste",
                                 "action_global_move_to_trash", "action_global_rename"}) {
            enabled_while_running << Action(name)->isEnabled();
        }
    };
    PasteAndWait();
    QCOMPARE(enabled_while_running, (QList<bool>{false, false, false, false, false}));
    QVERIFY(Action("action_global_paste")->isEnabled());  // done
    QVERIFY(Action("action_global_move_to_trash")->isEnabled());
}

void TestFileActions::undo_nothingDone_isDisabled()
{
    QAction* undo = Action("action_global_undo");
    QVERIFY(undo != nullptr);
    NavigateAndWait();
    QVERIFY(!undo->isEnabled());
    QCOMPARE(undo->text(), QStringLiteral("&Undo"));
}

void TestFileActions::undo_rename_givesTheOldNameBackAndSelectsIt()
{
    NavigateAndWait();
    RenameAndWait(2, QStringLiteral("cover.png"));  // 02.png
    QAction* undo = Action("action_global_undo");
    QVERIFY(undo->isEnabled());
    QCOMPARE(undo->text(), QStringLiteral("&Undo Rename"));
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("cover.png"))));
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("02.png")});
    QVERIFY(!undo->isEnabled());  // once only: no redo
}

void TestFileActions::undo_delete_restoresThemFromTheTrash()
{
    shell_.trash_folder = Trash();
    NavigateAndWait();
    Select({1, 2});
    DeleteAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QCOMPARE(Action("action_global_undo")->text(), QStringLiteral("&Undo Delete"));
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QCOMPARE(shell_.restored.size(), 2);
    QCOMPARE(SelectedNames(), (QStringList{QStringLiteral("01.png"), QStringLiteral("02.png")}));
}

void TestFileActions::undo_deleteForGood_isNotPossible()
{
    // The confirmation said so (docs/milestones/M6.5-file-management.md).
    settings_->SetUseTrash(false);
    NavigateAndWait();
    Select({1});
    DeleteAndWait();
    QVERIFY(!Action("action_global_undo")->isEnabled());
}

void TestFileActions::undo_copy_movesTheCopiesToTheTrash()
{
    shell_.trash_folder = Trash();
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    NavigateAndWait();
    PasteAndWait();
    QCOMPARE(Action("action_global_undo")->text(), QStringLiteral("&Undo Copy"));
    UndoAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("a.png"))));
    QCOMPARE(shell_.trashed, QStringList{Data(QStringLiteral("a.png"))});
    QVERIFY(QFileInfo::exists(Other(QStringLiteral("a.png"))));
}

void TestFileActions::paste_cut_theFoldersChangedTold()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 5.5: the folder pasted
    // into and, moved, the one they were in (the folder tree lists them
    // again).
    PutOnClipboard({Other(QStringLiteral("第1卷"))}, true);
    NavigateAndWait();
    QSignalSpy changed(actions_.get(), &FileActions::FoldersChanged);
    PasteAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("第1卷/001.png"))));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).toStringList(), (QStringList{data_->path(), other_->path()}));
}

void TestFileActions::undo_theFoldersChangedTold()
{
    // 設計重點 5.5: undone, the folders the items are in now and were in
    // (the folder tree lists them again).
    shell_.trash_folder = Trash();
    NavigateAndWait();
    MoveIntoAndWait({QStringLiteral("03.png")}, QStringLiteral("Vol 1"));
    QSignalSpy changed(actions_.get(), &FileActions::FoldersChanged);
    UndoAndWait();
    QCOMPARE(changed.count(), 1);
    QStringList folders = changed.at(0).at(0).toStringList();
    folders.sort();
    QStringList expected{data_->path(), Data(QStringLiteral("Vol 1"))};
    expected.sort();
    QCOMPARE(folders, expected);
    // Put back from the trash: the folder it was in.
    Select({1});  // 01.png
    DeleteAndWait();
    changed.clear();
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).toStringList(), QStringList{data_->path()});
}

void TestFileActions::undo_newFolder_movesItToTheTrash()
{
    // To the trash, as a copy undone: it may hold something by now.
    NavigateAndWait();
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    actions_->NewFolder();
    QVERIFY(ready.wait());
    QCOMPARE(Action("action_global_undo")->text(), QStringLiteral("&Undo New Folder"));

    UndoAndWait();

    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("New folder"))));
    QCOMPARE(shell_.trashed, QStringList{Data(QStringLiteral("New folder"))});
    QVERIFY(!Action("action_global_undo")->isEnabled());
}

void TestFileActions::undo_move_movesThemBack()
{
    PutOnClipboard({Other(QStringLiteral("a.png"))}, true);
    NavigateAndWait();
    PasteAndWait();
    QCOMPARE(Action("action_global_undo")->text(), QStringLiteral("&Undo Move"));
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Other(QStringLiteral("a.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("a.png"))));
}

void TestFileActions::undo_oneAfterAnother_namesEachInTheMenu()
{
    // As in the acceptance list: rename, delete, copy, move; then undo all.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    RenameAndWait(2, QStringLiteral("cover.png"));  // 02.png
    Select({1});                                    // 01.png
    DeleteAndWait();
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    PasteAndWait();
    PutOnClipboard({Other(QStringLiteral("第1卷"))}, true);
    PasteAndWait();
    QAction* undo = Action("action_global_undo");
    QStringList texts;
    for (int i = 0; i < 10 && undo->isEnabled(); ++i) {
        texts << undo->text();
        UndoAndWait();
    }
    QCOMPARE(texts, (QStringList{QStringLiteral("&Undo Move"), QStringLiteral("&Undo Copy"),
                                 QStringLiteral("&Undo Delete"), QStringLiteral("&Undo Rename")}));
    // As it was.
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("cover.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("a.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("第1卷"))));
    QVERIFY(QFileInfo::exists(Other(QStringLiteral("第1卷/001.png"))));
}

void TestFileActions::undo_itemGone_saysWhyAndDropsIt()
{
    // Renamed, then deleted in Explorer: nothing else changes.
    NavigateAndWait();
    RenameAndWait(2, QStringLiteral("cover.png"));  // 02.png
    QVERIFY(QFile::remove(Data(QStringLiteral("cover.png"))));
    actions_->Undo();
    QCOMPARE(ui_.cannot_undo.size(), 1);
    QVERIFY2(ui_.cannot_undo[0].contains(QLatin1String("cover.png")),
             qPrintable(ui_.cannot_undo[0]));
    QVERIFY(ui_.progress_titles.isEmpty());
    QVERIFY(!Action("action_global_undo")->isEnabled());
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("02.png"))));
}

void TestFileActions::paste_cutAndClipboardChangedMeanwhile_keepsTheNewContent()
{
    // While a long move runs, the user copies something else: that stays on
    // the clipboard.
    PutOnClipboard({Other(QStringLiteral("a.png"))}, true);
    NavigateAndWait();
    ui_.on_progress = [this](FileJob& /*job*/) {
        PutOnClipboard({Other(QStringLiteral("第1卷"))}, false);
    };
    PasteAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("a.png"))));
    QCOMPARE(clipboard_.files.paths, QStringList{Other(QStringLiteral("第1卷"))});
    QVERIFY(!clipboard_.files.cut);
}

void TestFileActions::undo_someFail_canBeTriedAgain()
{
    // A file held open cannot go back yet; once it can, Ctrl+Z again.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    Select({1, 2});
    DeleteAndWait();
    shell_.failing.insert(Data(QStringLiteral("01.png")));
    UndoAndWait();
    QCOMPARE(ui_.undo_failures.size(), 1);
    QCOMPARE(ui_.undo_failures[0].path, Data(QStringLiteral("01.png")));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QAction* undo = Action("action_global_undo");
    QVERIFY(undo->isEnabled());
    QCOMPARE(undo->text(), QStringLiteral("&Undo Delete"));
    shell_.failing.clear();
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QVERIFY(!undo->isEnabled());
}

void TestFileActions::paste_someFail_showsTheFailures()
{
    PutOnClipboard({Other(QStringLiteral("missing.png")), Other(QStringLiteral("a.png"))}, true);
    NavigateAndWait();
    PasteAndWait();
    QCOMPARE(ui_.paste_failures.size(), 1);
    QCOMPARE(ui_.paste_failures[0].path, Other(QStringLiteral("missing.png")));
    QVERIFY(ui_.paste_failures_moved);
    // Not over the progress: it is gone first.
    QVERIFY(!ui_.progress_shown_with_failures);
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("a.png"))));
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("a.png")});
}

void TestFileActions::init()
{
    // A folder, twelve images and a broken one:
    // Vol 1, 01.png ... 12.png, broken.jpg
    data_ = std::make_unique<QTemporaryDir>();
    QVERIFY(data_->isValid());
    QVERIFY(QDir().mkpath(Data(QStringLiteral("Vol 1"))));
    const QByteArray png = ReadTestImage(QStringLiteral("png/rgb.png"));
    for (int i = 1; i <= 12; ++i) {
        QFile file(Data(QStringLiteral("%1.png").arg(i, 2, 10, QLatin1Char('0'))));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(png);
    }
    QFile broken(Data(QStringLiteral("broken.jpg")));
    QVERIFY(broken.open(QIODevice::WriteOnly));
    broken.write(ReadTestImage(QStringLiteral("broken/jpeg-corrupt.jpg")));
    broken.close();
    // What is pasted: a.png and 第1卷/001.png
    other_ = std::make_unique<QTemporaryDir>();
    QVERIFY(other_->isValid());
    QVERIFY(QDir().mkpath(Other(QStringLiteral("第1卷"))));
    WriteFile(Other(QStringLiteral("a.png")), png);
    WriteFile(Other(QStringLiteral("第1卷/001.png")), png);
    trash_ = std::make_unique<QTemporaryDir>();
    QVERIFY(trash_->isValid());

    config_ = std::make_unique<QTemporaryDir>();
    QVERIFY(config_->isValid());
    settings_ = std::make_unique<Settings>(config_->filePath(QStringLiteral("settings.json")));
    settings_->Load();

    shell_ = FakeShell();
    shell_.remove_files = true;
    ui_ = FakeUi();
    clipboard_ = FakeClipboard();
    vfs_ = std::make_unique<Vfs>(backend_, archives_);
    navigator_ = std::make_unique<ContentNavigator>(*vfs_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
    shortcuts_ = std::make_unique<KeyboardShortcutManager>();
    window_ = std::make_unique<QWidget>();
    panel_ = new ThumbnailPanel(*navigator_, 64, window_.get());
    panel_->SetShortcuts(*shortcuts_);
    actions_ =
        std::make_unique<FileActions>(*panel_, *navigator_, *settings_, shell_, clipboard_, ui_,
                                      *loader_, *scheduler_, *shortcuts_, window_.get());
    // As the window does (MainWindow): the archives read are held off.
    actions_->SetArchives(&archives_);
}

void TestFileActions::cleanup()
{
    scheduler_.reset();  // first: its tasks post to the actions
    actions_.reset();
    window_.reset();
    shortcuts_.reset();
    loader_.reset();
    navigator_.reset();
    vfs_.reset();
    settings_.reset();
}

// An archive in the data folder: 第2卷.zip with 001.png, 002.png and
// 第1話/003.png, real images (docs/milestones/M9-zip-cbz.md, 工作項目 9).
QString TestFileActions::WriteArchive()
{
    const QByteArray png = ReadTestImage(QStringLiteral("png/rgb.png"));
    const QString zip = Data(QStringLiteral("第2卷.zip"));
    QFile file(zip);
    if (file.open(QIODevice::WriteOnly)) {
        file.write(test::WriteZip({test::ZipEntry{.name = "001.png", .data = png},
                                   test::ZipEntry{.name = "002.png", .data = png},
                                   test::ZipEntry{.name = "第1話/003.png", .data = png}}));
    }
    return zip;
}

void TestFileActions::NavigateAndWait(const VfsPath& location)
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(location);
    QVERIFY(ready.wait());
}

void TestFileActions::NavigateAndWait()
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    navigator_->Navigate(VfsPath{data_->path(), QString()});
    QVERIFY(ready.wait());
}

void TestFileActions::Select(const QList<int>& rows)
{
    QItemSelectionModel* selection = List()->selectionModel();
    selection->clearSelection();
    if (rows.isEmpty()) {
        return;
    }
    selection->setCurrentIndex(List()->model()->index(rows.first(), 0),
                               QItemSelectionModel::ClearAndSelect);
    for (const int row : rows) {
        selection->select(List()->model()->index(row, 0), QItemSelectionModel::Select);
    }
}

void TestFileActions::deleteItem_confirmed_deletedAndTold()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.2: an item given (the
    // folder tree's), not the selection; asked as set, then deleted and
    // told.
    NavigateAndWait();
    Select({2});  // 02.png: not this one
    QSignalSpy changed(actions_.get(), &FileActions::FoldersChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    VfsNode item;
    item.path = VfsPath{Data(QStringLiteral("Vol 1")), QString()};
    item.name = QStringLiteral("Vol 1");
    item.kind = NodeKind::Folder;
    actions_->DeleteItem(item);
    QVERIFY(ready.wait());
    QCOMPARE(ui_.confirmations, (QList<std::pair<int, bool>>{{1, false}}));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).toStringList(), QStringList{data_->path()});  // its folder
}

void TestFileActions::deleteItem_notConfirmed_nothingDone()
{
    NavigateAndWait();
    ui_.answer = false;
    VfsNode item;
    item.path = VfsPath{Data(QStringLiteral("Vol 1")), QString()};
    item.name = QStringLiteral("Vol 1");
    item.kind = NodeKind::Folder;
    actions_->DeleteItem(item);
    QCOMPARE(ui_.confirmations.size(), 1);
    QVERIFY(!actions_->IsBusy());
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
}

void TestFileActions::rename_pathMoved_listedAgainOnlyWhenInTheFolderShown()
{
    // 設計重點 9.3: renamed, it says from where to where (the window's
    // location follows it); the folder shown is listed again only when the
    // item is in it.
    NavigateAndWait();
    QSignalSpy moved(actions_.get(), &FileActions::PathMoved);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    actions_->Rename(VfsPath{Data(QStringLiteral("Vol 1")), QString()}, QStringLiteral("Vol 1"),
                     QStringLiteral("Vol 01"));
    QCOMPARE(moved.count(), 1);
    QCOMPARE(moved.at(0).at(0).toString(), Data(QStringLiteral("Vol 1")));
    QCOMPARE(moved.at(0).at(1).toString(), Data(QStringLiteral("Vol 01")));
    QVERIFY(ready.wait());  // in the folder shown
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("Vol 01"));

    // Elsewhere (the folder tree's item in another folder): not listed.
    QVERIFY(QDir().mkpath(Other(QStringLiteral("第2卷"))));
    actions_->Rename(VfsPath{Other(QStringLiteral("第2卷")), QString()}, QStringLiteral("第2卷"),
                     QStringLiteral("第二卷"));
    QCOMPARE(moved.count(), 2);
    QVERIFY(QFileInfo::exists(Other(QStringLiteral("第二卷"))));
    QVERIFY(!navigator_->IsListing());
}

void TestFileActions::undo_changesTheLocation_notUndoneAHintKeptForLater()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.3 (M28.5-18): undoing
    // what would rename, move or remove the location or a folder holding it
    // is not done: why is told, and it stays next, undone once elsewhere.
    shell_.trash_folder = Trash();
    QVERIFY(QDir().mkpath(Data(QStringLiteral("Vol 1/extras"))));
    NavigateAndWait();
    RenameAndWait(0, QStringLiteral("Volume 1"));  // Vol 1
    QAction* undo = Action("action_global_undo");
    const QString why = QStringLiteral(
        "Cannot undo: it would change the current location or one of its parent folders");
    for (const QString& location :
         {Data(QStringLiteral("Volume 1/extras")), Data(QStringLiteral("Volume 1"))}) {
        NavigateAndWait(VfsPath{location, QString()});
        QVERIFY(undo->isEnabled());
        QSignalSpy told(actions_.get(), &FileActions::StatusMessage);
        undo->trigger();
        QCOMPARE(told.count(), 1);
        QCOMPARE(told.first().first().toString(), why);
        QVERIFY(!actions_->IsBusy());
        QVERIFY(ui_.cannot_undo.isEmpty());  // no box: not dropped
        QVERIFY(QFileInfo::exists(Data(QStringLiteral("Volume 1"))));
        QCOMPARE(undo->text(), QStringLiteral("&Undo Rename"));
    }
    NavigateAndWait();
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/extras"))));

    // A folder made, gone into: not moved to the trash from there.
    const std::optional<VfsPath> made = actions_->NewFolderIn(VfsPath{data_->path(), QString()});
    QVERIFY(made && QFileInfo(made->host).isDir());
    NavigateAndWait(*made);
    QSignalSpy told(actions_.get(), &FileActions::StatusMessage);
    undo->trigger();
    QCOMPARE(told.count(), 1);
    QCOMPARE(told.first().first().toString(), why);
    QVERIFY(QFileInfo(made->host).isDir());
    NavigateAndWait();
    UndoAndWait();
    QVERIFY(!QFileInfo::exists(made->host));
}

void TestFileActions::undo_done_toldWhatWasUndone()
{
    // docs/milestones/M28.5-left-bar.md, M28.5-20: what was undone is told
    // (a hint), so that Ctrl+Z pressed by mistake is seen: one item by its
    // name, several by how many.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    QSignalSpy told(actions_.get(), &FileActions::StatusMessage);
    const auto undone = [this, &told] {
        told.clear();
        UndoAndWait();
        return told.isEmpty() ? QString() : told.last().first().toString();
    };
    RenameAndWait(1, QStringLiteral("cover.png"));  // 01.png
    QCOMPARE(undone(), QStringLiteral("Rename undone: \"cover.png\" is \"01.png\" again"));
    Select({2});  // 02.png
    DeleteAndWait();
    QCOMPARE(undone(), QStringLiteral("Delete undone: \"02.png\" is back"));
    Select({2, 3});
    DeleteAndWait();
    QCOMPARE(undone(), QStringLiteral("Delete undone: 2 items are back"));
    MoveIntoAndWait({QStringLiteral("03.png")}, QStringLiteral("Vol 1"));
    QCOMPARE(undone(), QStringLiteral("Move undone: \"03.png\" is back where it was"));
    MoveIntoAndWait({QStringLiteral("03.png"), QStringLiteral("04.png")}, QStringLiteral("Vol 1"));
    QCOMPARE(undone(), QStringLiteral("Move undone: 2 items are back where they were"));
    // Those gone to the trash, which is the system's name for it.
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    PasteAndWait();
    QVERIFY(undone().startsWith(QStringLiteral("Copy undone: \"a.png\" is in ")));
    PutOnClipboard({Other(QStringLiteral("a.png")), Other(QStringLiteral("第1卷"))}, false);
    PasteAndWait();
    QVERIFY(undone().startsWith(QStringLiteral("Copy undone: 2 copies are in ")));
    const std::optional<VfsPath> made = actions_->NewFolderIn(VfsPath{data_->path(), QString()});
    QVERIFY(made);
    QTRY_VERIFY(navigator_->GetItems().size() > 0 && !NodeNamed(made->GetName()).name.isEmpty());
    QVERIFY(undone().startsWith(
        QStringLiteral("New folder undone: \"%1\" is in ").arg(made->GetName())));
}

// docs/milestones/M29.5-tree-jump-redo.md, 設計重點 5: what was undone, done
// again (Ctrl+Y, Ctrl+Shift+Z; Ctrl+Y first since M31.5, R3-U32), then
// undone again.
void TestFileActions::redo_undone_doneAgainNamedInTheMenuAndUndoneAgain()
{
    NavigateAndWait();
    QAction* redo = Action("action_global_redo");
    QVERIFY(!redo->isEnabled());
    QCOMPARE(redo->text(), QStringLiteral("Re&do"));
    QCOMPARE(redo->shortcuts(),
             (QList<QKeySequence>{QKeySequence(QStringLiteral("Ctrl+Y")),
                                  QKeySequence(QStringLiteral("Ctrl+Shift+Z"))}));
    RenameAndWait(2, QStringLiteral("cover.png"));  // 02.png
    QVERIFY(!redo->isEnabled());
    UndoAndWait();
    QVERIFY(redo->isEnabled());
    QCOMPARE(redo->text(), QStringLiteral("Re&do Rename"));
    QVERIFY(!Action("action_global_undo")->isEnabled());
    RedoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("cover.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("cover.png")});
    QVERIFY(!redo->isEnabled());
    QCOMPARE(Action("action_global_undo")->text(), QStringLiteral("&Undo Rename"));
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QVERIFY(redo->isEnabled());
}

void TestFileActions::redo_eachKind_toldWhatWasDoneAgain()
{
    // As undoing (M28.5-20): what was done again is told, one item by its
    // name, several by how many.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    QSignalSpy told(actions_.get(), &FileActions::StatusMessage);
    const auto redone = [this, &told] {
        UndoAndWait();
        told.clear();
        RedoAndWait();
        return told.isEmpty() ? QString() : told.last().first().toString();
    };
    RenameAndWait(1, QStringLiteral("cover.png"));  // 01.png
    QCOMPARE(redone(), QStringLiteral("Rename redone: \"01.png\" is \"cover.png\" again"));
    Select({1});  // 02.png: Vol 1, 02.png … 05.png, cover.png
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("02.png")});
    DeleteAndWait();
    QVERIFY(redone().startsWith(QStringLiteral("Delete redone: \"02.png\" is in ")));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("02.png"))));
    Select({1, 2});  // 03.png, 04.png
    DeleteAndWait();
    QVERIFY(redone().startsWith(QStringLiteral("Delete redone: 2 items are in ")));
    MoveIntoAndWait({QStringLiteral("05.png")}, QStringLiteral("Vol 1"));
    QCOMPARE(redone(), QStringLiteral("Move redone: \"05.png\" is moved again"));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/05.png"))));
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    PasteAndWait();
    QCOMPARE(redone(), QStringLiteral("Copy redone: \"a.png\" is back"));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("a.png"))));
    const std::optional<VfsPath> made = actions_->NewFolderIn(VfsPath{data_->path(), QString()});
    QVERIFY(made);
    QTRY_VERIFY(!NodeNamed(made->GetName()).name.isEmpty());
    QCOMPARE(redone(), QStringLiteral("New folder redone: \"%1\" is back").arg(made->GetName()));
    QVERIFY(QFileInfo(made->host).isDir());
}

void TestFileActions::redo_newOperation_nothingToRedo()
{
    // A new operation takes what can be redone away (as the file managers').
    NavigateAndWait();
    RenameAndWait(2, QStringLiteral("cover.png"));  // 02.png
    UndoAndWait();
    QAction* redo = Action("action_global_redo");
    QVERIFY(redo->isEnabled());
    RenameAndWait(3, QStringLiteral("back.png"));  // 03.png
    QVERIFY(!redo->isEnabled());
    QCOMPARE(redo->text(), QStringLiteral("Re&do"));
}

void TestFileActions::redo_itemGone_saysWhyAndDropsIt()
{
    // Undone, then the item deleted in Explorer: nothing else changes.
    NavigateAndWait();
    RenameAndWait(2, QStringLiteral("cover.png"));  // 02.png
    UndoAndWait();
    QVERIFY(QFile::remove(Data(QStringLiteral("02.png"))));
    const qsizetype jobs = ui_.progress_titles.size();  // the undoing's
    actions_->Redo();
    QCOMPARE(ui_.cannot_redo.size(), 1);
    QVERIFY2(ui_.cannot_redo[0].contains(QLatin1String("02.png")), qPrintable(ui_.cannot_redo[0]));
    QCOMPARE(ui_.progress_titles.size(), jobs);  // nothing done
    QVERIFY(!Action("action_global_redo")->isEnabled());
}

void TestFileActions::redo_changesTheLocation_notDoneAHintKeptForLater()
{
    // As undoing (M28.5-18): what would rename, move or delete the location
    // or a folder holding it again is not done; why, and it stays next.
    shell_.trash_folder = Trash();
    QVERIFY(QDir().mkpath(Data(QStringLiteral("Vol 1/extras"))));
    NavigateAndWait();
    RenameAndWait(0, QStringLiteral("Volume 1"));  // Vol 1
    UndoAndWait();
    QAction* redo = Action("action_global_redo");
    const QString why = QStringLiteral(
        "Cannot redo: it would change the current location or one of its parent folders");
    NavigateAndWait(VfsPath{Data(QStringLiteral("Vol 1/extras")), QString()});
    QVERIFY(redo->isEnabled());
    QSignalSpy told(actions_.get(), &FileActions::StatusMessage);
    redo->trigger();
    QCOMPARE(told.count(), 1);
    QCOMPARE(told.first().first().toString(), why);
    QVERIFY(!actions_->IsBusy());
    QVERIFY(ui_.cannot_redo.isEmpty());  // no box: not dropped
    QCOMPARE(redo->text(), QStringLiteral("Re&do Rename"));
    NavigateAndWait();
    RedoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Volume 1/extras"))));

    // Deleted, put back, gone into: not deleted again from there.
    Select({0});  // Volume 1
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("Volume 1")});
    DeleteAndWait();
    UndoAndWait();
    NavigateAndWait(VfsPath{Data(QStringLiteral("Volume 1")), QString()});
    told.clear();
    redo->trigger();
    QCOMPARE(told.count(), 1);
    QCOMPARE(told.first().first().toString(), why);
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Volume 1"))));
    NavigateAndWait();
    RedoAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Volume 1"))));
}

void TestFileActions::redo_previewMode_notWhatChangesThePages()
{
    // In the modes of pages, as undoing: not what would change the pages
    // shown, why; done in the thumbnail mode.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    RenameAndWait(2, QStringLiteral("cover.png"));  // 02.png
    UndoAndWait();
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("05.png")));
    QAction* redo = Action("action_global_redo");
    QVERIFY(redo->isEnabled());
    QSignalSpy told(actions_.get(), &FileActions::StatusMessage);
    redo->trigger();
    QCOMPARE(told.count(), 1);
    QCOMPARE(told.first().first().toString(),
             QStringLiteral("Cannot redo here: it would change the pages being viewed. Redo it in "
                            "the thumbnail mode"));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    actions_->SetPreviewMode(false);
    RedoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("cover.png"))));
}

void TestFileActions::moveInto_fromElsewhere_theFolderShownListedOnlyWhenItChanged()
{
    // docs/milestones/M28.5-left-bar.md, M28.5-19 (the folder tree's items
    // dragged): moved between other folders, the folder shown is not listed
    // again, its selection kept; into it, listed again with it selected.
    NavigateAndWait();
    Select({2});  // 02.png
    QVERIFY(QDir().mkpath(Other(QStringLiteral("Shelf"))));
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    actions_->MoveInto({VfsPath{Other(QStringLiteral("a.png")), QString()}},
                       VfsPath{Other(QStringLiteral("Shelf")), QString()});
    QTRY_VERIFY(QFileInfo::exists(Other(QStringLiteral("Shelf/a.png"))));
    QTRY_VERIFY(!actions_->IsBusy());  // a listing again would have started by then
    QTRY_VERIFY(!navigator_->IsListing());
    QCOMPARE(ready.count(), 0);
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("02.png")});
    actions_->MoveInto({VfsPath{Other(QStringLiteral("第1卷")), QString()}},
                       VfsPath{data_->path(), QString()});
    QVERIFY(ready.wait());
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("第1卷/001.png"))));
    QTRY_COMPARE(SelectedNames(), QStringList{QStringLiteral("第1卷")});
}

void TestFileActions::moveInto_previewMode_theTreesItemsMoved()
{
    // M28.5-19: in the modes of pages too (the folder tree's items, which
    // are never their pages); undone there as well (M28.5-18).
    shell_.trash_folder = Trash();
    NavigateAndWait();
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("05.png")));
    actions_->MoveInto({VfsPath{Other(QStringLiteral("第1卷")), QString()}},
                       VfsPath{Data(QStringLiteral("Vol 1")), QString()});
    QTRY_VERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/第1卷/001.png"))));
    QTRY_VERIFY(!actions_->IsBusy());
    QVERIFY(!QFileInfo::exists(Other(QStringLiteral("第1卷"))));
    QAction* undo = Action("action_global_undo");
    QVERIFY(undo->isEnabled());
    undo->trigger();
    QTRY_VERIFY(QFileInfo::exists(Other(QStringLiteral("第1卷/001.png"))));
    QTRY_VERIFY(!actions_->IsBusy());
}

void TestFileActions::moveIntoOrDelete_theLocationOrAFolderHoldingIt_notDoneButTold()
{
    // M28.5-18, M28.5-19 (code review): never the location or a folder
    // holding it, though it became so after its drag started, or while its
    // deletion was asked: why is told, nothing done.
    NavigateAndWait(VfsPath{Data(QStringLiteral("Vol 1")), QString()});
    QSignalSpy told(actions_.get(), &FileActions::StatusMessage);
    actions_->MoveInto({VfsPath{Data(QStringLiteral("Vol 1")), QString()}},
                       VfsPath{other_->path(), QString()});
    actions_->MoveInto({VfsPath{data_->path(), QString()}}, VfsPath{other_->path(), QString()});
    QVERIFY(!actions_->IsBusy());
    QCOMPARE(told.count(), 2);
    for (const QList<QVariant>& message : std::as_const(told)) {
        QCOMPARE(message.first().toString(),
                 QStringLiteral(
                     "Cannot move: this is the current location or one of its parent folders"));
    }
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1"))));

    NavigateAndWait();
    ui_.on_confirm = [this] {
        navigator_->Navigate(VfsPath{Data(QStringLiteral("Vol 1")), QString()});
    };
    VfsNode item;
    item.path = VfsPath{Data(QStringLiteral("Vol 1")), QString()};
    item.name = QStringLiteral("Vol 1");
    item.kind = NodeKind::Folder;
    told.clear();
    actions_->DeleteItem(item);
    QCOMPARE(ui_.confirmations.size(), 1);
    QCOMPARE(told.count(), 1);
    QCOMPARE(
        told.first().first().toString(),
        QStringLiteral("Cannot delete: this is the current location or one of its parent folders"));
    QVERIFY(!actions_->IsBusy());
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
}

void TestFileActions::undo_rename_pathMovedBack()
{
    // Renamed back by Undo(): from the new name to the old (the location
    // back with it).
    NavigateAndWait();
    actions_->Rename(VfsPath{Data(QStringLiteral("Vol 1")), QString()}, QStringLiteral("Vol 1"),
                     QStringLiteral("Vol 01"));
    QSignalSpy moved(actions_.get(), &FileActions::PathMoved);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    QVERIFY(ready.wait());
    actions_->Undo();
    QTRY_COMPARE(moved.count(), 1);
    QCOMPARE(moved.at(0).at(0).toString(), Data(QStringLiteral("Vol 01")));
    QCOMPARE(moved.at(0).at(1).toString(), Data(QStringLiteral("Vol 1")));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
}

void TestFileActions::newFolderIn_givenFolder_madeThereAndUndone()
{
    // 設計重點 9.2: in the folder given ("New folder"; numbered when taken),
    // the folder shown listed again when it is that folder; undone.
    NavigateAndWait();
    const std::optional<VfsPath> made =
        actions_->NewFolderIn(VfsPath{Data(QStringLiteral("Vol 1")), QString()});
    QVERIFY(made.has_value());
    QCOMPARE(made->host, Data(QStringLiteral("Vol 1/New folder")));
    QVERIFY(QFileInfo(made->host).isDir());
    QVERIFY(!navigator_->IsListing());  // another folder: not listed here
    const std::optional<VfsPath> again =
        actions_->NewFolderIn(VfsPath{Data(QStringLiteral("Vol 1")), QString()});
    QVERIFY(again.has_value());
    QVERIFY(again->host != made->host);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    const std::optional<VfsPath> here = actions_->NewFolderIn(navigator_->GetLocation());
    QVERIFY(here.has_value());
    QVERIFY(ready.wait());  // the folder shown: listed again, it in it
    actions_->Undo();
    QTRY_VERIFY(!QFileInfo::exists(here->host));
}

void TestFileActions::DeleteAndWait()
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    actions_->DeleteSelected();
    QVERIFY(ready.wait());
}

void TestFileActions::busyChanged_pasteRuns_toldWhenItStartsAndEnds()
{
    // The window's loading indicator waits for it (docs/milestones/
    // M16.5-loading-and-reading-animation.md, 載入提示).
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    NavigateAndWait();
    QSignalSpy busy(actions_.get(), &FileActions::BusyChanged);
    PasteAndWait();
    QCOMPARE(busy.count(), 2);
    QCOMPARE(busy.at(0).at(0).toBool(), true);
    QCOMPARE(busy.at(1).at(0).toBool(), false);
    QVERIFY(!actions_->IsBusy());
}

void TestFileActions::busyChanged_someFail_endedBeforeTheFailuresAreShown()
{
    // The failures' box waits for its OK: nothing is waited for by then
    // (code review: the loading indicator turned behind it).
    PutOnClipboard({Other(QStringLiteral("missing.png")), Other(QStringLiteral("a.png"))}, true);
    NavigateAndWait();
    qsizetype failures_then = -1;
    connect(actions_.get(), &FileActions::BusyChanged, this, [this, &failures_then](bool busy) {
        if (!busy) {
            failures_then = ui_.paste_failures.size();
        }
    });
    PasteAndWait();
    QCOMPARE(ui_.paste_failures.size(), 1);
    QCOMPARE(failures_then, 0);
}

void TestFileActions::PasteAndWait()
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    Action("action_global_paste")->trigger();
    QVERIFY(ready.wait());
}

void TestFileActions::MoveIntoAndWait(const QStringList& names, const QString& folder)
{
    QList<VfsPath> items;
    for (const QString& name : names) {
        items << VfsPath{Data(name), QString()};
    }
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    actions_->MoveInto(items, VfsPath{Data(folder), QString()});
    QVERIFY(ready.wait());
}

void TestFileActions::RenameAndWait(int row, const QString& name)
{
    Select({row});
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    emit panel_->RenameRequested(*panel_->GetCurrentNode(), name);
    QVERIFY(ready.wait());
}

void TestFileActions::UndoAndWait()
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    Action("action_global_undo")->trigger();
    QVERIFY(ready.wait());
}

void TestFileActions::RedoAndWait()
{
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    Action("action_global_redo")->trigger();
    QVERIFY(ready.wait());
}

QStringList TestFileActions::SelectedNames() const
{
    QStringList names;
    for (const VfsNode& node : panel_->GetSelectedNodes()) {
        names << node.name;
    }
    names.sort();
    return names;
}

void TestFileActions::actions_enabled_followTheSelection()
{
    QAction* open = Action("action_global_open_externally");
    QAction* show = Action("action_global_show_in_explorer");
    QAction* copy = Action("action_global_copy_image");
    QAction* remove = Action("action_global_move_to_trash");
    QVERIFY(open && show && copy && remove);
    QVERIFY(!show->isEnabled());  // no location yet
    NavigateAndWait();
    Select({0});  // the folder
    QVERIFY(open->isEnabled() && show->isEnabled() && remove->isEnabled());
    QVERIFY(!copy->isEnabled());
    Select({1, 2});  // two images, the first current
    QVERIFY(copy->isEnabled() && remove->isEnabled());
    Select({});
    QVERIFY(!open->isEnabled() && !remove->isEnabled() && !copy->isEnabled());
    QVERIFY(show->isEnabled());  // the folder itself
}

void TestFileActions::previewMode_actions_workOnThePageShown()
{
    // docs/milestones/M7-preview-mode.md, 預覽模式的檔案操作: four actions,
    // on the page shown, not on the selection of the thumbnails under it.
    NavigateAndWait();
    Select({1});                                              // 01.png
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);  // something to paste
    actions_->SetPreviewMode(true);
    for (const KeyAction kind : actions_->GetActionKinds()) {
        QAction* action = actions_->GetAction(kind);
        QVERIFY2(!action->isEnabled(), qPrintable(action->objectName()));  // no page known yet
    }
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("03.png")));
    QVERIFY(Action("action_global_show_in_explorer")->isEnabled());
    QVERIFY(Action("action_global_copy_image")->isEnabled());
    QVERIFY(Action("action_global_move_to_trash")->isEnabled());
    for (const char* name :
         {"action_global_open_externally", "action_global_rename", "action_global_cut",
          "action_global_copy", "action_global_paste", "action_global_undo"}) {
        QVERIFY2(!Action(name)->isEnabled(), name);
    }
    Select({2});  // the selection changing under it changes nothing
    QVERIFY(!Action("action_global_rename")->isEnabled());
    actions_->ShowInFileManager();
    QCOMPARE(shell_.shown.size(), 1);
    QCOMPARE(shell_.shown[0].first, data_->path());
    QCOMPARE(shell_.shown[0].second, QStringList{Data(QStringLiteral("03.png"))});

    // Back in the thumbnail mode: the selection again.
    actions_->SetPreviewMode(false);
    QVERIFY(Action("action_global_rename")->isEnabled());
    QVERIFY(Action("action_global_paste")->isEnabled());
}

void TestFileActions::previewMode_delete_deletesThePageShown()
{
    // Asked first as the settings say; the next page is the preview's to show,
    // once the folder is listed again.
    NavigateAndWait();
    Select({1});  // 01.png, under the page
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("02.png")));
    DeleteAndWait();
    QCOMPARE(ui_.confirmations.size(), 1);
    QCOMPARE(ui_.confirmations[0].first, 1);
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("01.png"))));
}

void TestFileActions::previewMode_copyImage_copiesThePageShown()
{
    NavigateAndWait();
    Select({13});  // broken.jpg, under the page
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("04.png")));
    QSignalSpy status(actions_.get(), &FileActions::StatusMessage);
    actions_->CopyImage();
    QTRY_VERIFY(!ui_.clipboard.isNull());
    QCOMPARE(ui_.clipboard.size(), QSize(64, 48));
    QVERIFY2(status.first().first().toString().contains(QLatin1String("04.png")),
             qPrintable(status.first().first().toString()));
}

void TestFileActions::previewMode_copyImageOfAnAnimation_copiesTheFrameShown()
{
    // docs/milestones/M12-animation.md, 介面: the frame shown, whole, as the
    // page is.
    WriteFile(Data(QStringLiteral("anim.gif")), ReadTestImage(QStringLiteral("qt/animation.gif")));
    NavigateAndWait();
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("anim.gif")));
    actions_->SetPreviewFrame(2);
    QSignalSpy status(actions_.get(), &FileActions::StatusMessage);
    actions_->CopyImage();
    QTRY_VERIFY(!status.isEmpty());
    QCOMPARE(status.last().first().toString(), QStringLiteral("Copied \"anim.gif\""));
    const QImage expected = LoadReference(QStringLiteral("reference/qt-animation-3.png"));
    QCOMPARE(ui_.clipboard.convertToFormat(QImage::Format_ARGB32_Premultiplied),
             expected.convertToFormat(QImage::Format_ARGB32_Premultiplied));
}

void TestFileActions::previewMode_copyImageAfterAnAnimation_copiesTheNextPageWhole()
{
    // The frame was of the page before.
    WriteFile(Data(QStringLiteral("anim.gif")), ReadTestImage(QStringLiteral("qt/animation.gif")));
    NavigateAndWait();
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("anim.gif")));
    actions_->SetPreviewFrame(2);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("04.png")));
    QSignalSpy status(actions_.get(), &FileActions::StatusMessage);
    actions_->CopyImage();
    QTRY_VERIFY(!status.isEmpty());
    QCOMPARE(status.last().first().toString(), QStringLiteral("Copied \"04.png\""));
    QCOMPARE(ui_.clipboard.size(), QSize(64, 48));
}

void TestFileActions::previewMode_undo_notWhatChangesThePagesAHintInstead()
{
    // docs/milestones/M28.5-left-bar.md, M28.5-18: what would change the
    // pages (an image renamed in the thumbnail mode) is not undone in the
    // modes of pages: why is told, and it stays next, undone back in the
    // thumbnail mode. A deletion is undone there, the image put back shown
    // (M7).
    shell_.trash_folder = Trash();
    NavigateAndWait();
    RenameAndWait(1, QStringLiteral("cover.png"));  // 01.png
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("05.png")));
    QAction* undo = Action("action_global_undo");
    QVERIFY(undo->isEnabled());
    QCOMPARE(undo->text(), QStringLiteral("&Undo Rename"));
    QSignalSpy told(actions_.get(), &FileActions::StatusMessage);
    undo->trigger();
    QCOMPARE(told.count(), 1);
    QCOMPARE(told.first().first().toString(),
             QStringLiteral("Cannot undo here: it would change the pages being viewed. Undo it "
                            "in the thumbnail mode"));
    QVERIFY(!actions_->IsBusy());
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("cover.png"))));
    QCOMPARE(undo->text(), QStringLiteral("&Undo Rename"));

    DeleteAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("05.png"))));
    QVERIFY(undo->isEnabled());
    QCOMPARE(undo->text(), QStringLiteral("&Undo Delete"));
    QSignalSpy restored(actions_.get(), &FileActions::ImageRestored);
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("05.png"))));
    QCOMPARE(restored.count(), 1);
    QCOMPARE(restored.first().first().value<VfsPath>().host, Data(QStringLiteral("05.png")));
    QCOMPARE(undo->text(), QStringLiteral("&Undo Rename"));  // next, here still not undone

    actions_->SetPreviewMode(false);
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("cover.png"))));
}

void TestFileActions::previewMode_undo_whatChangesNoPageUndone()
{
    // M28.5-18: in the modes of pages, what changes none of their pages is
    // undone as in the thumbnail mode: a folder renamed in the folder shown,
    // one made elsewhere (the folder tree's operations, for example).
    shell_.trash_folder = Trash();
    NavigateAndWait();
    RenameAndWait(0, QStringLiteral("Volume 1"));  // Vol 1
    const std::optional<VfsPath> made = actions_->NewFolderIn(VfsPath{other_->path(), QString()});
    QVERIFY(made && QFileInfo(made->host).isDir());
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("05.png")));
    QAction* undo = Action("action_global_undo");
    QVERIFY(undo->isEnabled());
    QCOMPARE(undo->text(), QStringLiteral("&Undo New Folder"));
    undo->trigger();
    QTRY_VERIFY(!QFileInfo::exists(made->host));
    QTRY_VERIFY(!actions_->IsBusy());
    QCOMPARE(undo->text(), QStringLiteral("&Undo Rename"));
    QSignalSpy restored(actions_.get(), &FileActions::ImageRestored);
    // Undone once it is: the listing UndoAndWait() waits for can be the one
    // after the folder made elsewhere went, later on macOS (M30-24).
    UndoAndWait();
    QTRY_VERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
    QTRY_VERIFY(!actions_->IsBusy());
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Volume 1"))));
    QCOMPARE(restored.count(), 0);  // no page
    QVERIFY(!undo->isEnabled());
}

void TestFileActions::previewMode_undoFolderDeletion_showsNoPage()
{
    // A folder deleted in the thumbnail mode is put back from the preview
    // mode: it is no page to show.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    Select({0});  // Vol 1
    DeleteAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("05.png")));
    QSignalSpy restored(actions_.get(), &FileActions::ImageRestored);
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
    QCOMPARE(restored.count(), 0);
}

void TestFileActions::delete_confirmed_movesToTrashAndSelectsTheNextItem()
{
    NavigateAndWait();
    Select({2});  // 02.png
    DeleteAndWait();
    QCOMPARE(ui_.confirmations, (QList<std::pair<int, bool>>{{1, false}}));
    QCOMPARE(shell_.trashed, QStringList{Data(QStringLiteral("02.png"))});
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("03.png"));
}

void TestFileActions::delete_folderOfAnArchiveJustRead_deletesIt()
{
    // As rename_folderOfAnArchiveJustRead_renamesIt(): moving it to the
    // trash as well, which moves it (deleting a file open to be deleted
    // goes through on Windows).
    shell_.trash_folder = Trash();
    WriteFile(Data(QStringLiteral("Vol 1/a.zip")),
              test::WriteZip({test::ZipEntry{.name = "1.png", .data = "1"}}));
    NavigateAndWait();
    QVERIFY(!archives_.List(VfsPath{Data(QStringLiteral("Vol 1/a.zip")), QString()}).error);
    Select({0});  // Vol 1
    DeleteAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
    QCOMPARE(shell_.trashed, QStringList{Data(QStringLiteral("Vol 1"))});
}

void TestFileActions::delete_runsInTheBackground_andTheFileActionsWait()
{
    // A large folder takes a while to delete: in the background, with its
    // progress, while the other file operations wait (M6-R1).
    NavigateAndWait();
    Select({1, 2});
    QList<bool> states;  // running; then deleting, pasting and renaming enabled
    ui_.on_progress = [this, &states](FileJob& job) {
        states << job.IsRunning();
        for (const char* name :
             {"action_global_move_to_trash", "action_global_paste", "action_global_rename"}) {
            states << Action(name)->isEnabled();
        }
    };
    DeleteAndWait();
    QCOMPARE(states, (QList<bool>{true, false, false, false}));
    QCOMPARE(ui_.progress_titles.size(), 1);
    QVERIFY(ui_.progress_doing[0].contains(QLatin1String("%1")));
    QCOMPARE(shell_.trashed,
             (QStringList{Data(QStringLiteral("01.png")), Data(QStringLiteral("02.png"))}));
    QVERIFY(QGuiApplication::overrideCursor() == nullptr);  // no wait cursor
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("03.png"));
}

void TestFileActions::delete_cancelled_deletesNothing()
{
    NavigateAndWait();
    Select({1, 2});
    ui_.answer = false;
    actions_->DeleteSelected();
    QCOMPARE(ui_.confirmations.size(), 1);
    QVERIFY(shell_.trashed.isEmpty());
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("01.png"))));
}

void TestFileActions::delete_dontAskAgain_turnsTheConfirmationOff()
{
    NavigateAndWait();
    QSignalSpy changed(actions_.get(), &FileActions::SettingsChanged);
    ui_.tick_dont_ask_again = true;
    Select({1});
    DeleteAndWait();
    QVERIFY(!settings_->GetConfirmMoveToTrash());
    QCOMPARE(changed.count(), 1);
    Select({1});  // 02.png now
    DeleteAndWait();
    QCOMPARE(ui_.confirmations.size(), 1);  // not asked again
    QCOMPARE(shell_.trashed.size(), 2);
}

void TestFileActions::delete_forGood_alwaysAsksAndHasNoDontAskAgain()
{
    settings_->SetUseTrash(false);
    settings_->SetConfirmMoveToTrash(false);  // only for the trash
    NavigateAndWait();
    ui_.tick_dont_ask_again = true;  // there is no such box: ignored
    Select({1});
    DeleteAndWait();
    Select({1});
    DeleteAndWait();
    QCOMPARE(ui_.confirmations, (QList<std::pair<int, bool>>{{1, true}, {1, true}}));
    QCOMPARE(shell_.deleted,
             (QStringList{Data(QStringLiteral("01.png")), Data(QStringLiteral("02.png"))}));
    QVERIFY(shell_.trashed.isEmpty());
}

void TestFileActions::delete_lastItem_selectsThePreviousOne()
{
    NavigateAndWait();
    Select({13});  // broken.jpg, the last
    DeleteAndWait();
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("12.png"));
}

void TestFileActions::delete_whileSearching_selectsTheNextItemFoundAndKeepsTheSearch()
{
    // The next one the search shows, not the folder's next: the search stays
    // (M16.6 code review).
    NavigateAndWait();
    panel_->SetFilterText(QStringLiteral("1"));  // Vol 1, 01, 10, 11 and 12.png
    QCOMPARE(panel_->GetShownNodes().size(), 5);
    Select({1});  // 01.png
    DeleteAndWait();
    QCOMPARE(shell_.trashed, QStringList{Data(QStringLiteral("01.png"))});
    QVERIFY(panel_->IsFiltered());
    QCOMPARE(panel_->GetShownNodes().size(), 4);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("10.png"));
}

void TestFileActions::delete_someFail_showsTheFailuresAndKeepsThem()
{
    shell_.failing.insert(Data(QStringLiteral("02.png")));
    NavigateAndWait();
    Select({1, 2});
    DeleteAndWait();
    QCOMPARE(ui_.shown_failures.size(), 1);
    QCOMPARE(ui_.shown_failures[0].path, Data(QStringLiteral("02.png")));
    QCOMPARE(ui_.shown_failures[0].reason, QStringLiteral("in use"));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("02.png"));
}

void TestFileActions::deleteText_followsTheTrashSetting()
{
    QAction* remove = Action("action_global_move_to_trash");
    const QString to_trash = remove->text();
    settings_->SetUseTrash(false);
    actions_->OnSettingsChanged();
    QCOMPARE(remove->text(), QStringLiteral("&Delete"));
    settings_->SetUseTrash(true);
    actions_->OnSettingsChanged();
    QCOMPARE(remove->text(), to_trash);
    QVERIFY(to_trash != QStringLiteral("&Delete"));
}

void TestFileActions::inArchive_actions_onlyShowAndCopyImage()
{
    // docs/project_plan.md, 檔案操作: in an archive, only copying an image to
    // the clipboard, and showing the archive itself in the file manager.
    const QString zip = WriteArchive();
    NavigateAndWait(VfsPath{zip, QString()});
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);  // something to paste
    Select({1});                                              // 001.png, after the folder 第1話
    QCOMPARE(panel_->GetCurrentNode()->path, (VfsPath{zip, QStringLiteral("001.png")}));
    QVERIFY(Action("action_global_show_in_explorer")->isEnabled());
    QVERIFY(Action("action_global_copy_image")->isEnabled());
    for (const char* name :
         {"action_global_open_externally", "action_global_rename", "action_global_cut",
          "action_global_copy", "action_global_paste", "action_global_move_to_trash"}) {
        QVERIFY2(!Action(name)->isEnabled(), name);
    }
    actions_->ShowInFileManager();
    QCOMPARE(shell_.shown.size(), 1);
    QCOMPARE(shell_.shown[0].first, data_->path());
    QCOMPARE(shell_.shown[0].second, QStringList{zip});

    // In a folder in the archive too.
    NavigateAndWait(VfsPath{zip, QStringLiteral("第1話")});
    Select({0});
    QVERIFY(!Action("action_global_move_to_trash")->isEnabled());
    QVERIFY(!Action("action_global_paste")->isEnabled());
}

void TestFileActions::inArchive_selectionChanged_doesNotLookAtTheArchiveAgain()
{
    // Whether the location is an archive is looked up on the disk once per
    // location, not at every change of the selection: on a slow network
    // drive, or one gone to sleep, each would make the window wait. Seen
    // here as the archive deleted meanwhile (it can be, while open).
    const QString zip = WriteArchive();
    NavigateAndWait(VfsPath{zip, QString()});
    Select({1});
    QVERIFY(!Action("action_global_cut")->isEnabled());
    QVERIFY(QFile::remove(zip));
    Select({2});
    QVERIFY(!Action("action_global_cut")->isEnabled());
    QVERIFY(!Action("action_global_open_externally")->isEnabled());
}

void TestFileActions::inArchive_operations_leaveTheArchiveAlone()
{
    // Called directly, past the disabled actions: still nothing happens to
    // the archive, which is the file of everything in it.
    const QString zip = WriteArchive();
    NavigateAndWait(VfsPath{zip, QString()});
    Select({1, 2});
    actions_->DeleteSelected();
    actions_->OpenExternally();
    actions_->CutSelected();
    QVERIFY(ui_.confirmations.isEmpty());
    QVERIFY(shell_.deleted.isEmpty() && shell_.trashed.isEmpty());
    QVERIFY(shell_.opened.isEmpty());
    QVERIFY(clipboard_.files.paths.isEmpty());
    QVERIFY(QFileInfo::exists(zip));
}

void TestFileActions::inArchive_copyImage_putsTheDecodedImageOnTheClipboard()
{
    const QString zip = WriteArchive();
    NavigateAndWait(VfsPath{zip, QString()});
    Select({2});  // 002.png
    actions_->CopyImage();
    QTRY_VERIFY(!ui_.clipboard.isNull());
    QCOMPARE(ui_.clipboard.size(), QSize(64, 48));
}

void TestFileActions::previewMode_pageInArchive_cannotBeDeleted()
{
    const QString zip = WriteArchive();
    NavigateAndWait(VfsPath{zip, QString()});
    actions_->SetPreviewMode(true);
    actions_->SetPreviewPage(NodeNamed(QStringLiteral("001.png")));
    QVERIFY(Action("action_global_show_in_explorer")->isEnabled());
    QVERIFY(Action("action_global_copy_image")->isEnabled());
    QVERIFY(!Action("action_global_move_to_trash")->isEnabled());
    actions_->DeleteSelected();
    QVERIFY(ui_.confirmations.isEmpty());
    QVERIFY(QFileInfo::exists(zip));
    actions_->ShowInFileManager();
    QCOMPARE(shell_.shown.size(), 1);
    QCOMPARE(shell_.shown[0].first, data_->path());
    QCOMPARE(shell_.shown[0].second, QStringList{zip});
}

void TestFileActions::archive_inItsFolder_isAFileLikeAnother()
{
    // The archive itself, in the folder it is in: deleted, copied and
    // renamed as any file.
    const QString zip = WriteArchive();
    NavigateAndWait();
    int row = -1;
    const QList<VfsNode> items = navigator_->GetItems();
    for (qsizetype i = 0; i < items.size(); ++i) {
        if (items[i].name == QStringLiteral("第2卷.zip")) {
            row = static_cast<int>(i);
        }
    }
    QVERIFY(row >= 0);
    Select({row});
    for (const char* name :
         {"action_global_open_externally", "action_global_rename", "action_global_cut",
          "action_global_copy", "action_global_move_to_trash"}) {
        QVERIFY2(Action(name)->isEnabled(), name);
    }
    QVERIFY(!Action("action_global_copy_image")->isEnabled());
}

void TestFileActions::copyImage_currentImage_putsTheDecodedImageOnTheClipboard()
{
    NavigateAndWait();
    Select({1});  // 01.png
    QSignalSpy status(actions_.get(), &FileActions::StatusMessage);
    actions_->CopyImage();
    QTRY_VERIFY(!ui_.clipboard.isNull());
    QCOMPARE(ui_.clipboard.size(), QSize(64, 48));
    QVERIFY(!status.isEmpty());
    QVERIFY2(status.last().first().toString().contains(QLatin1String("01.png")),
             qPrintable(status.last().first().toString()));
}

void TestFileActions::copyImage_brokenImage_saysWhyInTheStatusBar()
{
    NavigateAndWait();
    Select({13});  // broken.jpg
    QSignalSpy status(actions_.get(), &FileActions::StatusMessage);
    actions_->CopyImage();
    QTRY_VERIFY(!status.isEmpty() &&
                status.last().first().toString().startsWith(QLatin1String("Cannot copy")));
    QVERIFY(ui_.clipboard.isNull());
}

void TestFileActions::copyImage_readThrows_saysWhyInTheStatusBar()
{
    // Reading it throws (M22-R1: running out of memory): told as a failure,
    // not "Copying…" with no outcome (docs/milestones/M24-core-fixes.md).
    NavigateAndWait();
    Select({1});  // 01.png
    backend_.throw_on_read = true;
    const auto reset = qScopeGuard([this] { backend_.throw_on_read = false; });
    QSignalSpy status(actions_.get(), &FileActions::StatusMessage);
    actions_->CopyImage();
    QTRY_VERIFY(!status.isEmpty() &&
                status.last().first().toString().startsWith(QLatin1String("Cannot copy")));
    QVERIFY(ui_.clipboard.isNull());
}

void TestFileActions::copyImage_copying_isToldAsGoingOn()
{
    // "Copying…" goes on until its outcome: the window shows that in its
    // place (docs/milestones/M9.5-keyboard.md, 提示).
    NavigateAndWait();
    Select({1});  // 01.png
    QSignalSpy progress(actions_.get(), &FileActions::ProgressMessage);
    QSignalSpy status(actions_.get(), &FileActions::StatusMessage);
    actions_->CopyImage();
    QCOMPARE(progress.count(), 1);
    QCOMPARE(progress.first().first().toString(), QStringLiteral("Copying \"01.png\"…"));
    QTRY_VERIFY(!status.isEmpty());
    QCOMPARE(status.count(), 1);
    QCOMPARE(status.first().first().toString(), QStringLiteral("Copied \"01.png\""));
}

void TestFileActions::copyImage_currentNotSelected_isDisabled()
{
    NavigateAndWait();
    Select({1});
    List()->selectionModel()->select(List()->model()->index(1, 0), QItemSelectionModel::Deselect);
    QCOMPARE(panel_->GetCurrentNode()->name, QStringLiteral("01.png"));  // still current
    QVERIFY(!Action("action_global_copy_image")->isEnabled());
}

void TestFileActions::openExternally_moreThanTen_asksFirst()
{
    NavigateAndWait();
    Select({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11});
    ui_.answer = false;
    actions_->OpenExternally();
    QCOMPARE(ui_.open_many_asked, 11);
    QVERIFY(shell_.opened.isEmpty());
    ui_.answer = true;
    actions_->OpenExternally();
    QCOMPARE(shell_.opened.size(), 11);
    // Ten or fewer: not asked.
    ui_.open_many_asked = 0;
    Select({1, 2});
    actions_->OpenExternally();
    QCOMPARE(ui_.open_many_asked, 0);
    QCOMPARE(shell_.opened.size(), 13);
}

void TestFileActions::openExternally_programs_startsTheFirst()
{
    // docs/milestones/M30-startup-history.md, 設計重點 4.1: the first of the
    // list; none, the system's (as before).
    settings_->SetExternalPrograms({{QStringLiteral("Viewer"), QStringLiteral("C:/viewer.exe")},
                                    {QStringLiteral("Editor"), QStringLiteral("C:/editor.exe")}});
    NavigateAndWait();
    Select({1});
    actions_->OpenExternally();
    QCOMPARE(shell_.started.size(), 1);
    QCOMPARE(shell_.started.first().first, QStringLiteral("C:/viewer.exe"));
    QVERIFY(shell_.opened.isEmpty());
    settings_->SetExternalPrograms({});
    actions_->OpenExternally();
    QCOMPARE(shell_.opened.size(), 1);
}

void TestFileActions::openExternally_programCannotStart_saysItIsTheProgram()
{
    // The program cannot be started (moved, its path mistyped): the status bar
    // says it is the program, not the file (M31.5, ST-08).
    settings_->SetExternalPrograms({{QStringLiteral("Viewer"), QStringLiteral("C:/viewer.exe")}});
    shell_.failing.insert(QStringLiteral("C:/viewer.exe"));
    NavigateAndWait();
    Select({1});
    QSignalSpy messages(actions_.get(), &FileActions::StatusMessage);
    actions_->OpenExternally();
    QCOMPARE(messages.count(), 1);
    QCOMPARE(messages.first().first().toString(),
             QStringLiteral("Cannot start the external program \"viewer.exe\""));
    shell_.failing.clear();
}

void TestFileActions::openWithMenu_listsTheProgramsThenTheSystems()
{
    // 設計重點 4.2: each program by its name (an ampersand as it is), then
    // the system's.
    settings_->SetExternalPrograms({{QStringLiteral("Viewer"), QStringLiteral("C:/viewer.exe")},
                                    {QStringLiteral("R&D Tool"), QStringLiteral("C:/rd.exe")}});
    QMenu* menu = actions_->GetOpenWithMenu();
    QVERIFY(menu != nullptr);
    QCOMPARE(menu->objectName(), QStringLiteral("menuOpenWith"));
    QCOMPARE(menu->title(), QStringLiteral("Open Wit&h"));
    emit menu->aboutToShow();
    QStringList texts;
    for (const QAction* action : menu->actions()) {
        texts << (action->isSeparator() ? QStringLiteral("-") : action->text());
    }
    QCOMPARE(texts, (QStringList{QStringLiteral("Viewer"), QStringLiteral("R&&D Tool"),
                                 QStringLiteral("-"), QStringLiteral("&System Default Program")}));
    // None: the system's alone.
    settings_->SetExternalPrograms({});
    emit menu->aboutToShow();
    QCOMPARE(menu->actions().size(), 1);
    QCOMPARE(menu->actions().first()->text(), QStringLiteral("&System Default Program"));
}

void TestFileActions::openWithMenu_programOrTheSystems_opensWithIt()
{
    settings_->SetExternalPrograms({{QStringLiteral("Viewer"), QStringLiteral("C:/viewer.exe")},
                                    {QStringLiteral("Editor"), QStringLiteral("C:/editor.exe")}});
    NavigateAndWait();
    Select({1, 2});
    QMenu* menu = actions_->GetOpenWithMenu();
    emit menu->aboutToShow();
    menu->actions().at(1)->trigger();    // Editor
    QCOMPARE(shell_.started.size(), 2);  // a start each
    QCOMPARE(shell_.started.first().first, QStringLiteral("C:/editor.exe"));
    QVERIFY(shell_.opened.isEmpty());
    menu->actions().constLast()->trigger();  // the system's
    QCOMPARE(shell_.opened.size(), 2);
    QCOMPARE(shell_.started.size(), 2);
}

void TestFileActions::openWithMenu_enabled_asOpenWithExternalProgram()
{
    QAction* menu = actions_->GetOpenWithMenu()->menuAction();
    NavigateAndWait();
    Select({1});
    QVERIFY(menu->isEnabled());
    Select({});
    QVERIFY(!menu->isEnabled());
    // Not on the page of the preview mode (as Open with External Program).
    Select({1});
    actions_->SetPreviewMode(true);
    QVERIFY(!menu->isEnabled());
    actions_->SetPreviewMode(false);
    QVERIFY(menu->isEnabled());
}

#ifdef Q_OS_WIN
void TestFileActions::openExternally_batchFile_saysWhyAndStartsNothing()
{
    // docs/milestones/M24-core-fixes.md, 安全性的修正 2.
    WriteFile(Other(QStringLiteral("run.cmd")), "@echo off");
    settings_->SetExternalPrograms({{QStringLiteral("run"), Other(QStringLiteral("run.cmd"))}});
    NavigateAndWait();
    Select({1});
    QSignalSpy status(actions_.get(), &FileActions::StatusMessage);
    actions_->OpenExternally();
    QVERIFY(shell_.started.isEmpty());
    QCOMPARE(status.size(), 1);
    QVERIFY2(status[0][0].toString().contains(QLatin1String(".bat, .cmd")),
             qPrintable(status[0][0].toString()));
}
#endif

void TestFileActions::showInFileManager_givesTheFolderAndTheSelectedItems()
{
    NavigateAndWait();
    Select({1, 3});
    actions_->ShowInFileManager();
    Select({});
    actions_->ShowInFileManager();
    QCOMPARE(shell_.shown.size(), 1);
    QCOMPARE(shell_.shown[0].first, data_->path());
    QCOMPARE(shell_.shown[0].second,
             (QStringList{Data(QStringLiteral("01.png")), Data(QStringLiteral("03.png"))}));
    // Nothing selected: the folder itself, opened (M31.5, 現況 2.5).
    QCOMPARE(shell_.opened, QStringList{data_->path()});
}

void TestFileActions::moveInto_aFolderShown_movesThemThereAndSelectsIt()
{
    // M18.3: items dragged onto a folder of the thumbnails go in, as
    // pasting what was cut; then the folder is selected.
    NavigateAndWait();
    MoveIntoAndWait({QStringLiteral("01.png"), QStringLiteral("02.png")}, QStringLiteral("Vol 1"));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/01.png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/02.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("02.png"))));
    QTRY_COMPARE(SelectedNames(), QStringList{QStringLiteral("Vol 1")});
    QCOMPARE(ui_.progress_titles, QStringList{QStringLiteral("Moving")});
    QVERIFY(ui_.move_conflicts.isEmpty());
    QVERIFY(ui_.conflicts.isEmpty());
}

void TestFileActions::moveInto_aFolderNotShown_theItemAfterSelectedTheFoldersTold()
{
    // docs/milestones/M28.5-left-bar.md, 設計重點 9.4: into a folder not
    // shown (the folder tree's): gone from here, the item after them
    // selected, as when deleted; the folders changed told (the tree lists
    // them again, 設計重點 5.5).
    NavigateAndWait();
    Select({3, 4});  // 03.png, 04.png
    QSignalSpy changed(actions_.get(), &FileActions::FoldersChanged);
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    actions_->MoveInto({VfsPath{Data(QStringLiteral("03.png")), QString()},
                        VfsPath{Data(QStringLiteral("04.png")), QString()}},
                       VfsPath{Other(QStringLiteral("第1卷")), QString()});
    QVERIFY(ready.wait());
    QVERIFY(QFileInfo::exists(Other(QStringLiteral("第1卷/03.png"))));
    QVERIFY(QFileInfo::exists(Other(QStringLiteral("第1卷/04.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("03.png"))));
    QTRY_COMPARE(SelectedNames(), QStringList{QStringLiteral("05.png")});
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.at(0).at(0).toStringList(),
             (QStringList{Other(QStringLiteral("第1卷")), data_->path()}));
}

void TestFileActions::moveInto_nameTaken_asksAsMovingAndFollowsTheAnswer()
{
    // As pasting, said as moving (the dialog's words); keeping both.
    WriteFile(Data(QStringLiteral("Vol 1/01.png")), "there");
    NavigateAndWait();
    ui_.conflict_answers = {ConflictChoice::KeepBoth};
    MoveIntoAndWait({QStringLiteral("01.png")}, QStringLiteral("Vol 1"));
    QCOMPARE(ui_.move_conflicts.size(), qsizetype(1));
    QCOMPARE(ui_.move_conflicts.at(0).first, QStringLiteral("01.png"));
    QVERIFY(ui_.conflicts.isEmpty());  // not the paste's
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/01.png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/01 (2).png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("01.png"))));
}

void TestFileActions::moveInto_undo_movesThemBack()
{
    NavigateAndWait();
    MoveIntoAndWait({QStringLiteral("03.png")}, QStringLiteral("Vol 1"));
    QCOMPARE(Action("action_global_undo")->text(), QStringLiteral("&Undo Move"));
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("03.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1/03.png"))));
}

void TestFileActions::moveInto_itemsInAnArchive_movesNothing()
{
    // They cannot be moved; nor into a folder in an archive.
    NavigateAndWait();
    const QString archive = WriteArchive();
    actions_->MoveInto({VfsPath{archive, QStringLiteral("001.png")}},
                       VfsPath{Data(QStringLiteral("Vol 1")), QString()});
    actions_->MoveInto({VfsPath{Data(QStringLiteral("04.png")), QString()}},
                       VfsPath{archive, QStringLiteral("sub")});
    QVERIFY(!actions_->IsBusy());
    QVERIFY(ui_.progress_titles.isEmpty());
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("04.png"))));
}

void TestFileActions::moveInto_whileAnotherRuns_movesNothing()
{
    // One file operation at a time (the thumbnails do not take the drag
    // then, SetMoveEnabled()).
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    NavigateAndWait();
    bool tried = false;
    ui_.on_progress = [this, &tried](FileJob& /*job*/) {
        tried = true;
        actions_->MoveInto({VfsPath{Data(QStringLiteral("05.png")), QString()}},
                           VfsPath{Data(QStringLiteral("Vol 1")), QString()});
    };
    PasteAndWait();
    QVERIFY(tried);
    QCOMPARE(ui_.progress_titles, QStringList{QStringLiteral("Copying")});
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("05.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1/05.png"))));
}

void TestFileActions::moveInto_itemsCutBefore_theClipboardIsEmptied()
{
    // Cut, then dragged into a folder: moved, they cannot be pasted any more
    // (as after pasting them; review of M18.3).
    NavigateAndWait();
    PutOnClipboard({Data(QStringLiteral("06.png"))}, true);
    MoveIntoAndWait({QStringLiteral("06.png")}, QStringLiteral("Vol 1"));
    QVERIFY(clipboard_.files.paths.isEmpty());
    // What else is cut stays.
    PutOnClipboard({Data(QStringLiteral("07.png"))}, true);
    MoveIntoAndWait({QStringLiteral("08.png")}, QStringLiteral("Vol 1"));
    QCOMPARE(clipboard_.files.paths, QStringList{Data(QStringLiteral("07.png"))});
}

#ifdef Q_OS_WIN
void TestFileActions::rename_folderWhileAnArchiveInItIsOpened_renamesIt()
{
    // A cover's listing of an archive in the folder (a compressed TAR, which
    // is decompressed to be listed) has it open when the rename starts:
    // asked to stop, it closes the archive, and the rename is tried again
    // (docs/milestones/M25-fixes-and-release.md, M24-R5).
    QList<test::LibarchiveEntry> entries;
    for (int i = 0; i < 20; ++i) {
        entries.append(test::LibarchiveEntry{.raw_name = QByteArray::number(i) + ".png",
                                             .data = QByteArray(100, char('a' + i))});
    }
    const QString tar = Data(QStringLiteral("Vol 1/pages.tar.gz"));
    WriteFile(tar, test::WriteLibarchive(test::LibarchiveFormat::TarGzip, entries));
    NavigateAndWait();
    QSemaphore listing;
    std::thread cover([this, tar, &listing] {
        bool first = true;
        archives_.ListNames(VfsPath{tar, QString()}, [&] {
            if (first) {
                first = false;
                listing.release();
                // Open until the rename holds it off (at most 10 s without
                // that: it would not end otherwise).
                const QDeadlineTimer deadline(10'000);
                while (!archives_.IsHeldOff(tar) && !deadline.hasExpired()) {
                    QThread::yieldCurrentThread();
                }
            }
            return false;
        });
    });
    const auto join = qScopeGuard([&cover] { cover.join(); });
    QVERIFY(listing.tryAcquire(1, 10'000));
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    Select({0});  // Vol 1
    Action("action_global_rename")->trigger();
    QLineEdit* editor = panel_->findChild<QLineEdit*>(QStringLiteral("nameEdit"));
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("Vol 2"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_VERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 2/pages.tar.gz"))) ||
                !ui_.rename_failures.isEmpty());
    QVERIFY2(ui_.rename_failures.isEmpty(), qPrintable(ui_.rename_failures.value(0).second));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
}
#endif

void TestFileActions::delete_folderWithAnArchive_holdsItOffUntilDone()
{
    // While an operation moves a folder to the trash, the covers cannot open
    // the archives in it (docs/milestones/M25-fixes-and-release.md, M24-R5);
    // once it is done they can, and the window is told.
    shell_.trash_folder = Trash();
    const QString zip = Data(QStringLiteral("Vol 1/a.zip"));
    WriteFile(zip, test::WriteZip({test::ZipEntry{.name = "1.png", .data = "1"}}));
    NavigateAndWait();
    std::optional<VfsError> while_deleting;
    shell_.on_trash = [this, &while_deleting, zip] {
        while_deleting = archives_.List(VfsPath{zip, QString()}).error;
    };
    QSignalSpy ended(actions_.get(), &FileActions::HoldEnded);
    // Once the folder is being listed again: the covers held off are asked
    // for with its items, not the items gone (code review).
    bool listing_when_ended = false;
    QObject::connect(actions_.get(), &FileActions::HoldEnded, actions_.get(),
                     [this, &listing_when_ended] { listing_when_ended = navigator_->IsListing(); });
    Select({0});  // Vol 1
    DeleteAndWait();
    shell_.on_trash = {};
    QVERIFY(listing_when_ended);
    QVERIFY(while_deleting.has_value());
    QCOMPARE(while_deleting->kind, VfsError::Kind::Busy);
    QCOMPARE(ended.count(), 1);
    QVERIFY(!archives_.IsHeldOff(zip));
    QCOMPARE(shell_.trashed, QStringList{Data(QStringLiteral("Vol 1"))});
}

void TestFileActions::failuresText_accessDenied_saysWhyOnWindows()
{
    // docs/milestones/M25-fixes-and-release.md: once, after the items.
    const QList<FileOperationFailure> others{
        {Data(QStringLiteral("01.png")), QStringLiteral("cannot move")}};
    QVERIFY(!FileActions::FailuresText(others).contains(FileActions::AccessHint()) ||
            FileActions::AccessHint().isEmpty());
#ifdef Q_OS_WIN
    QVERIFY(!FileActions::AccessHint().isEmpty());
    const QString denied = qt_error_string(ERROR_ACCESS_DENIED);
    const QList<FileOperationFailure> failures{{Data(QStringLiteral("01.png")), denied},
                                               {Data(QStringLiteral("02.png")), denied}};
    const QString text = FileActions::FailuresText(failures);
    QVERIFY(text.endsWith(FileActions::AccessHint()));
    QCOMPARE(text.count(FileActions::AccessHint()), 1);
    QVERIFY(FileActions::WithAccessHint(denied).endsWith(FileActions::AccessHint()));
    QCOMPARE(FileActions::WithAccessHint(QStringLiteral("cannot move")),
             QStringLiteral("cannot move"));
    // A new folder: nothing can be open in it (code review).
    QVERIFY(!FileActions::ProtectionHint().isEmpty());
    QVERIFY(!FileActions::ProtectionHint().contains(QLatin1String("open in a program")));
    QVERIFY(FileActions::WithAccessHint(denied, true).endsWith(FileActions::ProtectionHint()));
#else
    QVERIFY(FileActions::AccessHint().isEmpty());
    QVERIFY(FileActions::ProtectionHint().isEmpty());
#endif
}

#ifdef Q_OS_WIN
void TestFileActions::rename_folderWithAFileOpen_saysWhyAccessIsDenied()
{
    // Windows does not rename a folder with a file in it open: "access
    // denied", and why it may be.
    QFile file(Data(QStringLiteral("Vol 1/open.png")));
    QVERIFY(file.open(QIODevice::WriteOnly));
    NavigateAndWait();
    window_->show();
    QVERIFY(QTest::qWaitForWindowActive(window_.get()));
    Select({0});  // Vol 1
    Action("action_global_rename")->trigger();
    QLineEdit* editor = panel_->findChild<QLineEdit*>(QStringLiteral("nameEdit"));
    QVERIFY(editor != nullptr);
    QTRY_VERIFY(editor->hasFocus());
    editor->selectAll();
    QTest::keyClicks(editor, QStringLiteral("Vol 2"));
    QTest::keyClick(editor, Qt::Key_Return);
    QTRY_COMPARE(ui_.rename_failures.size(), 1);
    const QString reason = ui_.rename_failures[0].second;
    QVERIFY2(reason.contains(qt_error_string(ERROR_ACCESS_DENIED).trimmed()), qPrintable(reason));
    QVERIFY(!FileActions::AccessHint().isEmpty());
    QVERIFY2(reason.endsWith(FileActions::AccessHint()), qPrintable(reason));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
}
#endif

void TestFileActions::dialogUi_namesLikeHtml_shownAsWritten()
{
    // Names in folders and archives can look like rich text: every message
    // shows them as written (docs/milestones/M31-bug-fixes.md).
    DialogFileActionsUi ui(nullptr);
    const QString name = QStringLiteral("<b>連載</b>");
    const QList<FileOperationFailure> failures{
        {QStringLiteral("D:/漫畫/<b>連載</b>"), QStringLiteral("<i>denied</i>")}};
    VfsNode node;
    node.path = VfsPath{QStringLiteral("D:/漫畫/<b>連載</b>"), QString()};
    node.name = name;
    node.kind = NodeKind::Folder;
    bool dont_ask_again = false;
    const QList<std::pair<const char*, std::function<void()>>> shows{
        {"ConfirmDelete", [&] { ui.ConfirmDelete({node}, false, &dont_ask_again); }},
        {"ConfirmDelete for good", [&] { ui.ConfirmDelete({node}, true, &dont_ask_again); }},
        {"ShowDeleteFailures", [&] { ui.ShowDeleteFailures(failures, true); }},
        {"ShowRenameFailure", [&] { ui.ShowRenameFailure(name, QStringLiteral("<i>denied</i>")); }},
        {"ShowCannotPaste", [&] { ui.ShowCannotPaste(name); }},
        {"ShowCannotMove", [&] { ui.ShowCannotMove(name); }},
        {"ShowPasteFailures", [&] { ui.ShowPasteFailures(failures, false); }},
        {"ShowCannotUndo", [&] { ui.ShowCannotUndo(name); }},
        {"ShowUndoFailures", [&] { ui.ShowUndoFailures(failures, false); }},
        {"ShowUndoFailures, nothing undone", [&] { ui.ShowUndoFailures(failures, true); }},
        {"ShowCannotRedo", [&] { ui.ShowCannotRedo(name); }},
        {"ShowRedoFailures", [&] { ui.ShowRedoFailures(failures, false); }},
        {"ShowRedoFailures, nothing redone", [&] { ui.ShowRedoFailures(failures, true); }},
    };
    for (const auto& [which, show] : shows) {
        // It waits in a loop of its own: looked at and closed from there.
        Qt::TextFormat format = Qt::AutoText;
        QTimer closer;
        closer.setInterval(10);
        QObject::connect(&closer, &QTimer::timeout, [&format, &closer] {
            auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget());
            if (box == nullptr) {
                return;
            }
            closer.stop();
            format = box->textFormat();
            box->reject();
        });
        closer.start();
        show();
        QVERIFY2(format == Qt::PlainText, which);
    }
}

void TestFileActions::redo_delete_selectsTheItemAfterIt()
{
    // As deleting (docs/milestones/M31-bug-fixes.md): not the folder's first
    // item, which a Delete then would delete.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    Select({6});  // 06.png
    DeleteAndWait();
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("07.png")});
    UndoAndWait();
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("06.png")});
    RedoAndWait();
    QTRY_COMPARE(SelectedNames(), QStringList{QStringLiteral("07.png")});
}

void TestFileActions::redo_moveIntoAFolderShown_selectsThatFolder()
{
    // As dragging there (docs/milestones/M31-bug-fixes.md). Not the first
    // item, which was selected instead.
    shell_.trash_folder = Trash();
    QVERIFY(QDir().mkpath(Data(QStringLiteral("Vol 2"))));
    NavigateAndWait();
    MoveIntoAndWait({QStringLiteral("03.png")}, QStringLiteral("Vol 2"));
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("Vol 2")});
    UndoAndWait();
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("03.png")});
    RedoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 2/03.png"))));
    QTRY_COMPARE(SelectedNames(), QStringList{QStringLiteral("Vol 2")});
}

void TestFileActions::undo_paste_selectsTheItemAfterTheCopies()
{
    // The copies gone, as deleted (docs/milestones/M31-bug-fixes.md).
    shell_.trash_folder = Trash();
    NavigateAndWait();
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    PasteAndWait();
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("a.png")});
    UndoAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("a.png"))));
    QTRY_COMPARE(SelectedNames(), QStringList{QStringLiteral("broken.jpg")});
}

void TestFileActions::deleteItem_elsewhere_theFolderShownNotListedAgain()
{
    // As moving between other folders (M28.5-19; docs/milestones/
    // M31-bug-fixes.md): an item deleted elsewhere (the folder tree's) lists
    // the folder shown not again, its selection kept.
    NavigateAndWait();
    Select({2});  // 02.png
    QSignalSpy ready(navigator_.get(), &ContentNavigator::ItemsReady);
    VfsNode item;
    item.path = VfsPath{Other(QStringLiteral("第1卷")), QString()};
    item.name = QStringLiteral("第1卷");
    item.kind = NodeKind::Folder;
    actions_->DeleteItem(item);
    QTRY_VERIFY(!QFileInfo::exists(Other(QStringLiteral("第1卷"))));
    QTRY_VERIFY(!actions_->IsBusy());  // a listing again would have started by then
    QTRY_VERIFY(!navigator_->IsListing());
    QCOMPARE(ready.count(), 0);
    QCOMPARE(SelectedNames(), QStringList{QStringLiteral("02.png")});
}

void TestFileActions::delete_folderAndAnItemInItSelected_theItemLeftOut()
{
    // In the results of a search of the subfolders (docs/milestones/
    // M31-bug-fixes.md): deleted with its folder, not on its own; asked about
    // as one, and undone, all is back.
    shell_.trash_folder = Trash();
    shell_.restore_makes_folders = true;
    const QByteArray png = ReadTestImage(QStringLiteral("png/rgb.png"));
    WriteFile(Data(QStringLiteral("Vol 1/特典_01.png")), png);
    WriteFile(Data(QStringLiteral("Vol 1/002.png")), png);
    NavigateAndWait();
    SubfolderSearch search(*vfs_);
    panel_->SetSubfolderSearch(&search);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("1"));
    QVERIFY(finished.wait());
    panel_->SelectItems({Data(QStringLiteral("Vol 1")), Data(QStringLiteral("Vol 1/特典_01.png"))});
    QCOMPARE(SelectedNames(),
             (QStringList{QStringLiteral("Vol 1"), QStringLiteral("特典_01.png")}));
    actions_->DeleteSelected();
    QTRY_VERIFY(!QFileInfo::exists(Data(QStringLiteral("Vol 1"))));
    QTRY_VERIFY(!actions_->IsBusy());
    QCOMPARE(ui_.confirmations, (QList<std::pair<int, bool>>{{1, false}}));
    Action("action_global_undo")->trigger();
    QTRY_VERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/002.png"))));
    QTRY_VERIFY(!actions_->IsBusy());
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("Vol 1/特典_01.png"))));
    panel_->CloseSearch();  // before the search goes
}

void TestFileActions::undo_nothingUndone_takenOffWhenAskedTheOneBeforeNext()
{
    // A paste where the copy cannot go to the trash (no Recycle Bin there):
    // offered to take it off the list; taken off, what was done before it
    // is undone next (docs/milestones/M31-bug-fixes.md). The copy stays.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    RenameAndWait(1, QStringLiteral("x.png"));  // 01.png
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    PasteAndWait();
    shell_.failing.insert(Data(QStringLiteral("a.png")));
    ui_.take_off = true;
    UndoAndWait();
    QCOMPARE(ui_.undo_failures.size(), 1);
    QCOMPARE(ui_.offered_to_take_off, QList<bool>{true});
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("a.png"))));
    UndoAndWait();
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("01.png"))));
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("x.png"))));
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("a.png"))));
}

void TestFileActions::undo_nothingUndoneKept_triedAgain()
{
    // Not taken off (OK): tried again by the next Ctrl+Z, as before.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    PutOnClipboard({Other(QStringLiteral("a.png"))}, false);
    PasteAndWait();
    shell_.failing.insert(Data(QStringLiteral("a.png")));
    UndoAndWait();
    QCOMPARE(ui_.offered_to_take_off, QList<bool>{true});
    shell_.failing.clear();
    UndoAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("a.png"))));
}

void TestFileActions::undo_partlyUndone_notOffered()
{
    // Something undone: what is left stays, as before (docs/milestones/
    // M31-bug-fixes.md).
    shell_.trash_folder = Trash();
    NavigateAndWait();
    PutOnClipboard({Other(QStringLiteral("a.png")), Other(QStringLiteral("第1卷"))}, false);
    PasteAndWait();
    shell_.failing.insert(Data(QStringLiteral("a.png")));
    ui_.take_off = true;
    UndoAndWait();
    QCOMPARE(ui_.offered_to_take_off, QList<bool>{false});
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("第1卷"))));
    shell_.failing.clear();
    UndoAndWait();
    QVERIFY(!QFileInfo::exists(Data(QStringLiteral("a.png"))));
}

void TestFileActions::redo_nothingRedone_takenOffWhenAsked()
{
    // The same for redoing (docs/milestones/M31-bug-fixes.md): a deletion
    // whose item cannot go to the trash again.
    shell_.trash_folder = Trash();
    NavigateAndWait();
    Select({5});  // 05.png
    DeleteAndWait();
    UndoAndWait();
    QVERIFY(Action("action_global_redo")->isEnabled());
    shell_.failing.insert(Data(QStringLiteral("05.png")));
    ui_.take_off = true;
    RedoAndWait();
    QCOMPARE(ui_.redo_failures.size(), 1);
    QCOMPARE(ui_.offered_to_take_off, QList<bool>{true});
    QVERIFY(QFileInfo::exists(Data(QStringLiteral("05.png"))));
    QTRY_VERIFY(!Action("action_global_redo")->isEnabled());
}

void TestFileActions::showInFileManager_resultsInSubfolders_theCurrentItemsFolder()
{
    // The results of a search of the subfolders are of other folders (docs/
    // milestones/M31-bug-fixes.md): the current item's folder, with those
    // selected there; an archive in a subfolder, in its folder.
    const QByteArray png = ReadTestImage(QStringLiteral("png/rgb.png"));
    WriteFile(Data(QStringLiteral("Vol 1/特典_01.png")), png);
    WriteFile(Data(QStringLiteral("Vol 1/特典_02.png")), png);
    WriteFile(Data(QStringLiteral("Vol 1/特典.zip")),
              test::WriteZip({test::ZipEntry{.name = "特典_03.png", .data = png}}));
    NavigateAndWait();
    SubfolderSearch search(*vfs_);
    panel_->SetSubfolderSearch(&search);
    QSignalSpy finished(&search, &SubfolderSearch::Finished);
    panel_->SetSearchOptions(SearchOptions{true, SearchKind::All});
    panel_->OpenSearch();
    panel_->SetFilterText(QStringLiteral("特典"));
    QVERIFY(finished.wait());
    panel_->SelectItems(
        QList<VfsPath>{VfsPath{Data(QStringLiteral("Vol 1/特典_02.png")), QString()},
                       VfsPath{Data(QStringLiteral("Vol 1/特典_01.png")), QString()}});
    actions_->ShowInFileManager();
    QCOMPARE(shell_.shown.size(), 1);
    QCOMPARE(shell_.shown[0].first, Data(QStringLiteral("Vol 1")));
    QCOMPARE(shell_.shown[0].second, (QStringList{Data(QStringLiteral("Vol 1/特典_01.png")),
                                                  Data(QStringLiteral("Vol 1/特典_02.png"))}));
    panel_->SelectItems(QStringList{Data(QStringLiteral("Vol 1/特典.zip"))});
    actions_->ShowInFileManager();
    QCOMPARE(shell_.shown.size(), 2);
    QCOMPARE(shell_.shown[1].first, Data(QStringLiteral("Vol 1")));
    QCOMPARE(shell_.shown[1].second, QStringList{Data(QStringLiteral("Vol 1/特典.zip"))});
    panel_->CloseSearch();  // before the search goes
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestFileActions)
#include "test_FileActions.moc"
