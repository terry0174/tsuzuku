#include <QTest>
#include <QWidget>

#include "ui/ShowAnimation.h"

namespace tsuzuku {

// The animation itself is the system's (Windows: DWM), seen only on a real
// screen: the efficiency comparison measures it (docs/milestones/
// M19.5-quality.md, 決定 15). Here: the window is shown all the same.
class TestShowAnimation : public QObject {
    Q_OBJECT

private slots:
    void showWithoutAnimation_window_isShown()
    {
        QWidget window;
        window.resize(200, 100);
        ShowWithoutAnimation(&window);
        QVERIFY(window.isVisible());
        QVERIFY(QTest::qWaitForWindowExposed(&window));
    }

    void showWithoutAnimation_drawnInMemory_isShownAsShowDoes()
    {
        QWidget window;
        window.setAttribute(Qt::WA_DontShowOnScreen);  // --screenshot
        window.resize(200, 100);
        ShowWithoutAnimation(&window);
        QVERIFY(window.isVisible());
    }
};

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestShowAnimation)
#include "test_ShowAnimation.moc"
