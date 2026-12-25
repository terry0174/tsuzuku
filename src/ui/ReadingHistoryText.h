#pragma once

#include <QDate>
#include <QDateTime>
#include <QString>

#include "library/ReadingHistory.h"

namespace tsuzuku {

// How many entries of the reading history the History menu and the welcome
// screen list, the newest (docs/milestones/M30-startup-history.md, 設計重點
// 2.2, 3.2); the whole history has the rest.
inline constexpr int kRecentHistoryEntries = 10;

// When an entry was read, as the welcome screen shows it (設計重點 2.6), in
// local time: today's "Today 21:05", yesterday's "Yesterday", earlier ones
// of this year "12/22", of other years "2025/12/22"; now is the time it is
// now. Empty when not known (written before the time was kept).
QString HistoryTimeText(const QDateTime& updated, const QDateTime& now);

// The heading of the entries read on day in the whole history (M30-02):
// "Today - Friday, December 25", "Yesterday - Thursday, December 24",
// earlier ones "Tuesday, December 22", of other years "Wednesday, December
// 3, 2025" (in Chinese 「今天 - 星期五 12月25日」, 「12月22日 星期二」,
// 「2025年12月3日 星期三」); today is the day it is now. "Earlier" for the
// entries whose time is not known: day invalid.
QString HistoryDayText(const QDate& day, const QDate& today);

// The time of day an entry was read, in local time: "21:05". Empty when not
// known.
QString HistoryClockText(const QDateTime& updated);

// The page read to, of how many: "12 / 180".
QString HistoryPageText(const ReadingHistory::Entry& entry);

}  // namespace tsuzuku
