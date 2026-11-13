#include <memory>

#include <QAction>
#include <QFile>
#include <QMenu>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTranslator>

#include "core/AppPaths.h"
#include "core/Settings.h"
#include "ui/MainWindow.h"

namespace tsuzuku {

class TestMainWindow : public QObject {
    Q_OBJECT

private slots:
    void init();
    void window_hasMenusViewsAndStatusBar();
    void close_savesWindowGeometry();
    void construct_restoresSavedGeometry();
    void settingsResetNotice_showsBackupFileName();
    void translation_showsChineseMenus();

private:
    std::unique_ptr<QTemporaryDir> dir_;
    AppPaths paths_;
    std::unique_ptr<Settings> settings_;
};

void TestMainWindow::init()
{
    // A portable installation in a temporary folder.
    dir_ = std::make_unique<QTemporaryDir>();
    QVERIFY(dir_->isValid());
    QFile marker(dir_->filePath(QStringLiteral("portable.ini")));
    QVERIFY(marker.open(QIODevice::WriteOnly));
    marker.close();
    paths_ = AppPaths::Resolve(dir_->path());
    settings_ = std::make_unique<Settings>(paths_.GetSettingsFile());
    settings_->Load();
}

void TestMainWindow::window_hasMenusViewsAndStatusBar()
{
    MainWindow window(*settings_, paths_);
    QCOMPARE(window.windowTitle(), QStringLiteral("Tsuzuku"));
    QVERIFY(window.findChild<QMenu*>(QStringLiteral("menuFile")) != nullptr);
    QVERIFY(window.findChild<QMenu*>(QStringLiteral("menuHelp")) != nullptr);
    for (const char* name : {"actionExit", "actionOpenLogFolder", "actionAbout"}) {
        QVERIFY2(window.findChild<QAction*>(QLatin1String(name)) != nullptr, name);
    }
    QVERIFY(qobject_cast<QStackedWidget*>(window.centralWidget()) != nullptr);
    QVERIFY(window.statusBar() != nullptr);
}

void TestMainWindow::close_savesWindowGeometry()
{
    {
        MainWindow window(*settings_, paths_);
        window.show();
        window.resize(640, 480);
        window.close();
    }
    QVERIFY(!settings_->GetWindowGeometry().isEmpty());

    Settings reloaded(paths_.GetSettingsFile());
    QVERIFY(reloaded.Load().file_existed);
    QCOMPARE(reloaded.GetWindowGeometry(), settings_->GetWindowGeometry());
}

void TestMainWindow::construct_restoresSavedGeometry()
{
    {
        MainWindow window(*settings_, paths_);
        window.show();
        window.resize(640, 480);
        window.close();
    }
    MainWindow window(*settings_, paths_);
    QCOMPARE(window.size(), QSize(640, 480));
}

void TestMainWindow::settingsResetNotice_showsBackupFileName()
{
    MainWindow window(*settings_, paths_);
    window.ShowSettingsResetNotice(QStringLiteral("C:/data/settings.json.bad-20261113-101010"));
    const QString message = window.statusBar()->currentMessage();
    QVERIFY2(message.contains(QStringLiteral("settings.json.bad-20261113-101010")),
             qPrintable(message));
}

void TestMainWindow::translation_showsChineseMenus()
{
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    MainWindow window(*settings_, paths_);
    QCoreApplication::removeTranslator(&translator);

    QCOMPARE(window.findChild<QMenu*>(QStringLiteral("menuFile"))->title(),
             QStringLiteral("檔案(&F)"));
    QCOMPARE(window.findChild<QMenu*>(QStringLiteral("menuHelp"))->title(),
             QStringLiteral("說明(&H)"));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestMainWindow)
#include "test_MainWindow.moc"
