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

    // Opens url, a web page, in the system's browser (the user guide,
    // docs/milestones/M30-startup-history.md, 設計重點 2.2); when it cannot,
    // as Open() does, the address said in place of the location.
    static bool OpenWeb(QWidget* parent, const QUrl& url, const QString& failure);

    // Whether the system has a program to open files and folders with, as Qt
    // looks for one on Linux and the other Unix systems but macOS (6.12's
    // QDesktopUnixServices): the desktop portal (its D-Bus service),
    // xdg-open, the desktop's own, a browser. Without any, opening is known
    // to fail, though on Wayland Qt reports success: it opens only once the
    // compositor has given it an activation token, after openUrl() has
    // returned, and only logs a failure then (WSLg, M21-02). Always true on
    // Windows and macOS.
    static bool HasOpener();

    // For the tests: what opens a URL instead of QDesktopServices::openUrl();
    // an empty function puts it back. While one is set, the system's
    // programs are not looked for (HasOpener() is true) unless
    // SetHasOpenerForTesting() says otherwise.
    using Opener = std::function<bool(const QUrl&)>;
    static void SetOpenerForTesting(Opener opener);
    // For the tests: what HasOpener() answers; an empty function puts it back.
    static void SetHasOpenerForTesting(std::function<bool()> has_opener);

private:
    // url opened with the system's program; when it cannot, the message
    // with failure and place (where it is, to be copied).
    static bool OpenUrl(QWidget* parent, const QUrl& url, const QString& place,
                        const QString& failure);
};

}  // namespace tsuzuku
