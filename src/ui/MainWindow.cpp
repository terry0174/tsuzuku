#include "ui/MainWindow.h"

#include <QAction>
#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QMenu>
#include <QMenuBar>
#include <QStackedWidget>
#include <QStatusBar>
#include <QUrl>

#include "core/AppPaths.h"
#include "core/Settings.h"
#include "diagnostics/EnvironmentInfo.h"
#include "diagnostics/LogCategories.h"
#include "ui/AboutDialog.h"

namespace tsuzuku {

namespace {

// Size of a new window, before the user has resized it.
constexpr QSize kDefaultSize(1200, 800);

}  // namespace

MainWindow::MainWindow(Settings& settings, const AppPaths& paths, QWidget* parent)
    : QMainWindow(parent), settings_(settings), paths_(paths)
{
    setWindowTitle(QStringLiteral("Tsuzuku"));

    views_ = new QStackedWidget(this);
    views_->setObjectName(QStringLiteral("views"));
    views_->addWidget(new QWidget(views_));  // empty until the views exist
    setCentralWidget(views_);

    CreateMenus();
    statusBar();  // creates the status bar

    if (!restoreGeometry(settings_.GetWindowGeometry())) {
        resize(kDefaultSize);
    }
}

void MainWindow::ShowSettingsResetNotice(const QString& backup_file)
{
    statusBar()->showMessage(tr("The settings file could not be read, so the defaults are used. "
                                "The old file was renamed to %1.")
                                 .arg(QFileInfo(backup_file).fileName()));
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    settings_.SetWindowGeometry(saveGeometry());
    QString error;
    if (!settings_.Save(&error)) {
        qCWarning(lcUi).noquote() << "Cannot save the settings:" << error;
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::CreateMenus()
{
    QMenu* file_menu = menuBar()->addMenu(tr("&File"));
    file_menu->setObjectName(QStringLiteral("menuFile"));
    file_menu->addAction(tr("E&xit"), this, &QWidget::close)
        ->setObjectName(QStringLiteral("actionExit"));

    QMenu* help_menu = menuBar()->addMenu(tr("&Help"));
    help_menu->setObjectName(QStringLiteral("menuHelp"));
    help_menu->addAction(tr("Open &Log Folder"), this, &MainWindow::OnOpenLogFolder)
        ->setObjectName(QStringLiteral("actionOpenLogFolder"));
    help_menu->addSeparator();
    help_menu->addAction(tr("&About Tsuzuku"), this, &MainWindow::OnAbout)
        ->setObjectName(QStringLiteral("actionAbout"));
}

void MainWindow::OnOpenLogFolder()
{
    const QString folder = paths_.GetLogDir();
    QDir().mkpath(folder);
    if (!QDesktopServices::openUrl(QUrl::fromLocalFile(folder))) {
        qCWarning(lcUi).noquote() << "Cannot open the log folder"
                                  << QDir::toNativeSeparators(folder);
    }
}

void MainWindow::OnAbout()
{
    AboutDialog dialog(EnvironmentInfo::Collect(), paths_, this);
    dialog.exec();
}

}  // namespace tsuzuku
