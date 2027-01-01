#include "ui/ReadingHistoryText.h"

#include <QCoreApplication>
#include <QLocale>

namespace tsuzuku {

namespace {

// The locale of the interface's language, as its translation says which: the
// names of the days and the months.
QLocale InterfaceLocale()
{
    return QLocale(QCoreApplication::translate(
        "ReadingHistoryText", "en",
        "The locale of this language: the names of the days and the months of the reading "
        "history's headings"));
}

}  // namespace

QString HistoryTimeText(const QDateTime& updated, const QDateTime& now)
{
    if (!updated.isValid()) {
        return QString();
    }
    const QDateTime local = updated.toLocalTime();
    const QDate today = now.toLocalTime().date();
    const QDate day = local.date();
    if (day == today) {
        return QCoreApplication::translate("ReadingHistoryText", "Today %1")
            .arg(local.toString(QStringLiteral("HH:mm")));
    }
    if (day == today.addDays(-1)) {
        return QCoreApplication::translate("ReadingHistoryText", "Yesterday");
    }
    // In the interface's language, as the manager's headings: Dec 22 in
    // English, 12/22 as a short date is written in Chinese (2025/1/5), the
    // year left out in this one (docs/milestones/M33-interface-languages.md,
    // R4-U39).
    return InterfaceLocale().toString(
        day, day.year() == today.year()
                 ? QCoreApplication::translate(
                       "ReadingHistoryText", "MMM d",
                       "QDate's format: the month and the day, short (the welcome screen)")
                 : QCoreApplication::translate(
                       "ReadingHistoryText", "MMM d, yyyy",
                       "QDate's format: the month, the day and the year, short (the welcome "
                       "screen)"));
}

QString HistoryDayText(const QDate& day, const QDate& today)
{
    if (!day.isValid()) {
        return QCoreApplication::translate("ReadingHistoryText", "Earlier");
    }
    // The names of the days and the months in the interface's language.
    const QLocale locale = InterfaceLocale();
    const QString weekday = locale.toString(day, QStringLiteral("dddd"));
    const QString date = locale.toString(
        day, day.year() == today.year()
                 ? QCoreApplication::translate("ReadingHistoryText", "MMMM d",
                                               "QDate's format: the month and the day")
                 : QCoreApplication::translate("ReadingHistoryText", "MMMM d, yyyy",
                                               "QDate's format: the month, the day and the year"));
    if (day == today) {
        return QCoreApplication::translate("ReadingHistoryText", "Today - %1, %2",
                                           "%1 the day of the week, %2 the date")
            .arg(weekday, date);
    }
    if (day == today.addDays(-1)) {
        return QCoreApplication::translate("ReadingHistoryText", "Yesterday - %1, %2",
                                           "%1 the day of the week, %2 the date")
            .arg(weekday, date);
    }
    return QCoreApplication::translate("ReadingHistoryText", "%1, %2",
                                       "%1 the day of the week, %2 the date")
        .arg(weekday, date);
}

QString HistoryClockText(const QDateTime& updated)
{
    return updated.isValid() ? updated.toLocalTime().toString(QStringLiteral("HH:mm")) : QString();
}

QString HistoryPageText(const ReadingHistory::Entry& entry)
{
    if (entry.finished) {
        // Read to the end, in place of the page (M30-15).
        return QCoreApplication::translate("ReadingHistoryText", "Finished",
                                           "a book read to its end, in place of its page");
    }
    return QStringLiteral("%1 / %2").arg(entry.page_index + 1).arg(entry.page_count);
}

}  // namespace tsuzuku
