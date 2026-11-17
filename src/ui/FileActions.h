#pragma once

#include <QImage>
#include <QList>
#include <QObject>
#include <QString>
#include <QStringList>

#include <map>
#include <optional>

#include "core/FileOperations.h"
#include "core/KeyAction.h"
#include "diagnostics/LoadError.h"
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

private:
    QWidget* parent_;
};

// The file operations of the thumbnail view as actions for the menus and the
// shortcuts (docs/milestones/M6-thumbnail-mode.md, 檔案操作): open with an
// external program, show in the file manager, copy the image, delete,
// rename. They work on the view's selection (copying, on its current image
// when it is selected; renaming, on the only selected item), and are enabled
// as it allows. Deleting asks first as the settings say, then lists the
// folder again with the next item selected; renaming edits the name in its
// cell, then lists the folder again with the item selected.
class FileActions : public QObject {
    Q_OBJECT

public:
    // Opening more items than this with other programs asks first.
    static constexpr int kOpenWithoutAsking = 10;

    // The actions come from shortcuts (global context) and are added to
    // window, so that their shortcuts work all over it. The scheduler must be
    // destroyed first: its tasks post the copied images to this object.
    FileActions(ThumbnailPanel& panel, ContentNavigator& navigator, Settings& settings,
                IFileSystemShell& shell, IFileActionsUi& ui, const ImageLoader& loader,
                TaskScheduler& scheduler, KeyboardShortcutManager& shortcuts, QWidget* window);

    // The action of KeyAction::OpenExternally, ShowInExplorer, CopyImage,
    // MoveToTrash or Rename, for the menus.
    QAction* GetAction(KeyAction action) const;

    // Takes in the changed settings: the name of deleting follows
    // file_operations.use_trash.
    void OnSettingsChanged();

    // What the actions do; public for the tests.
    void OpenExternally();
    void ShowInFileManager();
    // Decodes the image in the background, then puts it on the clipboard.
    void CopyImage();
    void DeleteSelected();
    // Edits the name of the only selected item in its cell.
    void RenameSelected();

signals:
    // For the status bar.
    void StatusMessage(const QString& message);
    // The actions changed a setting (asking before moving to the trash).
    void SettingsChanged();

private:
    void UpdateActions();
    // Renames the item at path, called old_name, to name; or says why not.
    void Rename(const VfsPath& path, const QString& old_name, const QString& name);
    // The item to select once deleted are gone: the first after them, else
    // the last before them.
    std::optional<VfsPath> ItemAfter(const QStringList& deleted) const;
    // Hands a copied image (or why there is none) to the main thread. Called
    // from the scheduler's threads.
    void PostCopy(int generation, const QString& name, std::optional<QImage> image,
                  const LoadError& error);
    void OnCopyDone(int generation, const QString& name, const std::optional<QImage>& image,
                    const LoadError& error);

    ThumbnailPanel& panel_;
    ContentNavigator& navigator_;
    Settings& settings_;
    FileOperations operations_;
    IFileActionsUi& ui_;
    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::map<KeyAction, QAction*> actions_;
    int copy_generation_ = 0;  // only the last copy started ends on the clipboard
};

}  // namespace tsuzuku
