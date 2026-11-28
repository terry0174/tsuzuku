#include "core/MemoryWatch.h"

#include <QMetaObject>
#include <QPointer>
#include <QSemaphore>
#include <QThread>

#include <memory>
#include <utility>

#include "diagnostics/LogCategories.h"

namespace tsuzuku {

namespace {

// MemoryWatch::SetProgramQueryForTesting().
MemoryWatch::Query& ProgramQueryForTesting()
{
    static MemoryWatch::Query query;
    return query;
}

}  // namespace

MemoryWatch::MemoryWatch(Query query, int interval_ms, QObject* parent)
    : QObject(parent), query_(std::move(query))
{
    connect(&timer_, &QTimer::timeout, this, &MemoryWatch::Check);
    timer_.start(interval_ms);
}

MemoryWatch::Query MemoryWatch::ProgramQuery()
{
    const Query& query = ProgramQueryForTesting();
    return query ? query : Query(&SystemMemory::Query);
}

void MemoryWatch::SetProgramQueryForTesting(Query query)
{
    ProgramQueryForTesting() = std::move(query);
}

void MemoryWatch::Check()
{
    const SystemMemory::State state = query_();
    bool low = state.low;
    if (state.room) {
        low = low || *state.room < (low_ ? kEnoughRoomBytes : kLowRoomBytes);
    }
    SetLow(low, state.room);
}

void MemoryWatch::ReportOutOfMemory()
{
    if (!low_) {
        qCInfo(lcCache) << "Memory ran out loading: the caches let go";
    }
    SetLow(true, std::nullopt);
}

std::function<void()> MemoryWatch::Relief()
{
    return [watch = QPointer<MemoryWatch>(this)] {
        if (watch.isNull()) {
            return;
        }
        if (QThread::currentThread() == watch->thread()) {
            watch->ReportOutOfMemory();
            return;
        }
        // The window's watch outlives the decoding threads: the scheduler
        // waits for them first. Gone meanwhile, the call is dropped: the
        // wait ends at its limit.
        const auto done = std::make_shared<QSemaphore>();
        QMetaObject::invokeMethod(
            watch.data(),
            [watch, done] {
                if (!watch.isNull()) {
                    watch->ReportOutOfMemory();
                }
                done->release();
            },
            Qt::QueuedConnection);
        done->tryAcquire(1, kReliefWaitMs);
    };
}

void MemoryWatch::SetLow(bool low, std::optional<qint64> room)
{
    if (low == low_) {
        return;
    }
    low_ = low;
    const QString left =
        room ? QStringLiteral("%1 MiB").arg(*room >> 20) : QStringLiteral("unknown");
    if (low) {
        qCInfo(lcCache).noquote() << QStringLiteral(
                                         "Memory low (left: %1): the caches keep only the "
                                         "pages shown and preloaded, the thumbnails in view")
                                         .arg(left);
    } else {
        qCInfo(lcCache).noquote() << QStringLiteral("Memory no longer low (left: %1)").arg(left);
    }
    emit LowChanged(low);
}

}  // namespace tsuzuku
