#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>

#include <functional>
#include <map>
#include <optional>
#include <utility>

#include "core/FileJob.h"
#include "core/FileOperations.h"
#include "core/FileTransfer.h"
#include "core/KeyAction.h"
#include "core/UndoHistory.h"
#include "diagnostics/LoadError.h"
#include "ui/FileClipboard.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

class QAction;
class QWidget;

namespace tsuzuku {

class ContentNavigator;
class ImageLoader;
class KeyboardShortcutManager;
class Settings;
class TaskScheduler;
class ThumbnailPanel;

// What the file actions ask the user and where they put images: dialogs and
// the system clipboard in the program (DialogFileActionsUi), a fake in the
// tests, which then neither wait on a dialog nor replace what is on the
// clipboard.
class IFileActionsUi {
public:
    virtual ~IFileActionsUi() = default;

    // Before deleting items (docs/milestones/M6-thumbnail-mode.md, 圖 5):
    // moving them to the trash, or deleting them for good. dont_ask_again is
    // set when the user ticked "Do not ask again", offered for the trash only.
    virtual bool ConfirmDelete(const QList<VfsNode>& items, bool for_good,
                               bool* dont_ask_again) = 0;
    // The items that could not be deleted, and why.
    virtual void ShowDeleteFailures(const QList<FileOperationFailure>& failures, bool for_good) = 0;
    // Before opening many items with other programs at once.
    virtual bool ConfirmOpenMany(int count) = 0;
    virtual void SetClipboardImage(const QImage& image) = 0;
    // Why the item called name keeps its name (rename).
    virtual void ShowRenameFailure(const QString& name, const QString& reason) = 0;
    // An item to paste has the name of an item in the folder (docs/
    // milestones/M6.5-file-management.md, 圖 5): what to do with it. others:
    // how many such items come after it; for_all is set when the answer is
    // for them too. Nothing: stop pasting.
    virtual std::optional<ConflictChoice> AskConflict(const TransferItem& item, int others,
                                                      bool* for_all) = 0;
    // A long file operation, job, started: shows its progress after a moment
    // (圖 4) until it finishes, and cancels it when the user asks. title: what
    // it does; doing: what is done to the item being handled, with %1 for it.
    virtual void ShowProgress(FileJob& job, const QString& title, const QString& doing) = 0;
    // Why nothing was pasted.
    virtual void ShowCannotPaste(const QString& reason) = 0;
    // The items that could not be pasted (moved, or copied), and why.
    virtual void ShowPasteFailures(const QList<FileOperationFailure>& failures, bool move) = 0;
    // Why the last operation cannot be undone; it is taken off the list.
    virtual void ShowCannotUndo(const QString& reason) = 0;
    // The items that could not be put back, and why.
    virtual void ShowUndoFailures(const QList<FileOperationFailure>& failures) = 0;
};

// The message boxes, over parent, and the system clipboard.
class DialogFileActionsUi : public IFileActionsUi {
public:
    explicit DialogFileActionsUi(QWidget* parent) : parent_(parent) {}

    bool ConfirmDelete(const QList<VfsNode>& items, bool for_good, bool* dont_ask_again) override;
    void ShowDeleteFailures(const QList<FileOperationFailure>& failures, bool for_good) override;
    bool ConfirmOpenMany(int count) override;
    void SetClipboardImage(const QImage& image) override;
    void ShowRenameFailure(const QString& name, const QString& reason) override;
    std::optional<ConflictChoice> AskConflict(const TransferItem& item, int others,
                                              bool* for_all) override;
    void ShowProgress(FileJob& job, const QString& title, const QString& doing) override;
    void ShowCannotPaste(const QString& reason) override;
    void ShowPasteFailures(const QList<FileOperationFailure>& failures, bool move) override;
    void ShowCannotUndo(const QString& reason) override;
    void ShowUndoFailures(const QList<FileOperationFailure>& failures) override;

private:
    QWidget* parent_;
};

// The file operations of the thumbnail view as actions for the menus and the
// shortcuts (docs/milestones/M6-thumbnail-mode.md, 檔案操作; docs/milestones/
// M6.5-file-management.md): open with an external program, show in the file
// manager, copy the image, cut, copy and paste files, delete, rename. They
// work on the view's selection (copying the image, on its current image when
// it is selected; renaming, on the only selected item), and are enabled as it
// allows. Deleting asks first as the settings say, then lists the folder
// again with the next item selected; renaming edits the name in its cell,
// then lists the folder again with the item selected. Pasting goes into the
// folder shown, in the background; then the folder is listed again with the
// items pasted selected. One file operation runs at a time: the others wait.
class FileActions : public QObject {
    Q_OBJECT

public:
    // Opening more items than this with other programs asks first.
    static constexpr int kOpenWithoutAsking = 10;

    // The actions come from shortcuts (global context) and are added to
    // window, so that their shortcuts work all over it. The scheduler must be
    // destroyed first: its tasks post the copied images to this object.
    FileActions(ThumbnailPanel& panel, ContentNavigator& navigator, Settings& settings,
                IFileSystemShell& shell, IFileClipboard& clipboard, IFileActionsUi& ui,
                const ImageLoader& loader, TaskScheduler& scheduler,
                KeyboardShortcutManager& shortcuts, QWidget* window);
    // Cancels the file operation that runs, and waits for it.
    ~FileActions() override;

    // The action of KeyAction::OpenExternally, ShowInExplorer, CopyImage,
    // Cut, Copy, Paste, MoveToTrash or Rename, for the menus.
    QAction* GetAction(KeyAction action) const;
    // All the actions here: they work on files.
    QList<KeyAction> GetActionKinds() const;

