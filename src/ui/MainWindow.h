#pragma once

#include <QMainWindow>

#include <optional>

#include "core/KeyboardShortcutManager.h"
#include "vfs/ContentNavigator.h"
#include "vfs/FileSystemBackend.h"
#include "vfs/Vfs.h"

class QAction;
class QActionGroup;
class QLabel;
class QLineEdit;
class QStackedWidget;
class QToolBar;

namespace tsuzuku {

class AppPaths;
class Settings;
class ThumbnailPanel;

// The main window (docs/milestones/M3-file-browsing.md, figure 1): menus, the
// navigation tool bar with the current location, the stack of views (the
// thumbnail view for now) and the status bar with the item counts. It owns the
// virtual file system and the navigator that the views follow. The window
// size and position, and the sort order, are saved in the settings.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(Settings& settings, const AppPaths& paths, QWidget* parent = nullptr);
    ~MainWindow() override;

    // Tells the user that the settings file could not be read, so the defaults
    // are used, and where the old file was moved.
    void ShowSettingsResetNotice(const QString& backup_file);

    ContentNavigator& GetNavigator() { return navigator_; }

    // Opens what the user gave (command line, drag and drop, the Open dialogs)
    // by the rules in docs/milestones/M3-file-browsing.md (開啟路徑的規則): a
    // folder is shown; for a file, its folder is shown with the file
    // selected. Only the first path is opened; the others are logged.
    void OpenPaths(const QStringList& paths);

    // At startup without a path: the location of the last session. When it
    // is gone or cannot be read (an external drive that is not connected),
    // the prompt to open something is shown instead of an error.
    void OpenLastLocation();

protected:
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;
    void dragEnterEvent(QDragEnterEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void CreateActions();
    void CreateMenus();
    void CreateToolBar();
    // The toolbar icons follow the font: 16 pixels, or the largest step of 8
    // that fits in a line of a larger font.
    void UpdateToolBarIconSize();
    void CreateStatusBar();
    void OnLocationChanged();
    void OnItemsReady();
    void OnSelectedNodeChanged();
    void OnItemActivated(const VfsNode& node);
    void OnSortChanged();
    void UpdateItemCounts();
    void UpdateNavigationActions();
    std::optional<VfsPath> GetSelectedPath() const;
    void OnOpenFile();
    void OnOpenFolder();
    // Where the Open dialogs start: the current folder, or the home folder.
    QString GetDialogFolder() const;
    void OnOpenLogFolder();
    void OnAbout();

    Settings& settings_;
    const AppPaths& paths_;
    FileSystemBackend file_system_;
    Vfs vfs_{file_system_};
    ContentNavigator navigator_{vfs_};
    KeyboardShortcutManager shortcuts_;

    QStackedWidget* views_ = nullptr;
    ThumbnailPanel* thumbnails_ = nullptr;
    QToolBar* toolbar_ = nullptr;
    QLineEdit* location_ = nullptr;
    QLabel* item_counts_ = nullptr;
    QLabel* selection_ = nullptr;

    bool opening_last_location_ = false;

    QAction* open_file_ = nullptr;
    QAction* open_folder_ = nullptr;
    QAction* quit_ = nullptr;
    QAction* go_back_ = nullptr;
    QAction* go_forward_ = nullptr;
    QAction* go_up_ = nullptr;
    QAction* refresh_ = nullptr;
    QActionGroup* sort_keys_ = nullptr;
    QAction* sort_by_name_ = nullptr;
    QAction* sort_by_modified_ = nullptr;
    QAction* sort_by_size_ = nullptr;
    QAction* sort_descending_ = nullptr;
};

}  // namespace tsuzuku
