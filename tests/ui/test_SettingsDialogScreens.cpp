#include <QApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QScopeGuard>
#include <QScreen>
#include <QTemporaryDir>
#include <QTest>
#include <QWidget>

#include "core/Settings.h"
#include "ui/Appearance.h"
#include "ui/SettingsDialog.h"

namespace tsuzuku {

namespace {

// The folder of the screens' configuration: the platform's option takes a
// path without a colon (that of "C:" would end it), so it is given relative
// to the current folder, set to this one (M14).
QTemporaryDir& ScreensFolder()
{
    static QTemporaryDir folder;
    return folder;
}

}  // namespace

// The settings dialog on two screens (ST-05, M31.5): the offscreen platform
// with two of them, set before the application starts, unlike the one of
// test_SettingsDialog.
class TestSettingsDialogScreens : public QObject {
    Q_OBJECT

public:
    static void initMain();

private slots:
    void show_madeOnATallerScreen_fitsItsWindowsScreen();
};

void TestSettingsDialogScreens::initMain()
{
    // Side by side: a short screen, the primary (the name sorted first is,
    // M15), and a taller one.
    QFile config(ScreensFolder().filePath(QStringLiteral("screens.json")));
    if (config.open(QIODevice::WriteOnly)) {
        config.write(R"({"screens": [
            {"name": "A", "x": 0, "y": 0, "width": 1024, "height": 600},
            {"name": "B", "x": 1024, "y": 0, "width": 1920, "height": 1200}]})");
        config.close();
    }
    QDir::setCurrent(ScreensFolder().path());
    qputenv("QT_QPA_PLATFORM", "offscreen:configfile=screens.json");
}

void TestSettingsDialogScreens::show_madeOnATallerScreen_fitsItsWindowsScreen()
{
    // ST-05 (M31.5): the dialog worked its size out on its own screen, then
    // was shown over its window, on the window's: on Windows it can be made
    // on another screen (where the window was), and on a taller one it went
    // down past the window's screen, Close out of view. As tall as the
    // window's screen allows now. Offscreen makes a dialog on its window's
    // screen: put on the taller one here, as Windows can.
    const QList<QScreen*> screens = QGuiApplication::screens();
    QCOMPARE(screens.size(), 2);
    QScreen* short_screen = QGuiApplication::primaryScreen();
    QScreen* tall_screen = screens.first() == short_screen ? screens.last() : screens.first();
    const int room = short_screen->availableGeometry().height();
    QVERIFY(tall_screen->availableGeometry().height() > room);

    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    ApplyFontSize(32);  // pages taller than the short screen
    QTemporaryDir data;
    Settings settings(data.filePath(QStringLiteral("settings.json")));
    settings.Load();
    QWidget window;
    window.setGeometry(short_screen->availableGeometry().adjusted(50, 50, -50, -50));
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    SettingsDialog dialog(settings, QStringLiteral("zh-TW"), nullptr, &window);
    dialog.setScreen(tall_screen);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QVERIFY2(dialog.height() <= room,
             qPrintable(QStringLiteral("%1 on a screen of %2").arg(dialog.height()).arg(room)));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestSettingsDialogScreens)
#include "test_SettingsDialogScreens.moc"
