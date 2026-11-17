#pragma once

#include <QList>

#include <functional>

#include "core/FileJob.h"

namespace tsuzuku {

// Records the progress reported, and cancels once cancel_when() says so: a
// long file operation runs on the test's thread, step by step.
class FakeJobControl : public IJobControl {
public:
    bool IsCanceled() const override { return canceled; }
    void Report(const FileProgress& progress) override
    {
        reports << progress;
        if (cancel_when && cancel_when(progress)) {
            canceled = true;
        }
    }

    bool canceled = false;
    std::function<bool(const FileProgress&)> cancel_when;
    QList<FileProgress> reports;
};

}  // namespace tsuzuku