    // Takes in the changed settings: the name of deleting follows
    // file_operations.use_trash.
    void OnSettingsChanged();

    // The preview mode (docs/milestones/M7-preview-mode.md, 預覽模式的檔案操作):
    // the actions work on the page shown (SetPreviewPage()), not on the
    // selection of the thumbnail view hidden under it, and four of them only:
    // showing it in the file manager, copying it to the clipboard, deleting
    // it (the preview then shows the page in its place, once the folder is
    // listed again) and undoing a deletion (ImageRestored()). The others do
    // nothing.
    void SetPreviewMode(bool preview);
    // The page shown; none until it is known (its folder is being listed).
    void SetPreviewPage(const std::optional<VfsNode>& page);
    const std::optional<VfsNode>& GetPreviewPage() const { return preview_page_; }
    // The frame of the page's animation shown, from 0: the one copied to the
    // clipboard (docs/milestones/M12-animation.md, 介面). Another page starts
    // at the first.
    void SetPreviewFrame(int frame) { preview_frame_ = frame; }
    int GetPreviewFrame() const { return preview_frame_; }

    // What the actions do; public for the tests.
    void OpenExternally();
    void ShowInFileManager();
    // Decodes the image in the background, then puts it on the clipboard.
    void CopyImage();
    void DeleteSelected();
    // Edits the name of the only selected item in its cell.
    void RenameSelected();
    // Makes a folder in the folder shown (docs/milestones/
    // M10-progress-diagnostics.md, 新增資料夾), then lists it again with the
    // folder selected and its name being edited.
    void NewFolder();
    // Puts the selected items on the clipboard, to be moved or copied.
    void CutSelected();
    void CopySelected();
    // Pastes the files on the clipboard into the folder shown.
    void Paste();
    // Undoes the last operation that can be (docs/milestones/
    // M6.5-file-management.md, 復原).
    void Undo();
    // A file operation runs in the background.
    bool IsBusy() const { return !job_.isNull(); }

signals:
    // A hint for the window to show (a toast, docs/milestones/
    // M9.5-keyboard.md, 提示): what came of an operation.
    void StatusMessage(const QString& message);
    // An operation going on ("Copying…"): the next of these messages, what
    // came of it, takes its place.
    void ProgressMessage(const QString& message);
    // The actions changed a setting (asking before moving to the trash).
    void SettingsChanged();
    // An operation started running in the background (busy) or ended: the
    // window's loading indicator (docs/milestones/
    // M16.5-loading-and-reading-animation.md).
    void BusyChanged(bool busy);
    // In the preview mode, an image put back in the folder shown by undoing
    // its deletion: to be shown. The first, when several were; none when only
    // folders or other files were.
    void ImageRestored(const tsuzuku::VfsPath& path);

private:
    void UpdateActions();
    // What the actions work on: the page in the preview mode, otherwise the
    // selection.
    QList<VfsNode> GetTargets() const;
    // The image to copy: the page, or the current item when it is selected;
    // null when it is no image.
    const VfsNode* GetImageTarget() const;
    void PutOnClipboard(bool cut);
    // The clipboard changed, here or in another program.
    void OnClipboardChanged();
    // The folder shown is listed, in the file system.
    bool CanPasteHere() const;
    // Whether the navigator's location is an archive or a folder in one
    // (M6-R2). The disk is looked at once per location: UpdateActions() runs
    // at every change of the selection, which a slow network drive, or one
    // gone to sleep, would make wait.
    bool IsLocationInArchive() const;
    // Runs work in the background with its progress (title, doing: see
    // IFileActionsUi::ShowProgress()); finished() runs on this thread once it
    // is done or canceled.
    void StartJob(FileJob::Work work, const QString& title, const QString& doing,
                  std::function<void()> finished);
    // from_clipboard: what the clipboard had, the files pasted.
    void OnPasteFinished(const TransferResult& result, const ClipboardFiles& from_clipboard,
                         const QString& folder);
    // Lists the folder again, then selects the items at paths.
    void RefreshSelecting(const QStringList& paths);
    // Renames the item at path, called old_name, to name; or says why not.
    void Rename(const VfsPath& path, const QString& old_name, const QString& name);
    // The item to select once deleted are gone: the first after them, else
    // the last before them.
    std::optional<VfsPath> ItemAfter(const QStringList& deleted) const;
    void OnDeleteFinished(const DeleteResult& result, bool use_trash, const QString& folder);
    void OnUndoFinished(const UndoResult& result, const QString& folder);
    // Hands a copied image (or why there is none) to the main thread. Called
    // from the scheduler's threads.
    void PostCopy(int generation, const QString& name, std::optional<QImage> image,
                  const LoadError& error);
    void OnCopyDone(int generation, const QString& name, const std::optional<QImage>& image,
                    const LoadError& error);

    ThumbnailPanel& panel_;
    ContentNavigator& navigator_;
    Settings& settings_;
    IFileSystemShell& shell_;
    FileOperations operations_;
    // The operations of this session that can be undone. Undoing one reads
    // only what it is given: it runs on the job's thread.
    UndoHistory undo_;
    IFileClipboard& clipboard_;
    ClipboardFiles clipboard_files_;  // what the clipboard holds of files, kept up to date
    IFileActionsUi& ui_;
    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::map<KeyAction, QAction*> actions_;
    int copy_generation_ = 0;  // only the last copy started ends on the clipboard
    QPointer<FileJob> job_;    // the file operation that runs; a child of this object
    bool preview_ = false;
    std::optional<VfsNode> preview_page_;
    int preview_frame_ = 0;
    mutable std::optional<std::pair<VfsPath, bool>> location_in_archive_;  // IsLocationInArchive()
};

}  // namespace tsuzuku
