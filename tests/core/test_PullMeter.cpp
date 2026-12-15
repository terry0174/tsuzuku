#include <QTest>

#include "core/PullMeter.h"

namespace tsuzuku {

// docs/milestones/M27-display-and-switching.md, 設計重點 7 (M27-02): pulling
// on past the reading mode's end (or before its start) by dragging the
// pages; what it shows, a layer over them (M27-10).
class TestPullMeter : public QObject {
    Q_OBJECT

private slots:
    void getProgress_draggedPast_fullAtAnEighthOfTheView_data();
    void getProgress_draggedPast_fullAtAnEighthOfTheView();
    void getEntry_progress_inQuicklyThenSlowerThereWhenFull_data();
    void getEntry_progress_inQuicklyThenSlowerThereWhenFull();
    void getFade_progress_goneByAFifthOfFull_data();
    void getFade_progress_goneByAFifthOfFull();
    void getProgress_noView_nothingPulled();
};

void TestPullMeter::getProgress_draggedPast_fullAtAnEighthOfTheView_data()
{
    // A view 400 high: full when dragged past by 50, either way (past the
    // end above 0, before the start below 0). M27-10: an eighth of the view
    // (a quarter before).
    QTest::addColumn<double>("past");
    QTest::addColumn<double>("progress");
    QTest::addColumn<bool>("full");

    QTest::newRow("not pulled") << 0.0 << 0.0 << false;
    QTest::newRow("a quarter") << 12.5 << 0.25 << false;
    QTest::newRow("half") << 25.0 << 0.5 << false;
    QTest::newRow("just short") << 49.5 << 0.99 << false;
    QTest::newRow("full") << 50.0 << 1.0 << true;
    QTest::newRow("further") << 300.0 << 1.0 << true;
    QTest::newRow("half before the start") << -25.0 << 0.5 << false;
    QTest::newRow("full before the start") << -50.0 << 1.0 << true;
}

void TestPullMeter::getProgress_draggedPast_fullAtAnEighthOfTheView()
{
    QFETCH(double, past);
    QFETCH(double, progress);
    QFETCH(bool, full);
    QCOMPARE(PullMeter::GetProgress(past, 400), progress);
    QCOMPARE(PullMeter::IsFull(past, 400), full);
}

void TestPullMeter::getEntry_progress_inQuicklyThenSlowerThereWhenFull_data()
{
    // How far the layer has come in of its way, as the pull goes on (M27-10):
    // quickly at first, slower on (1 - (1 - p)^2), there when full.
    QTest::addColumn<double>("progress");
    QTest::addColumn<double>("entry");

    QTest::newRow("not pulled") << 0.0 << 0.0;
    QTest::newRow("a quarter") << 0.25 << 0.4375;
    QTest::newRow("half") << 0.5 << 0.75;
    QTest::newRow("three quarters") << 0.75 << 0.9375;
    QTest::newRow("full") << 1.0 << 1.0;
    QTest::newRow("beyond") << 1.5 << 1.0;
    QTest::newRow("below") << -0.5 << 0.0;
}

void TestPullMeter::getEntry_progress_inQuicklyThenSlowerThereWhenFull()
{
    QFETCH(double, progress);
    QFETCH(double, entry);
    QCOMPARE(PullMeter::GetEntry(progress), entry);
}

void TestPullMeter::getFade_progress_goneByAFifthOfFull_data()
{
    // How far the text of the block pulled has faded out (M27-10): gone by a
    // fifth of full, before the layer comes over it.
    QTest::addColumn<double>("progress");
    QTest::addColumn<double>("fade");

    QTest::newRow("not pulled") << 0.0 << 0.0;
    QTest::newRow("a tenth") << 0.1 << 0.5;
    QTest::newRow("a fifth") << 0.2 << 1.0;
    QTest::newRow("half") << 0.5 << 1.0;
    QTest::newRow("below") << -0.5 << 0.0;
}

void TestPullMeter::getFade_progress_goneByAFifthOfFull()
{
    QFETCH(double, progress);
    QFETCH(double, fade);
    QCOMPARE(PullMeter::GetFade(progress), fade);
}

void TestPullMeter::getProgress_noView_nothingPulled()
{
    QCOMPARE(PullMeter::GetProgress(100, 0), 0.0);
    QVERIFY(!PullMeter::IsFull(100, 0));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestPullMeter)
#include "test_PullMeter.moc"
