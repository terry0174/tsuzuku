#include <QScopeGuard>
#include <QTest>

#include "core/QtPlatform.h"

namespace tsuzuku {

namespace {

constexpr char kPlatform[] = "QT_QPA_PLATFORM";
constexpr char kDecoration[] = "QT_WAYLAND_DECORATION";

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
    void choose_decorationNotSet_gnomeStyleOnLinux();
    void choose_decorationSetByTheUser_kept();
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

void TestQtPlatform::choose_decorationNotSet_gnomeStyleOnLinux()
{
    // Where Qt draws the window's frame on Wayland (as on GNOME and WSLg; a
    // desktop drawing it, as KDE, takes none), GNOME's style, with a line
    // around the window and a shadow; elsewhere Qt chooses a plain one. Not
    // on other systems.
    const auto restore = Restored(kDecoration);
    qunsetenv(kDecoration);
    ChooseQtPlatform();
#ifdef Q_OS_LINUX
    QCOMPARE(qgetenv(kDecoration), QByteArray("adwaita"));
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

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestQtPlatform)
#include "test_QtPlatform.moc"
