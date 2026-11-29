#include "Desktop.h"

#include <QDir>
#include <QFileInfo>
#include <QSemaphore>
#include <QSysInfo>
#include <QThread>

#include <psapi.h>
#include <tlhelp32.h>

#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace tsuzuku::viewer_bench {

namespace {

qint64 Frequency()
{
    static const qint64 frequency = [] {
        LARGE_INTEGER value{};
        QueryPerformanceFrequency(&value);
        return static_cast<qint64>(value.QuadPart);
    }();
    return frequency;
}

QString ErrorText(const char* what)
{
    return QStringLiteral("%1 failed (error %2)").arg(QLatin1String(what)).arg(GetLastError());
}

// Quoted as CommandLineToArgvW takes it apart: in quotes when it has spaces,
// with the backslashes before a quote doubled.
QString Quoted(const QString& argument)
{
    if (!argument.isEmpty() && !argument.contains(QLatin1Char(' ')) &&
        !argument.contains(QLatin1Char('\t')) && !argument.contains(QLatin1Char('"'))) {
        return argument;
    }
    QString quoted(QLatin1Char('"'));
    qsizetype backslashes = 0;
    for (const QChar character : argument) {
        if (character == QLatin1Char('\\')) {
            ++backslashes;
            continue;
        }
        if (character == QLatin1Char('"')) {
            quoted += QString(backslashes * 2 + 1, QLatin1Char('\\')) + QLatin1Char('"');
        } else {
            quoted += QString(backslashes, QLatin1Char('\\')) + character;
        }
        backslashes = 0;
    }
    return quoted + QString(backslashes * 2, QLatin1Char('\\')) + QLatin1Char('"');
}

qint64 AreaOf(const RECT& rect)
{
    return static_cast<qint64>(rect.right - rect.left) * (rect.bottom - rect.top);
}

qint64 AreaOf(HWND window)
{
    RECT rect{};
    return GetWindowRect(window, &rect) ? AreaOf(rect) : 0;
}

struct WindowSearch {
    DWORD process = 0;
    HWND unowned = nullptr;  // the largest that no other window owns
    qint64 unowned_area = -1;
    HWND any = nullptr;  // the largest
    qint64 any_area = -1;
};

BOOL CALLBACK ConsiderWindow(HWND window, LPARAM data)
{
    auto* search = reinterpret_cast<WindowSearch*>(data);
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process != search->process || !IsWindowVisible(window) ||
        (GetWindowLongW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0) {
        return TRUE;
    }
    const qint64 area = AreaOf(window);
    if (GetWindow(window, GW_OWNER) == nullptr && area > search->unowned_area) {
        search->unowned_area = area;
        search->unowned = window;
    }
    if (area > search->any_area) {
        search->any_area = area;
        search->any = window;
    }
    return TRUE;
}

bool IsExtended(WORD key)
{
    switch (key) {
        case VK_LEFT:
        case VK_RIGHT:
        case VK_UP:
        case VK_DOWN:
        case VK_HOME:
        case VK_END:
        case VK_PRIOR:
        case VK_NEXT:
        case VK_INSERT:
        case VK_DELETE:
        case VK_RMENU:
        case VK_RCONTROL:
            return true;
        default:
            return false;
    }
}

INPUT KeyInput(WORD key, bool up)
{
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = key;
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(key, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = (IsExtended(key) ? KEYEVENTF_EXTENDEDKEY : 0u) | (up ? KEYEVENTF_KEYUP : 0u);
    return input;
}

void Send(std::vector<INPUT> inputs)
{
    SendInput(static_cast<UINT>(inputs.size()), inputs.data(), sizeof(INPUT));
}

// The hooks' flag: set when the mouse or the keyboard is used by a person.
std::atomic<bool> g_input_used{false};

LRESULT CALLBACK KeyboardHook(int code, WPARAM wparam, LPARAM lparam)
{
    if (code == HC_ACTION &&
        (reinterpret_cast<const KBDLLHOOKSTRUCT*>(lparam)->flags & LLKHF_INJECTED) == 0) {
        g_input_used = true;
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

LRESULT CALLBACK MouseHook(int code, WPARAM wparam, LPARAM lparam)
{
    if (code == HC_ACTION &&
        (reinterpret_cast<const MSLLHOOKSTRUCT*>(lparam)->flags & LLMHF_INJECTED) == 0) {
        g_input_used = true;
    }
    return CallNextHookEx(nullptr, code, wparam, lparam);
}

}  // namespace

// ---------------------------------------------------------------------------
// Time

qint64 Now()
{
    LARGE_INTEGER value{};
    QueryPerformanceCounter(&value);
    return static_cast<qint64>(value.QuadPart);
}

double TicksToMs(qint64 ticks)
{
    return static_cast<double>(ticks) * 1000.0 / static_cast<double>(Frequency());
}

qint64 MsToTicks(double ms)
{
    return static_cast<qint64>(ms * static_cast<double>(Frequency()) / 1000.0);
}

// ---------------------------------------------------------------------------
// A viewer's process

ViewerProcess::~ViewerProcess()
{
    if (process_ != nullptr) {
        if (IsRunning()) {
            TerminateProcess(process_, 1);
            WaitForSingleObject(process_, 5000);
        }
        CloseHandle(process_);
    }
    if (job_ != nullptr) {
        CloseHandle(job_);  // ends what is left in it
    }
}

bool ViewerProcess::Start(const QString& program, const QStringList& arguments, QString* error)
{
    if (process_ != nullptr) {
        *error = QStringLiteral("the viewer was started already");
        return false;
    }
    // In a job that ends it when this tool ends, however it ends.
    job_ = CreateJobObjectW(nullptr, nullptr);
    if (job_ == nullptr) {
        *error = ErrorText("CreateJobObject");
        return false;
    }
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
    limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
    SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits, sizeof(limits));

    std::wstring command = CommandLine(program, arguments).toStdWString();
    const std::wstring folder =
        QDir::toNativeSeparators(QFileInfo(program).absolutePath()).toStdWString();
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION info{};
    if (!CreateProcessW(nullptr, command.data(), nullptr, nullptr, FALSE, CREATE_SUSPENDED, nullptr,
                        folder.c_str(), &startup, &info)) {
        *error = ErrorText("CreateProcess") + QStringLiteral(": %1").arg(program);
        return false;
    }
    AssignProcessToJobObject(job_, info.hProcess);
    ResumeThread(info.hThread);
    CloseHandle(info.hThread);
    process_ = info.hProcess;
    id_ = info.dwProcessId;
    return true;
}

bool ViewerProcess::IsRunning() const
{
    return process_ != nullptr && WaitForSingleObject(process_, 0) == WAIT_TIMEOUT;
}

HWND ViewerProcess::FindMainWindow() const
{
    if (!IsRunning()) {
        return nullptr;
    }
    // The viewer's window in front when it is large (a viewer may show full
    // screen in a window of its own), not a dialog of it.
    const HWND front = GetForegroundWindow();
    DWORD front_process = 0;
    if (front != nullptr) {
        GetWindowThreadProcessId(front, &front_process);
    }
    if (front_process == id_ && IsWindowVisible(front)) {
        MONITORINFO monitor{};
        monitor.cbSize = sizeof(monitor);
        if (GetMonitorInfoW(MonitorFromWindow(front, MONITOR_DEFAULTTONEAREST), &monitor) &&
            AreaOf(front) * 2 >= AreaOf(monitor.rcMonitor)) {
            return front;
        }
    }
    WindowSearch search;
    search.process = id_;
    EnumWindows(ConsiderWindow, reinterpret_cast<LPARAM>(&search));
    return search.unowned != nullptr ? search.unowned : search.any;
}

bool ViewerProcess::Close(int timeout_ms)
{
    if (!IsRunning()) {
        return true;
    }
    const HWND window = FindMainWindow();
    if (window != nullptr) {
        PostMessageW(window, WM_CLOSE, 0, 0);
        if (WaitForSingleObject(process_, static_cast<DWORD>(timeout_ms)) == WAIT_OBJECT_0) {
            return true;
        }
    }
    TerminateProcess(process_, 1);
    WaitForSingleObject(process_, 5000);
    return false;
}

std::optional<ViewerProcess::Memory> ViewerProcess::GetMemory() const
{
    PROCESS_MEMORY_COUNTERS_EX counters{};
    if (!IsRunning() ||
        !GetProcessMemoryInfo(process_, reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                              sizeof(counters))) {
        return std::nullopt;
    }
    constexpr double kMib = 1024.0 * 1024.0;
    return Memory{static_cast<double>(counters.PrivateUsage) / kMib,
                  static_cast<double>(counters.WorkingSetSize) / kMib};
}

QString CommandLine(const QString& program, const QStringList& arguments)
{
    QStringList parts{Quoted(QDir::toNativeSeparators(program))};
    for (const QString& argument : arguments) {
        parts << Quoted(argument);
    }
    return parts.join(QLatin1Char(' '));
}

QString FileVersion(const QString& program)
{
    const std::wstring path = QDir::toNativeSeparators(program).toStdWString();
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(path.c_str(), &handle);
    if (size == 0) {
        return {};
    }
    std::vector<char> data(size);
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!GetFileVersionInfoW(path.c_str(), 0, size, data.data()) ||
        !VerQueryValueW(data.data(), L"\\", reinterpret_cast<void**>(&info), &length) ||
        info == nullptr) {
        return {};
    }
    return QStringLiteral("%1.%2.%3.%4")
        .arg(HIWORD(info->dwFileVersionMS))
        .arg(LOWORD(info->dwFileVersionMS))
        .arg(HIWORD(info->dwFileVersionLS))
        .arg(LOWORD(info->dwFileVersionLS));
}

QStringList RunningPrograms(const QStringList& names)
{
    QStringList running;
    const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return running;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    for (BOOL more = Process32FirstW(snapshot, &entry); more;
         more = Process32NextW(snapshot, &entry)) {
        const QString name = QString::fromWCharArray(entry.szExeFile);
        for (const QString& wanted : names) {
            if (name.compare(wanted, Qt::CaseInsensitive) == 0 && !running.contains(wanted)) {
                running << wanted;
            }
        }
    }
    CloseHandle(snapshot);
    return running;
}

QList<std::pair<QString, QString>> RegistryValues(const QString& key)
{
    QList<std::pair<QString, QString>> values;
    HKEY handle = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, reinterpret_cast<const wchar_t*>(key.utf16()), 0, KEY_READ,
                      &handle) != ERROR_SUCCESS) {
        return values;
    }
    std::vector<wchar_t> name(16384);
    for (DWORD index = 0;; ++index) {
        DWORD name_size = static_cast<DWORD>(name.size());
        DWORD type = 0;
        DWORD size = 0;
        LONG result =
            RegEnumValueW(handle, index, name.data(), &name_size, nullptr, &type, nullptr, &size);
        if (result == ERROR_NO_MORE_ITEMS) {
            break;
        }
        if (result != ERROR_SUCCESS) {
            continue;
        }
        std::vector<BYTE> data(static_cast<size_t>(size) + sizeof(wchar_t));
        name_size = static_cast<DWORD>(name.size());
        result = RegEnumValueW(handle, index, name.data(), &name_size, nullptr, &type, data.data(),
                               &size);
        if (result != ERROR_SUCCESS) {
            continue;
        }
        const QString value_name = QString::fromWCharArray(name.data(), name_size);
        if (type == REG_DWORD && size >= sizeof(DWORD)) {
            DWORD number = 0;
            std::memcpy(&number, data.data(), sizeof(number));
            values.append({value_name, QString::number(static_cast<qint32>(number))});
        } else if (type == REG_SZ || type == REG_EXPAND_SZ) {
            QString text = QString::fromWCharArray(reinterpret_cast<const wchar_t*>(data.data()),
                                                   static_cast<qsizetype>(size / sizeof(wchar_t)));
            const qsizetype end = text.indexOf(QChar(u'\0'));
            values.append({value_name, end < 0 ? text : text.left(end)});
        }
    }
    RegCloseKey(handle);
    return values;
}

