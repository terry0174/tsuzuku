#pragma once

#include <functional>
#include <utility>

#include "ui/FileClipboard.h"

namespace tsuzuku {

// The clipboard in memory: tests never change what the user has on the
// system's clipboard. Changed() tells of a change as the system does, also
// for what a test puts in files itself (another program copied).
class FakeClipboard : public IFileClipboard {
public:
    void SetFiles(const QStringList& paths, bool cut) override
    {
        files = {paths, cut};
        Changed();
    }
    ClipboardFiles GetFiles() const override { return files; }
    void Clear() override
    {
        files = {};
        Changed();
    }
    void SetOnChanged(std::function<void()> changed) override { on_changed = std::move(changed); }

    void Changed()
    {
        if (on_changed) {
            on_changed();
        }
    }

    ClipboardFiles files;
    std::function<void()> on_changed;
};

}  // namespace tsuzuku
