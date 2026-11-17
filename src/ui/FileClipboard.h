#pragma once

#include <QMetaObject>
#include <QStringList>

#include <functional>

class QMimeData;

namespace tsuzuku {

// The files on the clipboard: what a paste takes, and whether they were cut
// (to be moved) or copied.
struct ClipboardFiles {
    QStringList paths;
    bool cut = false;
};

// Clipboard data for paths as file managers take it (docs/milestones/
// M6.5-file-management.md, 與檔案總管互通的剪貼簿): the list of the files
// (Explorer's file list on Windows), with what the paste does: "Preferred
// DropEffect" on Windows, the marks of GNOME and KDE elsewhere. The caller
// owns it.
QMimeData* MakeFilesMimeData(const QStringList& paths, bool cut);

// The files of clipboard data, from Tsuzuku or from a file manager: files of
// this computer only. None when the data holds something else (an image,
// text).
ClipboardFiles ReadFilesMimeData(const QMimeData* data);

// The system's clipboard, for files. Tests use a fake, so that running them
// does not change what the user has on the clipboard.
class IFileClipboard {
public:
    virtual ~IFileClipboard() = default;

    virtual void SetFiles(const QStringList& paths, bool cut) = 0;
    virtual ClipboardFiles GetFiles() const = 0;
    // Empties the clipboard: what was cut is pasted, and cannot be pasted
    // again (as in Explorer).
    virtual void Clear() = 0;
    // changed() runs whenever the clipboard changes, by any program; none:
    // nothing runs any more.
    virtual void SetOnChanged(std::function<void()> changed) = 0;
};

class SystemClipboard : public IFileClipboard {
public:
    SystemClipboard() = default;
    ~SystemClipboard() override;

    SystemClipboard(const SystemClipboard&) = delete;
    SystemClipboard& operator=(const SystemClipboard&) = delete;

    void SetFiles(const QStringList& paths, bool cut) override;
    ClipboardFiles GetFiles() const override;
    void Clear() override;
    void SetOnChanged(std::function<void()> changed) override;

private:
    QMetaObject::Connection connection_;
};

}  // namespace tsuzuku