// ---------------------------------------------------------------------------
// Windows and the screen

HMONITOR PrimaryMonitor()
{
    return MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY);
}

HMONITOR MonitorOf(HWND window)
{
    return MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
}

QRect MonitorRect(HMONITOR monitor)
{
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (!GetMonitorInfoW(monitor, &info)) {
        return {};
    }
    const RECT& rect = info.rcMonitor;
    return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
}

QRect WindowRect(HWND window)
{
    RECT rect{};
    if (window == nullptr || !GetWindowRect(window, &rect)) {
        return {};
    }
    return QRect(rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top);
}

QString WindowTitle(HWND window)
{
    wchar_t title[512] = {};
    const int length = window != nullptr ? GetWindowTextW(window, title, 512) : 0;
    return QString::fromWCharArray(title, length);
}

bool CoversMonitor(HWND window)
{
    return window != nullptr && WindowRect(window).contains(MonitorRect(MonitorOf(window)));
}

void Maximize(HWND window)
{
    ShowWindow(window, SW_MAXIMIZE);
}

bool BringToFront(HWND window)
{
    if (window == nullptr) {
        return false;
    }
    if (GetForegroundWindow() == window) {
        return true;
    }
    // Windows lets only the program in front bring another window to the
    // front; sharing the input of the thread in front lets this one do it.
    const HWND front = GetForegroundWindow();
    const DWORD front_thread = front != nullptr ? GetWindowThreadProcessId(front, nullptr) : 0;
    const DWORD this_thread = GetCurrentThreadId();
    const bool attached = front_thread != 0 && front_thread != this_thread &&
                          AttachThreadInput(this_thread, front_thread, TRUE);
    if (IsIconic(window)) {
        ShowWindow(window, SW_RESTORE);
    }
    SetForegroundWindow(window);
    BringWindowToTop(window);
    if (attached) {
        AttachThreadInput(this_thread, front_thread, FALSE);
    }
    for (int i = 0; i < 40 && GetForegroundWindow() != window; ++i) {
        Sleep(5);
    }
    return GetForegroundWindow() == window;
}

