#include <QCoreApplication>
#include <QDateTime>
#include <QString>
#include <QTest>
#include <QTranslator>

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
    void timeText_chinese_theMonthAndDayInFigures();
    void pageText_isThePageOfThePages();
    void pageText_readToTheEnd_saysSo();
    // docs/milestones/M30-startup-history.md, M30-02.
    void dayText_today_saysSoWithTheDayAndTheDate();
    void dayText_yesterday_saysSoWithTheDayAndTheDate();
    void dayText_earlierThisYear_theDayAndTheDate();
    void dayText_anotherYear_hasTheYear();
    void dayText_notKnown_earlier();
    void dayText_chinese_asTheMockUps();
    void clockText_theLocalHoursAndMinutes();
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
    // In the interface's language, as the reading history manager's headings:
    // the month's name in English, not 12/22, which some read as the 12th of
    // the 22nd month (docs/milestones/M33-interface-languages.md, R4-U39).
    const QDateTime now = At(2026, 12, 24);
    QCOMPARE(HistoryTimeText(At(2026, 12, 22), now), QStringLiteral("Dec 22"));
    QCOMPARE(HistoryTimeText(At(2026, 1, 5), now), QStringLiteral("Jan 5"));
    // Later than now (the clock set back): its day, not today's.
    QCOMPARE(HistoryTimeText(At(2026, 12, 26), now), QStringLiteral("Dec 26"));
}

void TestReadingHistoryText::timeText_anotherYear_hasTheYear()
{
    QCOMPARE(HistoryTimeText(At(2025, 12, 22), At(2026, 12, 24)), QStringLiteral("Dec 22, 2025"));
    QCOMPARE(HistoryTimeText(At(2025, 1, 5), At(2026, 1, 20)), QStringLiteral("Jan 5, 2025"));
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

void TestReadingHistoryText::timeText_chinese_theMonthAndDayInFigures()
{
    // As the system writes a short date in Chinese (2025/1/5), the year left
    // out in this one (R4-U39: each language its own way).
    for (const QString& language : {QStringLiteral("zh_TW"), QStringLiteral("zh_CN")}) {
        QTranslator translator;
        QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_%1.qm").arg(language)));
        QCoreApplication::installTranslator(&translator);
        const QDateTime now = At(2026, 12, 24, 22, 0);
        const QString this_year = HistoryTimeText(At(2026, 12, 22), now);
        const QString january = HistoryTimeText(At(2026, 1, 5), now);
        const QString last_year = HistoryTimeText(At(2025, 1, 5), now);
        const QString today = HistoryTimeText(At(2026, 12, 24, 21, 5), now);
        QCoreApplication::removeTranslator(&translator);
        QCOMPARE(this_year, QStringLiteral("12/22"));
        QCOMPARE(january, QStringLiteral("1/5"));
        QCOMPARE(last_year, QStringLiteral("2025/1/5"));
        QCOMPARE(today, QStringLiteral("今天 21:05"));
    }
}

void TestReadingHistoryText::pageText_isThePageOfThePages()
{
    ReadingHistory::Entry entry;
    entry.page_index = 11;
    entry.page_count = 180;
    QCOMPARE(HistoryPageText(entry), QStringLiteral("12 / 180"));
}

void TestReadingHistoryText::pageText_readToTheEnd_saysSo()
{
    // docs/milestones/M30-startup-history.md, M30-15: in place of the page
    // (the History menu, the welcome screen, the reading history manager).
    ReadingHistory::Entry entry;
    entry.page_index = 179;
    entry.page_count = 180;
    entry.finished = true;
    QCOMPARE(HistoryPageText(entry), QStringLiteral("Finished"));
}

void TestReadingHistoryText::dayText_today_saysSoWithTheDayAndTheDate()
{
    const QDate today(2026, 12, 25);
    QCOMPARE(HistoryDayText(today, today), QStringLiteral("Today - Friday, December 25"));
}

void TestReadingHistoryText::dayText_yesterday_saysSoWithTheDayAndTheDate()
{
    QCOMPARE(HistoryDayText(QDate(2026, 12, 24), QDate(2026, 12, 25)),
             QStringLiteral("Yesterday - Thursday, December 24"));
    QCOMPARE(HistoryDayText(QDate(2026, 12, 31), QDate(2027, 1, 1)),  // last year's
             QStringLiteral("Yesterday - Thursday, December 31, 2026"));
}

void TestReadingHistoryText::dayText_earlierThisYear_theDayAndTheDate()
{
    QCOMPARE(HistoryDayText(QDate(2026, 12, 22), QDate(2026, 12, 25)),
             QStringLiteral("Tuesday, December 22"));
}

void TestReadingHistoryText::dayText_anotherYear_hasTheYear()
{
    QCOMPARE(HistoryDayText(QDate(2025, 12, 3), QDate(2026, 12, 25)),
             QStringLiteral("Wednesday, December 3, 2025"));
}

void TestReadingHistoryText::dayText_notKnown_earlier()
{
    QCOMPARE(HistoryDayText(QDate(), QDate(2026, 12, 25)), QStringLiteral("Earlier"));
}

void TestReadingHistoryText::dayText_chinese_asTheMockUps()
{
    // The mock-ups chosen (look D): 「今天 - 星期五 12月25日」, the date before
    // the day of the week otherwise.
    QTranslator translator;
    QVERIFY(translator.load(QStringLiteral(":/i18n/tsuzuku_zh_TW.qm")));
    QCoreApplication::installTranslator(&translator);
    const QDate today(2026, 12, 25);
    const QString today_text = HistoryDayText(today, today);
    const QString yesterday = HistoryDayText(QDate(2026, 12, 24), today);
    const QString earlier = HistoryDayText(QDate(2026, 12, 22), today);
    const QString last_year = HistoryDayText(QDate(2025, 12, 3), today);
    const QString unknown = HistoryDayText(QDate(), today);
    QCoreApplication::removeTranslator(&translator);
    QCOMPARE(today_text, QStringLiteral("今天 - 星期五 12月25日"));
    QCOMPARE(yesterday, QStringLiteral("昨天 - 星期四 12月24日"));
    QCOMPARE(earlier, QStringLiteral("12月22日 星期二"));
    QCOMPARE(last_year, QStringLiteral("2025年12月3日 星期三"));
    QCOMPARE(unknown, QStringLiteral("更早"));
}

void TestReadingHistoryText::clockText_theLocalHoursAndMinutes()
{
    QCOMPARE(HistoryClockText(At(2026, 12, 24, 21, 5)), QStringLiteral("21:05"));
    QCOMPARE(HistoryClockText(At(2026, 12, 24, 8, 7)), QStringLiteral("08:07"));
    QCOMPARE(HistoryClockText(At(2026, 12, 24, 21, 5).toUTC()), QStringLiteral("21:05"));
    QVERIFY(HistoryClockText(QDateTime()).isEmpty());
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestReadingHistoryText)
#include "test_ReadingHistoryText.moc"
