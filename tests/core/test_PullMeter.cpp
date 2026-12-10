#include <QList>
#include <QTest>

#include "core/PullMeter.h"

namespace tsuzuku {

// docs/milestones/M27-display-and-switching.md, 設計重點 7.5: pulling on past
// the reading mode's end (or start), by the times given (ms).
class TestPullMeter : public QObject {
    Q_OBJECT

private slots:
    void pull_runThatGotToTheEnd_pullsNothing();
    void pull_afterAPause_pullsByWhatItWouldScroll();
    void pull_oneRun_atMostHalf();
    void pull_enoughRuns_fullAndNoMore();
    void getShift_pulled_furtherSlowerAndAFifthWhenFull();
    void isDueToSpringBack_halfASecondWithoutInput_true();
    void pull_otherWay_springsBackAtOnce();
    void scrolled_whilePulled_springsBackAtOnce();
    void reset_pulled_nothingPulledUntilAPause();
    void isPaused_aTenthOfASecondWithoutInput_true();
};

void TestPullMeter::pull_runThatGotToTheEnd_pullsNothing()
{
    // The run that scrolled the pages to the end pulls nothing: a wheel
    // turned on, a key held down, a swipe with its inertia; inputs less than
    // 0.1 s apart. So scrolling fast to the end neither goes to the next
    // folder nor moves the pages.
    PullMeter meter;
    meter.Scrolled(1000);
    for (qint64 now = 1050; now <= 2000; now += 50) {  // a key held down
        QVERIFY(!meter.Pull(1, 100, now));
    }
    QVERIFY(!meter.Pull(1, 100, 2099));  // 99 ms after: the same run
    QCOMPARE(meter.GetProgress(), 0.0);
    QCOMPARE(meter.GetDirection(), 0);
    QCOMPARE(meter.GetShift(1000), 0.0);
    QVERIFY(!meter.IsDueToSpringBack(10000));
}

void TestPullMeter::pull_afterAPause_pullsByWhatItWouldScroll()
{
    // Paused 0.1 s, the next run pulls, by what it would have scrolled; on in
    // that run, on. Past the start (up) as past the end. The first input
    // ever is a run of its own.
    PullMeter meter;
    meter.Scrolled(1000);
    QVERIFY(!meter.Pull(1, 60, 1100));
    QCOMPARE(meter.GetProgress(), 60.0 / PullMeter::kFullPull);
    QCOMPARE(meter.GetDirection(), 1);
    QVERIFY(!meter.Pull(1, 60, 1150));
    QCOMPARE(meter.GetProgress(), 120.0 / PullMeter::kFullPull);

    PullMeter up;
    QVERIFY(!up.Pull(-1, 90, 0));
    QCOMPARE(up.GetProgress(), 90.0 / PullMeter::kFullPull);
    QCOMPARE(up.GetDirection(), -1);
    // Nothing for nothing.
    QVERIFY(!up.Pull(-1, 0, 500));
    QCOMPARE(up.GetProgress(), 90.0 / PullMeter::kFullPull);
}

void TestPullMeter::pull_oneRun_atMostHalf()
{
    // A run pulls at most half: never full at once. A screen (Space,
    // PageDown) is half; a key held down or a wheel turned on, half and no
    // more.
    PullMeter screen;
    QVERIFY(!screen.Pull(1, 800, 0));
    QCOMPARE(screen.GetProgress(), 0.5);
    QVERIFY(!screen.Pull(1, 100, 50));
    QCOMPARE(screen.GetProgress(), 0.5);

    PullMeter held;
    for (qint64 now = 0; now <= 600; now += 30) {
        QVERIFY(!held.Pull(1, 40, now));
    }
    QCOMPARE(held.GetProgress(), 0.5);
}

void TestPullMeter::pull_enoughRuns_fullAndNoMore()
{
    // Full: Pull() says so, to go to the folder. Space twice; the wheel a
    // step (about 100 pixels) at a time three times; a touchpad 300 pixels
    // in two swipes (16 ms apart, with their inertia). Never more than full.
    PullMeter space;
    QVERIFY(!space.Pull(1, 800, 0));
    QVERIFY(space.Pull(1, 800, 200));
    QCOMPARE(space.GetProgress(), 1.0);

    PullMeter wheel;
    QVERIFY(!wheel.Pull(1, 100, 0));
    QVERIFY(!wheel.Pull(1, 100, 150));
    QVERIFY(wheel.Pull(1, 100, 300));

    PullMeter touchpad;
    for (qint64 now = 0; now < 160; now += 16) {  // ten events of 15 pixels
        QVERIFY(!touchpad.Pull(1, 15, now));
    }
    QCOMPARE(touchpad.GetProgress(), 0.5);
    bool full = false;
    for (qint64 now = 400; now < 560; now += 16) {
        full = touchpad.Pull(1, 15, now);
    }
    QVERIFY(full);
    QVERIFY(touchpad.Pull(1, 100, 1000));
    QCOMPARE(touchpad.GetProgress(), 1.0);
    QCOMPARE(touchpad.GetShift(1000), 1000 * PullMeter::kMaxShiftRatio);
}

void TestPullMeter::getShift_pulled_furtherSlowerAndAFifthWhenFull()
{
    // The pages move further as it is pulled, less at each step (harder to
    // pull on), a fifth of the view's height when full, never more.
    PullMeter meter;
    QCOMPARE(meter.GetShift(1000), 0.0);
    QList<double> shifts{0.0};
    for (int run = 1; run <= 6; ++run) {
        meter.Pull(1, 50, run * 200);
        shifts.append(meter.GetShift(1000));
    }
    QCOMPARE(meter.GetProgress(), 1.0);
    QCOMPARE(PullMeter::kMaxShiftRatio, 0.2);
    QCOMPARE(shifts.last(), 200.0);
    for (qsizetype i = 1; i < shifts.size(); ++i) {
        QVERIFY2(shifts[i] > shifts[i - 1], qPrintable(QString::number(i)));
        QVERIFY2(shifts[i] <= 200.0, qPrintable(QString::number(i)));
        if (i >= 2) {
            QVERIFY2(shifts[i] - shifts[i - 1] < shifts[i - 1] - shifts[i - 2],
                     qPrintable(QString::number(i)));
        }
    }
    QCOMPARE(meter.GetShift(500), 100.0);  // of the view's height
}

void TestPullMeter::isDueToSpringBack_halfASecondWithoutInput_true()
{
    // Pulled and left 0.5 s: back. Each input waits again, also one of a run
    // that pulls no more (half pulled, the wheel turned on).
    PullMeter meter;
    QVERIFY(!meter.IsDueToSpringBack(10000));  // nothing pulled
    meter.Pull(1, 100, 1000);
    QVERIFY(!meter.IsDueToSpringBack(1499));
    QVERIFY(meter.IsDueToSpringBack(1500));
    meter.Pull(1, 100, 1050);  // 50 more: half
    QCOMPARE(meter.GetProgress(), 0.5);
    QVERIFY(!meter.IsDueToSpringBack(1549));
    meter.Pull(1, 100, 1100);  // no more
    QCOMPARE(meter.GetProgress(), 0.5);
    QVERIFY(!meter.IsDueToSpringBack(1599));
    QVERIFY(meter.IsDueToSpringBack(1600));
}

void TestPullMeter::pull_otherWay_springsBackAtOnce()
{
    // Pulled down past the end, then up past the start (a folder all in
    // view, at both ends): back at once; that run pulls nothing, the next
    // one pulls up.
    PullMeter meter;
    meter.Pull(1, 100, 0);
    QVERIFY(!meter.Pull(-1, 100, 300));
    QCOMPARE(meter.GetProgress(), 0.0);
    QCOMPARE(meter.GetDirection(), 0);
    QVERIFY(!meter.Pull(-1, 100, 350));
    QCOMPARE(meter.GetProgress(), 0.0);
    QVERIFY(!meter.Pull(-1, 100, 500));
    QCOMPARE(meter.GetDirection(), -1);
    QCOMPARE(meter.GetProgress(), 100.0 / PullMeter::kFullPull);
}

void TestPullMeter::scrolled_whilePulled_springsBackAtOnce()
{
    // Pulled, the pages scrolled the other way (up from the end): back at
    // once. Down to the end again in that run, it pulls nothing.
    PullMeter meter;
    meter.Pull(1, 100, 0);
    meter.Scrolled(300);
    QCOMPARE(meter.GetProgress(), 0.0);
    QCOMPARE(meter.GetDirection(), 0);
    QVERIFY(!meter.IsDueToSpringBack(10000));
    QVERIFY(!meter.Pull(1, 100, 350));
    QCOMPARE(meter.GetProgress(), 0.0);
}

void TestPullMeter::reset_pulled_nothingPulledUntilAPause()
{
    // Sprung back, or gone to the folder: nothing pulled, and the rest of the
    // run pulls nothing (a key still held down does not pull on past the end
    // of a short folder gone to); after a pause, pulled again.
    PullMeter meter;
    meter.Pull(1, 100, 0);
    meter.Reset();
    QCOMPARE(meter.GetProgress(), 0.0);
    QCOMPARE(meter.GetDirection(), 0);
    QCOMPARE(meter.GetShift(1000), 0.0);
    QVERIFY(!meter.IsDueToSpringBack(10000));
    QVERIFY(!meter.Pull(1, 100, 50));
    QCOMPARE(meter.GetProgress(), 0.0);
    QVERIFY(!meter.Pull(1, 100, 200));
    QCOMPARE(meter.GetProgress(), 100.0 / PullMeter::kFullPull);
}

void TestPullMeter::isPaused_aTenthOfASecondWithoutInput_true()
{
    // Whether the next input begins a run: before any, and 0.1 s after the
    // last one, whether it scrolled, pulled or not (nothing to pull).
    PullMeter meter;
    QVERIFY(meter.IsPaused(0));
    meter.Scrolled(1000);
    QVERIFY(!meter.IsPaused(1099));
    QVERIFY(meter.IsPaused(1100));
    QVERIFY(!meter.Pull(1, 0, 1100));
    QCOMPARE(meter.GetProgress(), 0.0);
    QVERIFY(!meter.IsPaused(1199));
    QVERIFY(meter.IsPaused(1200));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestPullMeter)
#include "test_PullMeter.moc"
