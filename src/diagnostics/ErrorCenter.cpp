#include "diagnostics/ErrorCenter.h"

#include <QMetaObject>
#include <QMutexLocker>

namespace tsuzuku {

ErrorCenter::ErrorCenter(QObject* parent) : QObject(parent) {}

void ErrorCenter::Report(const LoadError& error)
{
    QMutexLocker locker(&mutex_);
    errors_.append(error);
    // Posted while holding the lock, so that the signals keep the order of
    // the list; dropped if Clear() comes first.
    const int generation = generation_;
    QMetaObject::invokeMethod(
        this,
        [this, error, generation] {
            {
                QMutexLocker locker(&mutex_);
                if (generation != generation_) {
                    return;
                }
            }
            emit ErrorReported(error);
        },
        Qt::QueuedConnection);
}

QList<LoadError> ErrorCenter::GetErrors() const
{
    QMutexLocker locker(&mutex_);
    return errors_;
}

void ErrorCenter::Clear()
{
    QMutexLocker locker(&mutex_);
    errors_.clear();
    ++generation_;
}

}  // namespace tsuzuku
