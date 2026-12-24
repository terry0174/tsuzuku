#include <QDateTime>
#include <QString>
#include <QTest>

#include "ui/ReadingHistoryText.h"

namespace tsuzuku {

namespace {

// A local time.
QDateTime At(int year, int month, int day, int hour = 12, int minute = 0)
{
    return QDateTime(QDate(year, month, day), QTime(hour, minute));
}

}  // namespace

class TestReadingHistoryText : public QObject {
    Q_OBJECT

private slots:
    void timeText_today_isTheTime();
    void timeText_yesterday_saysSo();
    void timeText_earlierThisYear_isTheMonthAndDay();
    void timeText_anotherYear_hasTheYear();
    void timeText_utc_isShownInLocalTime();
    void timeText_notKnown_isEmpty();
    void pageText_isThePageOfThePages();
    void modeText_eachMode_hasItsName();
};

void TestReadingHistoryText::timeText_today_isTheTime()
{
    // docs/milestones/M30-startup-history.md, 設計重點 2.6.
    const QDateTime now = At(2026, 12, 24, 21, 30);
    QCOMPARE(HistoryTimeText(At(2026, 12, 24, 21, 5), now), QStringLiteral("Today 21:05"));
    QCOMPARE(HistoryTimeText(At(2026, 12, 24, 0, 0), now), QStringLiteral("Today 00:00"));
    QCOMPARE(HistoryTimeText(At(2026, 12, 24, 8, 7), now), QStringLiteral("Today 08:07"));
}

void TestReadingHistoryText::timeText_yesterday_saysSo()
{
    QCOMPARE(HistoryTimeText(At(2026, 12, 23, 23, 59), At(2026, 12, 24, 0, 5)),
             QStringLiteral("Yesterday"));
    // Over the turn of the year, too.
    QCOMPARE(HistoryTimeText(At(2026, 12, 31, 22, 0), At(2027, 1, 1, 9, 0)),
             QStringLiteral("Yesterday"));
}

void TestReadingHistoryText::timeText_earlierThisYear_isTheMonthAndDay()
{
    const QDateTime now = At(2026, 12, 24);
    QCOMPARE(HistoryTimeText(At(2026, 12, 22), now), QStringLiteral("12/22"));
    QCOMPARE(HistoryTimeText(At(2026, 1, 5), now), QStringLiteral("1/5"));
    // Later than now (the clock set back): its day, not today's.
    QCOMPARE(HistoryTimeText(At(2026, 12, 26), now), QStringLiteral("12/26"));
}

void TestReadingHistoryText::timeText_anotherYear_hasTheYear()
{
    QCOMPARE(HistoryTimeText(At(2025, 12, 22), At(2026, 12, 24)), QStringLiteral("2025/12/22"));
    QCOMPARE(HistoryTimeText(At(2025, 1, 5), At(2026, 1, 20)), QStringLiteral("2025/1/5"));
}

void TestReadingHistoryText::timeText_utc_isShownInLocalTime()
{
    // The history keeps UTC: shown as the local clock says.
    const QDateTime local = At(2026, 12, 24, 21, 5);
    QCOMPARE(HistoryTimeText(local.toUTC(), At(2026, 12, 24, 22, 0)),
             QStringLiteral("Today 21:05"));
}

void TestReadingHistoryText::timeText_notKnown_isEmpty()
{
    QVERIFY(HistoryTimeText(QDateTime(), At(2026, 12, 24)).isEmpty());
}

void TestReadingHistoryText::pageText_isThePageOfThePages()
{
    ReadingHistory::Entry entry;
    entry.page_index = 11;
    entry.page_count = 180;
    QCOMPARE(HistoryPageText(entry), QStringLiteral("12 / 180"));
}

void TestReadingHistoryText::modeText_eachMode_hasItsName()
{
    QCOMPARE(HistoryModeText(ReadingHistory::Mode::Preview), QStringLiteral("Preview"));
    QCOMPARE(HistoryModeText(ReadingHistory::Mode::Reading), QStringLiteral("Reading"));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestReadingHistoryText)
#include "test_ReadingHistoryText.moc"
