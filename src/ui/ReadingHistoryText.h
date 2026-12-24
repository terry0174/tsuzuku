#pragma once

#include <QDateTime>
#include <QString>

#include "library/ReadingHistory.h"

namespace tsuzuku {

// How many entries of the reading history the History menu and the welcome
// screen list, the newest (docs/milestones/M30-startup-history.md, 設計重點
// 2.2, 3.2); the whole history has the rest.
inline constexpr int kRecentHistoryEntries = 10;

// When an entry was read, as the welcome screen and the whole history show it
// (設計重點 2.6), in local time: today's "Today 21:05", yesterday's
// "Yesterday", earlier ones of this year "12/22", of other years
// "2025/12/22"; now is the time it is now. Empty when not known (written
// before the time was kept).
QString HistoryTimeText(const QDateTime& updated, const QDateTime& now);

// The page read to, of how many: "12 / 180".
QString HistoryPageText(const ReadingHistory::Entry& entry);

// The mode it was read in: "Preview", "Reading".
QString HistoryModeText(ReadingHistory::Mode mode);

}  // namespace tsuzuku
