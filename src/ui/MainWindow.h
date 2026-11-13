#pragma once

#include <QMainWindow>

class QCloseEvent;
class QStackedWidget;

namespace tsuzuku {

class AppPaths;
class Settings;

// The main window: menu bar, the stack of views and the status bar. The
// thumbnail, preview and reading views are added in later milestones; the
// layout is decided with wireframes in M3. The window size and position are
// saved in the settings when it closes.
class MainWindow : public QMainWindow {
    Q_OBJECT

public:
    MainWindow(Settings& settings, const AppPaths& paths, QWidget* parent = nullptr);

    // Tells the user that the settings file could not be read, so the defaults
    // are used, and where the old file was moved.
    void ShowSettingsResetNotice(const QString& backup_file);

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void CreateMenus();
    void OnOpenLogFolder();
    void OnAbout();

    Settings& settings_;
    const AppPaths& paths_;
    QStackedWidget* views_ = nullptr;
};

}  // namespace tsuzuku
