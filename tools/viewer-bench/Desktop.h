#pragma once

// What the viewer comparison tool does on the desktop of Windows: the
// viewers' processes and windows, the keys, the time and watching for the
// mouse and the keyboard.

#include <QList>
#include <QRect>
#include <QString>
#include <QStringList>

#include <optional>
#include <utility>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

class QThread;

namespace tsuzuku::viewer_bench {

// ---------------------------------------------------------------------------
// Time: the performance counter's ticks, as the frames' times.

qint64 Now();
double TicksToMs(qint64 ticks);
qint64 MsToTicks(double ms);

// ---------------------------------------------------------------------------
// A viewer's process

class ViewerProcess {
public:
    ViewerProcess() = default;
    ~ViewerProcess();  // ends the process if it still runs
    ViewerProcess(const ViewerProcess&) = delete;
    ViewerProcess& operator=(const ViewerProcess&) = delete;

    // Starts the program in its own folder; it ends when this tool does.
    bool Start(const QString& program, const QStringList& arguments, QString* error);
    bool IsRunning() const;

    // The viewer's main window: its window in front when that is large (a
    // full screen of its own), else the largest visible window of the
    // process that no other window owns; nullptr when none is there yet.
    HWND FindMainWindow() const;

    // Closes the viewer as a person would (its main window); ends it if it
    // still runs after timeout_ms. Whether it closed by itself.
    bool Close(int timeout_ms);

    struct Memory {
        double commit_mb = 0;  // its private memory
        double working_set_mb = 0;
    };
    std::optional<Memory> GetMemory() const;

private:
    HANDLE job_ = nullptr;
    HANDLE process_ = nullptr;
    DWORD id_ = 0;
};

// The command line of a program and its arguments, quoted as programs take
// them apart (CommandLineToArgvW's rules).
QString CommandLine(const QString& program, const QStringList& arguments);

// The version in a program's resources ("5.10.0.0"), empty when it has none.
QString FileVersion(const QString& program);

// Which of the programs (file names, e.g. "Honeyview32.exe") are running.
QStringList RunningPrograms(const QStringList& names);

// The values of a key of the current user's registry, as text: the numbers
// (DWORD, signed) and the strings; the others are left out.
QList<std::pair<QString, QString>> RegistryValues(const QString& key);

// ---------------------------------------------------------------------------
// Windows and the screen

HMONITOR PrimaryMonitor();
HMONITOR MonitorOf(HWND window);
QRect MonitorRect(HMONITOR monitor);  // in the desktop's pixels
QRect WindowRect(HWND window);
QString WindowTitle(HWND window);
// Whether the window covers its whole screen (full screen).
bool CoversMonitor(HWND window);
void Maximize(HWND window);

// Brings the window to the front, where the keys go; whether it is there.
bool BringToFront(HWND window);
bool IsInFront(HWND window);

// ---------------------------------------------------------------------------
// Keys (virtual-key codes)

struct Keys {
    QList<WORD> held;  // held down while key is pressed, e.g. VK_MENU for Alt+Enter
    WORD key = 0;
    bool IsEmpty() const { return key == 0; }
};

// Presses the keys and lets them go.
void Press(const Keys& keys);
void KeyDown(WORD key);  // again while down: as a held key repeats
void KeyUp(WORD key);

// Windows' keyboard settings: the delay before a held key repeats (0-3) and
// how fast it repeats (0-31).
int KeyboardDelaySetting();
int KeyboardSpeedSetting();

// Moves the mouse pointer out of the way: to the screen's bottom right
// corner.
void MovePointerAway(HMONITOR monitor);

// ---------------------------------------------------------------------------
// Watching for the mouse and the keyboard

// Notices when the mouse or the keyboard is used by a person (not this
// tool's keys), with low-level hooks on a thread of their own, so that the
// tool stops instead of sending keys to wherever they went.
class InputGuard {
public:
    InputGuard() = default;
    ~InputGuard();
    InputGuard(const InputGuard&) = delete;
    InputGuard& operator=(const InputGuard&) = delete;

    bool Start(QString* error);
    void Stop();
    bool WasUsed() const;

private:
    QThread* thread_ = nullptr;
    DWORD thread_id_ = 0;
};

// Keeps the screen on and the computer awake while it lives.
class StayAwake {
public:
    StayAwake();
    ~StayAwake();
    StayAwake(const StayAwake&) = delete;
    StayAwake& operator=(const StayAwake&) = delete;
};

// What the computer is: its processor, memory and Windows, for the report.
QString ProcessorName();
double InstalledMemoryGb();
QString WindowsVersion();

}  // namespace tsuzuku::viewer_bench
