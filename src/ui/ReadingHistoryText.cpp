#include "ui/ReadingHistoryText.h"

#include <QCoreApplication>

namespace tsuzuku {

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
    // As the system writes a short date in Taiwan (2025/1/5), the year left
    // out in this one.
    return day.year() == today.year() ? day.toString(QStringLiteral("M/d"))
                                      : day.toString(QStringLiteral("yyyy/M/d"));
}

QString HistoryPageText(const ReadingHistory::Entry& entry)
{
    return QStringLiteral("%1 / %2").arg(entry.page_index + 1).arg(entry.page_count);
}

QString HistoryModeText(ReadingHistory::Mode mode)
{
    switch (mode) {
        case ReadingHistory::Mode::Preview:
            return QCoreApplication::translate("ReadingHistoryText", "Preview");
        case ReadingHistory::Mode::Reading:
            return QCoreApplication::translate("ReadingHistoryText", "Reading");
    }
    return QString();
}

}  // namespace tsuzuku
