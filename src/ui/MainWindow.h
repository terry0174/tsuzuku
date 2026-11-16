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

protected:
    void closeEvent(QCloseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;

private:
    void CreateActions();
    void CreateMenus();
    void CreateToolBar();
    void CreateStatusBar();
    void OnLocationChanged();
    void OnItemsReady();
    void OnSelectedNodeChanged();
    void OnItemActivated(const VfsNode& node);
    void OnSortChanged();
    void UpdateItemCounts();
    void UpdateNavigationActions();
    std::optional<VfsPath> GetSelectedPath() const;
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
    QLineEdit* location_ = nullptr;
    QLabel* item_counts_ = nullptr;
    QLabel* selection_ = nullptr;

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