bool IsInFront(HWND window)
{
    return window != nullptr && GetForegroundWindow() == window;
}

// ---------------------------------------------------------------------------
// Keys

void Press(const Keys& keys)
{
    std::vector<INPUT> inputs;
    for (const WORD held : keys.held) {
        inputs.push_back(KeyInput(held, false));
    }
    inputs.push_back(KeyInput(keys.key, false));
    inputs.push_back(KeyInput(keys.key, true));
    for (qsizetype i = keys.held.size() - 1; i >= 0; --i) {
        inputs.push_back(KeyInput(keys.held.at(i), true));
    }
    Send(std::move(inputs));
}

void KeyDown(WORD key)
{
    Send({KeyInput(key, false)});
}

void KeyUp(WORD key)
{
    Send({KeyInput(key, true)});
}

int KeyboardDelaySetting()
{
    int setting = 1;
    SystemParametersInfoW(SPI_GETKEYBOARDDELAY, 0, &setting, 0);
    return setting;
}

int KeyboardSpeedSetting()
{
    DWORD setting = 31;
    SystemParametersInfoW(SPI_GETKEYBOARDSPEED, 0, &setting, 0);
    return static_cast<int>(setting);
}

void MovePointerAway(HMONITOR monitor)
{
    // The middle of the screen: no viewer shows anything there for the
    // pointer, unlike near the edges (bars, buttons) or in a corner of the
    // taskbar (the desktop peeking through the windows).
    const QRect rect = MonitorRect(monitor);
    SetCursorPos(rect.center().x(), rect.center().y());
}

