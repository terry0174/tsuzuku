#pragma once

#include <QString>

namespace tsuzuku {

// While the installed program runs on Windows: a named mutex that the
// uninstaller looks for, to ask that the program be closed before its files
// are removed (resources/windows/installer.iss, InitializeUninstall();
// docs/milestones/M31.5-ui-platform-fixes.md, 現況 2.8). In this session and,
// for an installation for all users that another user runs, in every
// session ("Global\"). Inno Setup's AppMutex is not used: it applies to
// installing too, where the program is closed for an upgrade
// (CloseApplications). Elsewhere it does nothing.
class RunningMark {
public:
    // The name the uninstaller checks, as it is and with "Global\".
    static QString Name();

    explicit RunningMark(const QString& name = Name());
    ~RunningMark();
    RunningMark(const RunningMark&) = delete;
    RunningMark& operator=(const RunningMark&) = delete;

    // Whether the mark is there (Windows): in this session at least.
    bool IsHeld() const { return local_ != nullptr; }

private:
    void* local_ = nullptr;  // HANDLE; null elsewhere
#ifdef Q_OS_WIN
    // Windows only: elsewhere unused, which Clang tells of (M31.5-01).
    void* global_ = nullptr;  // HANDLE
#endif
};

}  // namespace tsuzuku
