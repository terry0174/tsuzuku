#include <QTest>

#include "core/PullMeter.h"

namespace tsuzuku {

// docs/milestones/M27-display-and-switching.md, 設計重點 7 (M27-02): pulling
// the reading mode's pages on past their end (or before their start) by
// dragging them.
class TestPullMeter : public QObject {
    Q_OBJECT

private slots:
    void getProgress_draggedPast_fullAtAQuarterOfTheView_data();
    void getProgress_draggedPast_fullAtAQuarterOfTheView();
    void getShift_draggedPast_halfAsFarAtMostTheMostThereBeforeFull_data();
    void getShift_draggedPast_halfAsFarAtMostTheMostThereBeforeFull();
    void getProgressAndShift_noView_nothingPulled();
};

void TestPullMeter::getProgress_draggedPast_fullAtAQuarterOfTheView_data()
{
    // A view 400 high: full when dragged past by 100, either way (past the
    // end above 0, before the start below 0).
    QTest::addColumn<double>("past");
    QTest::addColumn<double>("progress");
    QTest::addColumn<bool>("full");

    QTest::newRow("not pulled") << 0.0 << 0.0 << false;
    QTest::newRow("a quarter") << 25.0 << 0.25 << false;
    QTest::newRow("half") << 50.0 << 0.5 << false;
    QTest::newRow("just short") << 99.5 << 0.995 << false;
    QTest::newRow("full") << 100.0 << 1.0 << true;
    QTest::newRow("further") << 300.0 << 1.0 << true;
    QTest::newRow("half before the start") << -50.0 << 0.5 << false;
    QTest::newRow("full before the start") << -100.0 << 1.0 << true;
}

void TestPullMeter::getProgress_draggedPast_fullAtAQuarterOfTheView()
{
    QFETCH(double, past);
    QFETCH(double, progress);
    QFETCH(bool, full);
    QCOMPARE(PullMeter::GetProgress(past, 400), progress);
    QCOMPARE(PullMeter::IsFull(past, 400), full);
}

void TestPullMeter::getShift_draggedPast_halfAsFarAtMostTheMostThereBeforeFull_data()
{
    // A view 400 high (full 100 past): the pages move half as far as the
    // drag (harder to pull than to scroll), at most as far as given (the
    // reading mode's room for its progress bar, M27-05; a fifth of the view
    // before), the way it is dragged. Given more than half of 75 (three
    // quarters of full), faster, there by 75; as fast as the drag at most.
    QTest::addColumn<double>("past");
    QTest::addColumn<double>("most");
    QTest::addColumn<double>("shift");

    QTest::newRow("not pulled") << 0.0 << 36.0 << 0.0;
    QTest::newRow("past the end") << 40.0 << 36.0 << 20.0;
    QTest::newRow("at most") << 72.0 << 36.0 << 36.0;
    QTest::newRow("no further") << 500.0 << 36.0 << 36.0;
    QTest::newRow("before the start") << -40.0 << 36.0 << -20.0;
    QTest::newRow("before the start, at most") << -500.0 << 36.0 << -36.0;
    QTest::newRow("far: faster") << 50.0 << 60.0 << 40.0;
    QTest::newRow("far: there by three quarters") << 75.0 << 60.0 << 60.0;
    QTest::newRow("farther: as the drag") << 80.0 << 150.0 << 80.0;
    QTest::newRow("farther: at most") << 200.0 << 150.0 << 150.0;
    QTest::newRow("nowhere to go") << 100.0 << 0.0 << 0.0;
}

void TestPullMeter::getShift_draggedPast_halfAsFarAtMostTheMostThereBeforeFull()
{
    QFETCH(double, past);
    QFETCH(double, most);
    QFETCH(double, shift);
    QCOMPARE(PullMeter::GetShift(past, most, 400), shift);
}

void TestPullMeter::getProgressAndShift_noView_nothingPulled()
{
    QCOMPARE(PullMeter::GetProgress(100, 0), 0.0);
    QVERIFY(!PullMeter::IsFull(100, 0));
    QCOMPARE(PullMeter::GetShift(100, 0, 0), 0.0);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestPullMeter)
#include "test_PullMeter.moc"
