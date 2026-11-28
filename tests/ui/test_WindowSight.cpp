#include <QSignalSpy>
#include <QTest>
#include <QWidget>
#include <QWindow>

#include <memory>

#include "ui/WindowSight.h"

namespace tsuzuku {

// Whether the window a widget is in is out of sight, to pause an animation
// (docs/milestones/M19-linux-cross-platform.md, 平台差異的調查 P3).
class TestWindowSight : public QObject {
    Q_OBJECT

private slots:
    void isOutOfSight_shownWindow_no();
    void isOutOfSight_minimized_yesAndToldBothWays();
    void isOutOfSight_notShownBySystem_yesAndToldBothWays();
    void isOutOfSight_drawnOffScreen_no();
    void isOutOfSight_widgetMovedIntoAnotherWindow_followsThatOne();
};

void TestWindowSight::isOutOfSight_shownWindow_no()
{
    QWidget window;
    auto* child = new QWidget(&window);
    auto* sight = new WindowSight(child);  // owned by child, as the panels do
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!sight->IsOutOfSight());
}

void TestWindowSight::isOutOfSight_minimized_yesAndToldBothWays()
{
    QWidget window;
    auto* child = new QWidget(&window);
    auto* sight = new WindowSight(child);  // owned by child, as the panels do
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QSignalSpy changed(sight, &WindowSight::Changed);
    window.setWindowState(Qt::WindowMinimized);
    QVERIFY(sight->IsOutOfSight());
    QVERIFY(changed.count() > 0);
    changed.clear();
    window.setWindowState(Qt::WindowNoState);
    QTRY_VERIFY(!sight->IsOutOfSight());
    QVERIFY(changed.count() > 0);
}

void TestWindowSight::isOutOfSight_notShownBySystem_yesAndToldBothWays()
{
    // Not shown by the system (QWindow::isExposed()): as Wayland has a
    // window minimized (the program is not told so), or macOS one wholly
    // covered. Here: the window hidden.
    QWidget window;
    auto* child = new QWidget(&window);
    auto* sight = new WindowSight(child);  // owned by child, as the panels do
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QSignalSpy changed(sight, &WindowSight::Changed);
    window.hide();
    QTRY_VERIFY(!window.windowHandle()->isExposed());
    QVERIFY(sight->IsOutOfSight());
    QVERIFY(changed.count() > 0);
    changed.clear();
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    QVERIFY(!sight->IsOutOfSight());
    QVERIFY(changed.count() > 0);
}

void TestWindowSight::isOutOfSight_drawnOffScreen_no()
{
    // Drawn in memory for a screenshot (--screenshot): never shown by the
    // system, yet not out of sight.
    QWidget window;
    window.setAttribute(Qt::WA_DontShowOnScreen);
    auto* child = new QWidget(&window);
    auto* sight = new WindowSight(child);  // owned by child, as the panels do
    window.show();
    QVERIFY(window.isVisible());
    QVERIFY(!sight->IsOutOfSight());
}

void TestWindowSight::isOutOfSight_widgetMovedIntoAnotherWindow_followsThatOne()
{
    QWidget first;
    auto* child = new QWidget(&first);
    auto* sight = new WindowSight(child);  // owned by child, as the panels do
    first.show();
    QVERIFY(QTest::qWaitForWindowExposed(&first));
    QWidget second;
    second.show();
    QVERIFY(QTest::qWaitForWindowExposed(&second));
    child->setParent(&second);
    child->show();
    QSignalSpy changed(sight, &WindowSight::Changed);
    first.setWindowState(Qt::WindowMinimized);
    QVERIFY(!sight->IsOutOfSight());
    second.setWindowState(Qt::WindowMinimized);
    QVERIFY(sight->IsOutOfSight());
    QVERIFY(changed.count() > 0);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestWindowSight)
#include "test_WindowSight.moc"
