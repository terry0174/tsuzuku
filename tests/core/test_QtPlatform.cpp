#include <QScopeGuard>
#include <QTest>

#include "core/QtPlatform.h"

namespace tsuzuku {

namespace {

constexpr char kVariable[] = "QT_QPA_PLATFORM";

// Puts the variable back as it was (the tests run with offscreen).
auto Restored()
{
    const bool was_set = qEnvironmentVariableIsSet(kVariable);
    const QByteArray value = qgetenv(kVariable);
    return qScopeGuard([was_set, value] {
        if (was_set) {
            qputenv(kVariable, value);
        } else {
            qunsetenv(kVariable);
        }
    });
}

}  // namespace

// The Qt platform the program starts with (docs/milestones/
// M19-linux-cross-platform.md, 待確認問題 4).
class TestQtPlatform : public QObject {
    Q_OBJECT

private slots:
    void choose_notSet_x11FirstOnLinux();
    void choose_setByTheUser_kept();
};

void TestQtPlatform::choose_notSet_x11FirstOnLinux()
{
    // Linux: X11 first, XWayland on a Wayland desktop, then Wayland (the
    // drags move a window of their own and grab the mouse, which Wayland
    // does not let a program do). Elsewhere Qt's own.
    const auto restore = Restored();
    qunsetenv(kVariable);
    ChooseQtPlatform();
#ifdef Q_OS_LINUX
    QCOMPARE(qgetenv(kVariable), QByteArray("xcb;wayland"));
#else
    QVERIFY(!qEnvironmentVariableIsSet(kVariable));
#endif
}

void TestQtPlatform::choose_setByTheUser_kept()
{
    const auto restore = Restored();
    qputenv(kVariable, "wayland");
    ChooseQtPlatform();
    QCOMPARE(qgetenv(kVariable), QByteArray("wayland"));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestQtPlatform)
#include "test_QtPlatform.moc"
