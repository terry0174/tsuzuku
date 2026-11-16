#pragma once

#include <QList>
#include <QMutex>
#include <QObject>

#include "diagnostics/LoadError.h"

namespace tsuzuku {

// Collects the read errors of the current location (docs/project_plan.md,
// 錯誤處理與診斷) for the error hints of the thumbnails and the error list.
// Errors can be reported from any thread; ErrorReported arrives in the thread
// of this object through its event loop. The views clear it when the location
// changes.
class ErrorCenter : public QObject {
    Q_OBJECT

public:
    explicit ErrorCenter(QObject* parent = nullptr);

    // Thread-safe.
    void Report(const LoadError& error);

    // In the order reported. Thread-safe.
    QList<LoadError> GetErrors() const;

    // Forgets the errors, including the ErrorReported signals not delivered
    // yet: errors of the previous location never reach the views.
    void Clear();

signals:
    void ErrorReported(const tsuzuku::LoadError& error);

private:
    mutable QMutex mutex_;
    QList<LoadError> errors_;
    int generation_ = 0;  // increased by Clear(): pending signals of older ones are dropped
};

}  // namespace tsuzuku
