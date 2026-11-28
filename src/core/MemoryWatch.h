#pragma once

#include <QObject>
#include <QTimer>

#include <functional>
#include <optional>

#include "core/SystemMemory.h"

namespace tsuzuku {

// Says when memory is low, so that the caches let go of what they need not
// keep (docs/milestones/M19-linux-cross-platform.md, 系統記憶體不足時;
// 待處理清單 M18.5-R1): when the program can have less than kLowRoomBytes
// more (SystemMemory), or the system says memory is low. No longer once it
// can have kEnoughRoomBytes more: the caches growing again would make it low
// at once. Checked every interval, and at once when an allocation failed
// (ReportOutOfMemory()). Use it from one thread.
class MemoryWatch : public QObject {
    Q_OBJECT

public:
    static constexpr qint64 kLowRoomBytes = qint64(512) << 20;
    static constexpr qint64 kEnoughRoomBytes = qint64(768) << 20;
    static constexpr int kIntervalMs = 1000;
    static constexpr int kReliefWaitMs = 2000;
    using Query = std::function<SystemMemory::State()>;

    // Checks first after interval_ms: connect LowChanged() before.
    explicit MemoryWatch(Query query = &SystemMemory::Query, int interval_ms = kIntervalMs,
                         QObject* parent = nullptr);

    // The query of the program's own watch (MainWindow's): the system's
    // (SystemMemory::Query()), or the one the tests set, so that they do not
    // depend on the machine's memory (M19 code review).
    static Query ProgramQuery();
    // For the tests: query for ProgramQuery(); none: the system's again.
    static void SetProgramQueryForTesting(Query query);

    bool IsLow() const { return low_; }
    // Checks now; also every interval.
    void Check();
    // An allocation failed: low at once, until a check finds enough room.
    void ReportOutOfMemory();
    // For a thread whose memory ran out loading (ImageLoader::
    // SetOutOfMemoryRelief()): ReportOutOfMemory() on the watch's thread,
    // the caches letting go, returning once that is done, or after
    // kReliefWaitMs when that thread is busy. On the watch's thread, at once.
    std::function<void()> Relief();

signals:
    void LowChanged(bool low);

private:
    void SetLow(bool low, std::optional<qint64> room);

    Query query_;
    QTimer timer_;
    bool low_ = false;
};

}  // namespace tsuzuku
