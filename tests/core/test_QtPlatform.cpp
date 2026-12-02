#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QPluginLoader>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QWindow>

#include "core/QtPlatform.h"

namespace tsuzuku {

namespace {

constexpr char kPlatform[] = "QT_QPA_PLATFORM";
constexpr char kDecoration[] = "QT_WAYLAND_DECORATION";
constexpr char kToken[] = "XDG_ACTIVATION_TOKEN";

// Puts the variable back as it was (the tests run with offscreen).
auto Restored(const char* variable)
{
    const bool was_set = qEnvironmentVariableIsSet(variable);
    const QByteArray value = qgetenv(variable);
    return qScopeGuard([variable, was_set, value] {
        if (was_set) {
            qputenv(variable, value);
        } else {
            qunsetenv(variable);
        }
    });
}

}  // namespace

// The Qt platform the program starts with (docs/milestones/
// M19-linux-cross-platform.md, 待確認問題 4, 決定 17).
class TestQtPlatform : public QObject {
    Q_OBJECT

private slots:
    void choose_platformNotSet_leftToQt();
    void choose_platformSetByTheUser_kept();
    void choose_decorationNotSet_theProgramsOnLinux();
    void choose_decorationSetByTheUser_kept();
    void decoration_onLinux_aPluginNextToTheProgram();
    void passActivationToken_onWayland_setForQt();
    void passActivationToken_elsewhereOrWithoutOne_nothing();
    void isWslg_itsFolder_onLinuxOnly();
    void hiddenPopupDestroyer_popupHidden_itsWindowOfThePlatformGoes();
    void hiddenPopupDestroyer_popupShownAgainAtOnce_keepsIt();
    void hiddenPopupDestroyer_otherWindowsOrWithoutIt_keepTheirs();
};

void TestQtPlatform::choose_platformNotSet_leftToQt()
{
    // X11 or Wayland as Qt chooses: Wayland first where there is one (a
    // Wayland desktop, WSLg), else X11; the drags work on both (M19, 決定
    // 16, 17).
    const auto restore = Restored(kPlatform);
    qunsetenv(kPlatform);
    ChooseQtPlatform();
    QVERIFY(!qEnvironmentVariableIsSet(kPlatform));
}

void TestQtPlatform::choose_platformSetByTheUser_kept()
{
    const auto restore = Restored(kPlatform);
    qputenv(kPlatform, "xcb");
    ChooseQtPlatform();
    QCOMPARE(qgetenv(kPlatform), QByteArray("xcb"));
}

void TestQtPlatform::choose_decorationNotSet_theProgramsOnLinux()
{
    // Where Qt draws the window's frame on Wayland (as on GNOME and WSLg; a
    // desktop drawing it, as KDE, takes none), GNOME's style, with a line
    // around the window and a shadow: the program's copy of Qt's, light or
    // dark as the program (M22, M21-R3; Qt's takes the desktop's). Not on
    // other systems.
    const auto restore = Restored(kDecoration);
    qunsetenv(kDecoration);
    ChooseQtPlatform();
#if defined(TSUZUKU_DECORATION_PLUGIN)
    QCOMPARE(qgetenv(kDecoration), QByteArray("tsuzuku"));
#elif defined(Q_OS_LINUX)
    QCOMPARE(qgetenv(kDecoration), QByteArray("adwaita"));  // Qt before 6.12: Qt's
#else
    QVERIFY(!qEnvironmentVariableIsSet(kDecoration));
#endif
}

void TestQtPlatform::choose_decorationSetByTheUser_kept()
{
    const auto restore = Restored(kDecoration);
    qputenv(kDecoration, "bradient");
    ChooseQtPlatform();
    QCOMPARE(qgetenv(kDecoration), QByteArray("bradient"));
}

void TestQtPlatform::decoration_onLinux_aPluginNextToTheProgram()
{
    // The frame of third_party/qtwayland-adwaita: a plugin of Qt's Wayland
    // client under the name ChooseQtPlatform() gives it, in a folder Qt
    // looks in next to the program. Never built in: the program needed
    // libwayland-client then, also on X11 (M22's review).
    const QLatin1String decoration_iid(
        "org.qt-project.Qt.WaylandClient.QWaylandDecorationFactoryInterface.5.4");
#ifdef TSUZUKU_DECORATION_PLUGIN
    const QFileInfo file(QStringLiteral(TSUZUKU_DECORATION_PLUGIN));
    QCOMPARE(file.dir().dirName(), QStringLiteral("wayland-decoration-client"));
    const QJsonObject data = QPluginLoader(file.filePath()).metaData();
    QCOMPARE(data.value(QLatin1String("IID")).toString(), decoration_iid);
    QCOMPARE(data.value(QLatin1String("MetaData")).toObject().value(QLatin1String("Keys")),
             QJsonValue(QJsonArray{QStringLiteral("tsuzuku")}));
#endif
    for (const QStaticPlugin& plugin : QPluginLoader::staticPlugins()) {
        QVERIFY(plugin.metaData().value(QLatin1String("IID")).toString() != decoration_iid);
    }
}

void TestQtPlatform::passActivationToken_onWayland_setForQt()
{
    // M19 (P2): the token another start was given, before the window comes
    // to the front at its request; Qt takes it from the environment as it
    // brings the window to the front, and drops it once used.
    const auto restore = Restored(kToken);
    qunsetenv(kToken);
    QVERIFY(PassActivationToken(QStringLiteral("token-1234"), QStringLiteral("wayland")));
    QCOMPARE(qgetenv(kToken), QByteArray("token-1234"));
}

void TestQtPlatform::passActivationToken_elsewhereOrWithoutOne_nothing()
{
    const auto restore = Restored(kToken);
    qunsetenv(kToken);
    QVERIFY(!PassActivationToken(QStringLiteral("token-1234"), QStringLiteral("xcb")));
    QVERIFY(!PassActivationToken(QStringLiteral("token-1234"), QStringLiteral("windows")));
    QVERIFY(!PassActivationToken(QString(), QStringLiteral("wayland")));
    QVERIFY(!qEnvironmentVariableIsSet(kToken));
}

void TestQtPlatform::isWslg_itsFolder_onLinuxOnly()
{
    // M22-03: WSLg puts its folder into every Linux of WSL 2.
    QTemporaryDir root;
    QVERIFY(root.isValid());
    QVERIFY(!IsWslg(root.path()));
    QVERIFY(QDir(root.path()).mkpath(QStringLiteral("mnt/wslg")));
#ifdef Q_OS_LINUX
    QVERIFY(IsWslg(root.path()));
#else
    QVERIFY(!IsWslg(root.path()));
#endif
}

void TestQtPlatform::hiddenPopupDestroyer_popupHidden_itsWindowOfThePlatformGoes()
{
    // M22-03: on WSLg a list closed after an item was chosen stayed on the
    // desktop for as long as its window of the platform existed, which Qt
    // keeps. Destroyed once the popup is hidden; shown again, it gets a new
    // one.
    const HiddenPopupDestroyer destroyer;
    QWindow popup;
    popup.setFlags(Qt::Popup);
    popup.resize(100, 50);
    popup.show();
    QVERIFY(popup.handle() != nullptr);

    popup.hide();
    QTRY_VERIFY(popup.handle() == nullptr);
    popup.show();
    QVERIFY(popup.handle() != nullptr);
    QVERIFY(popup.isVisible());
    popup.hide();
    QTRY_VERIFY(popup.handle() == nullptr);
}

void TestQtPlatform::hiddenPopupDestroyer_popupShownAgainAtOnce_keepsIt()
{
    // Hidden and shown again before the destruction comes (it waits until
    // the hiding is done): left as it is.
    const HiddenPopupDestroyer destroyer;
    QWindow popup;
    popup.setFlags(Qt::Popup);
    popup.resize(100, 50);
    popup.show();
    popup.hide();
    popup.show();
    QCoreApplication::processEvents();  // the destruction that was waiting
    QVERIFY(popup.handle() != nullptr);
    QVERIFY(popup.isVisible());
}

void TestQtPlatform::hiddenPopupDestroyer_otherWindowsOrWithoutIt_keepTheirs()
{
    // Only popups, and only while one exists (only on WSLg, main.cpp).
    QWindow popup;
    popup.setFlags(Qt::Popup);
    popup.resize(100, 50);
    popup.show();
    popup.hide();
    QCoreApplication::processEvents();
    QVERIFY(popup.handle() != nullptr);

    const HiddenPopupDestroyer destroyer;
    QWindow window;
    window.resize(100, 50);
    window.show();
    window.hide();
    QCoreApplication::processEvents();
    QVERIFY(window.handle() != nullptr);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestQtPlatform)
#include "test_QtPlatform.moc"
