#pragma once

#include <QCoreApplication>
#include <QString>

#include <functional>

class QUrl;
class QWidget;

namespace tsuzuku {

// Opening a local file or folder with the system's program for it: the file
// manager, a text editor (QDesktopServices). When that fails, it says so, with
// where the file or folder is, to be selected or copied: a Linux without
// xdg-open and a file manager (WSL) has no program to open it
// (docs/milestones/M21-post-1.0-fixes.md, M20-R4).
class SystemOpen {
    Q_DECLARE_TR_FUNCTIONS(SystemOpen)

public:
    // Opens path with the system's program; when it cannot, logs it and
    // shows a message whose first line is failure (e.g. "The log folder
    // could not be opened."), parented to parent. Returns whether it opened.
    static bool Open(QWidget* parent, const QString& path, const QString& failure);

    // For the tests: what opens a URL instead of QDesktopServices::openUrl();
    // an empty function puts it back.
    using Opener = std::function<bool(const QUrl&)>;
    static void SetOpenerForTesting(Opener opener);
};

}  // namespace tsuzuku
