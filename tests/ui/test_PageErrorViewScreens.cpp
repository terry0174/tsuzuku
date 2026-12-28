#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QLabel>
#include <QPixmap>
#include <QScreen>
#include <QTemporaryDir>
#include <QTest>
#include <QWindow>

#include "diagnostics/LoadError.h"
#include "ui/PageErrorView.h"

namespace tsuzuku {

namespace {

// The folder of the screens' configuration: the platform's option takes a
// path without a colon (that of "C:" would end it), so it is given relative
// to the current folder, set to this one (as test_SettingsDialogScreens).
QTemporaryDir& ScreensFolder()
{
    static QTemporaryDir folder;
    return folder;
}

}  // namespace

// The error view on two screens of other scales (M31.5): the offscreen
// platform with two of them, set before the application starts.
class TestPageErrorViewScreens : public QObject {
    Q_OBJECT

public:
    static void initMain();

private slots:
    void screenOfAnotherScale_iconDrawnAtIt();
};

void TestPageErrorViewScreens::initMain()
{
    // Side by side: one at 100 %, the primary (the name sorted first is),
    // and one at 200 %: the scale of a window is that of its screen's dots
    // per inch (logicalDpi; the offscreen platform's windows leave "dpr" at 1).
    QFile config(ScreensFolder().filePath(QStringLiteral("screens.json")));
    if (config.open(QIODevice::WriteOnly)) {
        config.write(R"({"screens": [
            {"name": "A", "x": 0, "y": 0, "width": 1024, "height": 768,
             "logicalDpi": 96, "logicalBaseDpi": 96},
            {"name": "B", "x": 1024, "y": 0, "width": 2048, "height": 1536,
             "logicalDpi": 192, "logicalBaseDpi": 96}]})");
        config.close();
    }
    QDir::setCurrent(ScreensFolder().path());
    qputenv("QT_QPA_PLATFORM", "offscreen:configfile=screens.json");
}

void TestPageErrorViewScreens::screenOfAnotherScale_iconDrawnAtIt()
{
    // AP (M31.5): the icon was drawn once, at the scale of the screen the
    // view was on then; moved to a screen of a higher scale, it was blurred
    // until the next error.
    const QList<QScreen*> screens = QGuiApplication::screens();
    QCOMPARE(screens.size(), 2);
    QScreen* low = screens.first()->devicePixelRatio() < screens.last()->devicePixelRatio()
                       ? screens.first()
                       : screens.last();
    QScreen* high = low == screens.first() ? screens.last() : screens.first();
    QVERIFY(high->devicePixelRatio() > low->devicePixelRatio());

    PageErrorView view;
    view.setScreen(low);
    view.setGeometry(QRect(low->geometry().topLeft() + QPoint(50, 50), QSize(400, 300)));
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    LoadError error;
    error.path = VfsPath{QStringLiteral("D:/漫畫/001.jpg"), QString()};
    error.stage = LoadError::Stage::Decode;
    error.reason = LoadError::Reason::Corrupt;
    view.SetError(error);
    const auto* icon = view.findChild<QLabel*>(QStringLiteral("errorIcon"));
    QVERIFY(icon != nullptr);
    QCOMPARE(icon->pixmap().devicePixelRatio(), low->devicePixelRatio());

    view.windowHandle()->setScreen(high);
    view.setGeometry(QRect(high->geometry().topLeft() + QPoint(50, 50), QSize(400, 300)));
    QTRY_COMPARE(view.devicePixelRatio(), high->devicePixelRatio());
    QTRY_COMPARE(icon->pixmap().devicePixelRatio(), high->devicePixelRatio());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPageErrorViewScreens)
#include "test_PageErrorViewScreens.moc"