// ---------------------------------------------------------------------------
// Watching for the mouse and the keyboard

InputGuard::~InputGuard()
{
    Stop();
}

bool InputGuard::Start(QString* error)
{
    if (thread_ != nullptr) {
        return true;
    }
    g_input_used = false;
    struct Started {
        QSemaphore semaphore;
        bool hooked = false;
        DWORD thread_id = 0;
    };
    auto started = std::make_shared<Started>();
    QThread* thread = QThread::create([started] {
        const HHOOK keyboard =
            SetWindowsHookExW(WH_KEYBOARD_LL, KeyboardHook, GetModuleHandleW(nullptr), 0);
        const HHOOK mouse = SetWindowsHookExW(WH_MOUSE_LL, MouseHook, GetModuleHandleW(nullptr), 0);
        MSG message{};
        PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // the queue for WM_QUIT
        started->hooked = keyboard != nullptr && mouse != nullptr;
        started->thread_id = GetCurrentThreadId();
        started->semaphore.release();
        if (started->hooked) {
            while (GetMessageW(&message, nullptr, 0, 0) > 0) {
                DispatchMessageW(&message);
            }
        }
        if (keyboard != nullptr) {
            UnhookWindowsHookEx(keyboard);
        }
        if (mouse != nullptr) {
            UnhookWindowsHookEx(mouse);
        }
    });
    thread->start();
    started->semaphore.acquire();
    if (!started->hooked) {
        thread->wait();
        delete thread;
        *error = QStringLiteral("cannot watch the mouse and the keyboard (SetWindowsHookEx)");
        return false;
    }
    thread_ = thread;
    thread_id_ = started->thread_id;
    return true;
}

void InputGuard::Stop()
{
    if (thread_ == nullptr) {
        return;
    }
    PostThreadMessageW(thread_id_, WM_QUIT, 0, 0);
    thread_->wait();
    delete thread_;
    thread_ = nullptr;
    thread_id_ = 0;
}

bool InputGuard::WasUsed() const
{
    return g_input_used;
}

StayAwake::StayAwake()
{
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
}

StayAwake::~StayAwake()
{
    SetThreadExecutionState(ES_CONTINUOUS);
}

QString ProcessorName()
{
    wchar_t name[256] = {};
    DWORD size = sizeof(name);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
                     L"ProcessorNameString", RRF_RT_REG_SZ, nullptr, name,
                     &size) != ERROR_SUCCESS) {
        return {};
    }
    return QString::fromWCharArray(name).trimmed();
}

double InstalledMemoryGb()
{
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) {
        return 0;
    }
    return static_cast<double>(status.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
}

QString WindowsVersion()
{
    return QStringLiteral("%1 (%2)").arg(QSysInfo::prettyProductName(), QSysInfo::kernelVersion());
}

}  // namespace tsuzuku::viewer_bench
