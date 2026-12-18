#include "diagnostics/CrashHandler.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#include <cstdlib>
#include <stdexcept>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h, which it needs.
#include <dbghelp.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include <exception>
#include <iterator>
#include <string>

#include "utils/Paths.h"
#endif

namespace tsuzuku {

namespace {

// In the dump folder: the name of the dump the last crash wrote, until the
// next start reads it.
const QString kMarker = QStringLiteral("crash.txt");

// Keeps the compiler from seeing that the recursion of Overflow() never ends.
volatile bool g_overflow = true;

// Calls itself until the stack is gone: each call keeps a buffer on it.
#ifdef _MSC_VER
__declspec(noinline)
#endif
int Overflow(int depth)
{
    volatile char buffer[4096];
    buffer[0] = static_cast<char>(depth);
    if (g_overflow) {
        return Overflow(depth + 1) + buffer[0];
    }
    return buffer[0];
}

#ifdef Q_OS_WIN

// The codes of the crashes without an exception of their own (customer
// codes, with bit 29 set), in the dump and the log.
constexpr DWORD kAbortCode = 0xE0000001;
constexpr DWORD kTerminateCode = 0xE0000002;
constexpr DWORD kPureCallCode = 0xE0000003;
constexpr DWORD kInvalidParameterCode = 0xE0000004;
constexpr DWORD kCppExceptionCode = 0xE06D7363;  // what MSVC throws C++ exceptions as
// How often the dump thread puts the handler back where another module
// replaced it (CrashHandler::Reinstall()).
constexpr DWORD kKeepInstalledMs = 1000;
// Committed when installing, and let go of first when crashing: memory for
// writing the dump when the program ran out of it (docs/milestones/
// M18.5-memory.md, 工作項目 6). Committed only, it takes no RAM until used.
constexpr SIZE_T kDumpReserveBytes = SIZE_T(4) << 20;
// Room kept on each thread's stack for handling a stack overflow, dispatching
// it included, which takes more where the processor has more registers to
// save (M24; each thread since M28: KeepRoomForTheHandler()), out of the
// stack's; not on a thread whose stack is smaller than this, which it would
// take too much of (the executable's are 1 MB).
constexpr ULONG kStackGuarantee = 64 * 1024;
constexpr ULONG_PTR kSmallestStackWithRoom = 512 * 1024;

// Everything the crash needs, made before it: nothing is allocated then.
struct State {
    wchar_t dump_dir[1024] = {};
    wchar_t log_file[1024] = {};
    HANDLE request = nullptr;  // the crashed thread asks for the dump
    HANDLE done = nullptr;     // the dump thread wrote it
    HANDLE thread = nullptr;
    void* reserve = nullptr;  // kDumpReserveBytes
    EXCEPTION_POINTERS* exception = nullptr;
    DWORD thread_id = 0;
    const char* reason = "";
    std::atomic<bool> crashing{false};
    std::atomic<bool> stopping{false};
    std::atomic<bool> installed{false};
    LPTOP_LEVEL_EXCEPTION_FILTER previous_filter = nullptr;
    void(__cdecl* previous_abort)(int) = nullptr;
    std::terminate_handler previous_terminate = nullptr;
    _purecall_handler previous_purecall = nullptr;
    _invalid_parameter_handler previous_invalid_parameter = nullptr;
    unsigned int previous_abort_behavior = 0;
};

State g_state;

// What the code is, for the log: ", access violation" for example; nothing for
// the codes made here, which the reason says already.
const char* DescribeCode(DWORD code)
{
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:
            return ", access violation";
        case EXCEPTION_STACK_OVERFLOW:
            return ", stack overflow";
        case EXCEPTION_ILLEGAL_INSTRUCTION:
            return ", illegal instruction";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:
            return ", division by zero";
        case EXCEPTION_IN_PAGE_ERROR:
            return ", in-page error";
        case kCppExceptionCode:
            return ", C++ exception nothing caught";
        case kAbortCode:
        case kTerminateCode:
        case kPureCallCode:
        case kInvalidParameterCode:
            return "";
        default:
            return ", exception";
    }
}

// Lets go of the memory kept for the dump.
void ReleaseReserve()
{
    if (g_state.reserve != nullptr) {
        VirtualFree(g_state.reserve, 0, MEM_RELEASE);
        g_state.reserve = nullptr;
    }
}

// The dump, the last line of the log and the marker; on the dump thread.
void WriteDumpAndLog()
{
    ReleaseReserve();  // for MiniDumpWriteDump() when memory ran out
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t name[64];
    swprintf_s(name, L"tsuzuku-%04d%02d%02d-%02d%02d%02d.dmp", int{now.wYear}, int{now.wMonth},
               int{now.wDay}, int{now.wHour}, int{now.wMinute}, int{now.wSecond});
    wchar_t path[1100];
    swprintf_s(path, L"%s\\%s", g_state.dump_dir, name);

    bool written = false;
    const HANDLE file =
        CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file != INVALID_HANDLE_VALUE) {
        MINIDUMP_EXCEPTION_INFORMATION information{g_state.thread_id, g_state.exception, FALSE};
        // The threads' stacks and what they point to, a few MB: not the whole
        // memory (the page cache alone is hundreds of MB).
        const auto type = static_cast<MINIDUMP_TYPE>(
            MiniDumpWithIndirectlyReferencedMemory | MiniDumpWithThreadInfo |
            MiniDumpWithUnloadedModules | MiniDumpWithHandleData);
        written = MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type,
                                    g_state.exception != nullptr ? &information : nullptr, nullptr,
                                    nullptr) != FALSE;
        CloseHandle(file);
    }

    // Where it crashed: the module and the offset in it.
    DWORD code = 0;
    void* address = nullptr;
    if (g_state.exception != nullptr && g_state.exception->ExceptionRecord != nullptr) {
        code = g_state.exception->ExceptionRecord->ExceptionCode;
        address = g_state.exception->ExceptionRecord->ExceptionAddress;
    }
    char module_name[MAX_PATH] = "?";
    unsigned long long offset = reinterpret_cast<unsigned long long>(address);
    HMODULE module = nullptr;
    if (address != nullptr && GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                                     GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                                 static_cast<LPCWSTR>(address), &module)) {
        wchar_t module_path[MAX_PATH];
        if (GetModuleFileNameW(module, module_path, MAX_PATH) > 0) {
            const wchar_t* base = wcsrchr(module_path, L'\\');
            WideCharToMultiByte(CP_UTF8, 0, base != nullptr ? base + 1 : module_path, -1,
                                module_name, sizeof module_name, nullptr, nullptr);
            offset -= reinterpret_cast<unsigned long long>(module);
        }
    }
    char dump_name[128];
    WideCharToMultiByte(CP_UTF8, 0, name, -1, dump_name, sizeof dump_name, nullptr, nullptr);

    // As the logger writes its lines (diagnostics/Logger.cpp), in UTF-8.
    char line[1024];
    const int length = sprintf_s(
        line,
        "%04d-%02d-%02d %02d:%02d:%02d.%03d [critical] tsuzuku.app (thread %lu): Crashed: %s "
        "(code 0x%08lX%s at %s+0x%llX); %s %s\n",
        int{now.wYear}, int{now.wMonth}, int{now.wDay}, int{now.wHour}, int{now.wMinute},
        int{now.wSecond}, int{now.wMilliseconds}, g_state.thread_id, g_state.reason, code,
        DescribeCode(code), module_name, offset,
        written ? "minidump written to" : "no minidump could be written to", dump_name);
    if (g_state.log_file[0] != L'\0' && length > 0) {
        const HANDLE log = CreateFileW(g_state.log_file, FILE_APPEND_DATA,
                                       FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                       nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (log != INVALID_HANDLE_VALUE) {
            DWORD count = 0;
            WriteFile(log, line, static_cast<DWORD>(length), &count, nullptr);
            CloseHandle(log);
        }
    }
    if (written) {
        wchar_t marker[1100];
        swprintf_s(marker, L"%s\\crash.txt", g_state.dump_dir);
        const HANDLE file_marker = CreateFileW(marker, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                                               FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_marker != INVALID_HANDLE_VALUE) {
            DWORD count = 0;
            WriteFile(file_marker, dump_name, static_cast<DWORD>(strlen(dump_name)), &count,
                      nullptr);
            CloseHandle(file_marker);
        }
    }
}

LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* exception);

// Writes the dump when asked. Until then, puts the handler back each
// kKeepInstalledMs where another module replaced it: some set theirs, and
// end the program without a dump (M10-02).
DWORD WINAPI DumpThread(LPVOID /*parameter*/)
{
    while (WaitForSingleObject(g_state.request, kKeepInstalledMs) == WAIT_TIMEOUT) {
        SetUnhandledExceptionFilter(OnUnhandledException);
    }
    if (!g_state.stopping.load()) {
        WriteDumpAndLog();
        SetEvent(g_state.done);
    }
    return 0;
}

// On the thread that crashed: the dump thread writes, then the program ends.
// The first crash only: another thread crashing meanwhile waits for the end.
[[noreturn]] void Report(EXCEPTION_POINTERS* exception, const char* reason, DWORD exit_code)
{
    if (!g_state.crashing.exchange(true)) {
        g_state.exception = exception;
        g_state.reason = reason;
        g_state.thread_id = GetCurrentThreadId();
        SetEvent(g_state.request);
        // Until it is written, or at once when the dump thread is gone: the
        // process is ending, and Windows ended the other threads before the
        // libraries, whose static objects may still crash as they are
        // destroyed. Nothing can be written safely then; the exit code says
        // why it ended.
        const HANDLE written_or_gone[] = {g_state.done, g_state.thread};
        WaitForMultipleObjects(2, written_or_gone, FALSE, 60'000);
        TerminateProcess(GetCurrentProcess(), exit_code);
    }
    for (;;) {
        Sleep(INFINITE);
    }
}

// A crash without an exception: one made here, for the dump's context.
[[noreturn]] void ReportHere(const char* reason, DWORD code)
{
    CONTEXT context = {};
    RtlCaptureContext(&context);
    EXCEPTION_RECORD record = {};
    record.ExceptionCode = code;
#if defined(_M_X64)
    record.ExceptionAddress = reinterpret_cast<void*>(context.Rip);
#elif defined(_M_ARM64)
    record.ExceptionAddress = reinterpret_cast<void*>(context.Pc);
#endif
    EXCEPTION_POINTERS pointers{&record, &context};
    Report(&pointers, reason, code);
}

LONG WINAPI OnUnhandledException(EXCEPTION_POINTERS* exception)
{
    Report(exception, "unhandled exception", exception->ExceptionRecord->ExceptionCode);
}

void __cdecl OnAbort(int /*signal*/)
{
    ReportHere("abort()", kAbortCode);
}

void OnTerminate()
{
    ReportHere("std::terminate()", kTerminateCode);
}

void __cdecl OnPureCall()
{
    ReportHere("pure virtual function call", kPureCallCode);
}

void __cdecl OnInvalidParameter(const wchar_t* /*expression*/, const wchar_t* /*function*/,
                                const wchar_t* /*file*/, unsigned int /*line*/,
                                uintptr_t /*reserved*/)
{
    ReportHere("invalid parameter to the C runtime", kInvalidParameterCode);
}

// Copies path into buffer as the system's calls take it at the crash
// (WindowsPath(): \\?\, also past MAX_PATH where Windows' long paths are off;
// M24); an empty path stays empty. False when it does not fit: wcscpy_s()
// would end the program then, a check of the C runtime.
bool CopyPath(const QString& path, wchar_t* buffer, size_t size)
{
    const std::wstring wide = path.isEmpty() ? std::wstring() : WindowsPath(path);
    if (wide.size() >= size) {
        return false;
    }
    std::copy(wide.cbegin(), wide.cend(), buffer);
    buffer[wide.size()] = L'\0';
    return true;
}

// Deletes the oldest dumps in dump_dir, all but keep.
void DeleteOldDumps(const QString& dump_dir, int keep)
{
    const QFileInfoList dumps =
        QDir(dump_dir).entryInfoList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files, QDir::Name);
    // The names have the date and time: the oldest first.
    for (qsizetype i = 0; i + keep < dumps.size(); ++i) {
        QFile::remove(dumps[i].absoluteFilePath());
    }
}

#endif

}  // namespace

bool CrashHandler::Install(const QString& dump_dir, const QString& log_file, int keep,
                           QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };
#ifdef Q_OS_WIN
    if (g_state.installed) {
        return true;
    }
    if (!QDir().mkpath(dump_dir)) {
        return fail(
            QStringLiteral("cannot create the folder %1").arg(QDir::toNativeSeparators(dump_dir)));
    }
    if (!CopyPath(dump_dir, g_state.dump_dir, std::size(g_state.dump_dir)) ||
        !CopyPath(log_file, g_state.log_file, std::size(g_state.log_file))) {
        return fail(QStringLiteral("the path is too long"));
    }
    DeleteOldDumps(dump_dir, keep);
    g_state.request = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    g_state.done = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    g_state.stopping = false;
    g_state.thread = CreateThread(nullptr, 256 * 1024, DumpThread, nullptr, 0, nullptr);
    if (g_state.request == nullptr || g_state.done == nullptr || g_state.thread == nullptr) {
        Uninstall();
        return fail(QStringLiteral("cannot start the thread that writes the dumps"));
    }
    // Without it, the dump may not be written when memory ran out.
    g_state.reserve =
        VirtualAlloc(nullptr, kDumpReserveBytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    // Room on this thread for the handler after a stack overflow; the threads
    // started later have theirs from KeepRoomForTheHandler().
    ULONG guarantee = kStackGuarantee;
    SetThreadStackGuarantee(&guarantee);
    g_state.previous_filter = SetUnhandledExceptionFilter(OnUnhandledException);
    g_state.previous_abort = signal(SIGABRT, OnAbort);
    g_state.previous_terminate = std::set_terminate(OnTerminate);
    g_state.previous_purecall = _set_purecall_handler(OnPureCall);
    g_state.previous_invalid_parameter = _set_invalid_parameter_handler(OnInvalidParameter);
    // abort() calls the handler above, without its message box or Windows'
    // error report.
    g_state.previous_abort_behavior = _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    g_state.installed = true;
    return true;
#else
    Q_UNUSED(dump_dir);
    Q_UNUSED(log_file);
    Q_UNUSED(keep);
    return fail(QStringLiteral("crash dumps are written on Windows only"));
#endif
}

void CrashHandler::Uninstall()
{
#ifdef Q_OS_WIN
    // The thread first: it would put the handler back.
    if (g_state.thread != nullptr) {
        g_state.stopping = true;
        SetEvent(g_state.request);
        WaitForSingleObject(g_state.thread, INFINITE);
        CloseHandle(g_state.thread);
        g_state.thread = nullptr;
    }
    if (g_state.installed) {
        SetUnhandledExceptionFilter(g_state.previous_filter);
        signal(SIGABRT, g_state.previous_abort);
        std::set_terminate(g_state.previous_terminate);
        _set_purecall_handler(g_state.previous_purecall);
        _set_invalid_parameter_handler(g_state.previous_invalid_parameter);
        _set_abort_behavior(g_state.previous_abort_behavior, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
        g_state.installed = false;
    }
    for (HANDLE* event : {&g_state.request, &g_state.done}) {
        if (*event != nullptr) {
            CloseHandle(*event);
            *event = nullptr;
        }
    }
    ReleaseReserve();
#endif
}

QString CrashHandler::Reinstall()
{
#ifdef Q_OS_WIN
    if (!g_state.installed) {
        return QString();
    }
    const LPTOP_LEVEL_EXCEPTION_FILTER previous = SetUnhandledExceptionFilter(OnUnhandledException);
    if (previous == OnUnhandledException) {
        return QString();
    }
    HMODULE module = nullptr;
    wchar_t path[MAX_PATH];
    if (previous != nullptr &&
        GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(previous), &module) &&
        GetModuleFileNameW(module, path, MAX_PATH) > 0) {
        return QFileInfo(QString::fromWCharArray(path)).fileName();
    }
    return QStringLiteral("an unknown module");
#else
    return QString();
#endif
}

bool CrashHandler::IsInstalled()
{
#ifdef Q_OS_WIN
    return g_state.installed;
#else
    return false;
#endif
}

QString CrashHandler::TakeLastCrash(const QString& dump_dir)
{
    QFile marker(QDir(dump_dir).filePath(kMarker));
    if (!marker.open(QIODevice::ReadOnly)) {
        return QString();
    }
    const QString name = QString::fromUtf8(marker.readAll()).trimmed();
    marker.close();
    marker.remove();
    return QFileInfo::exists(QDir(dump_dir).filePath(name)) ? name : QString();
}

std::optional<CrashHandler::CrashKind> CrashHandler::ParseKind(const QString& name)
{
    if (name == u"access") {
        return CrashKind::AccessViolation;
    }
    if (name == u"stack") {
        return CrashKind::StackOverflow;
    }
    if (name == u"abort") {
        return CrashKind::Abort;
    }
    if (name == u"exception") {
        return CrashKind::Exception;
    }
    return std::nullopt;
}

void CrashHandler::Crash(CrashKind kind)
{
    switch (kind) {
        case CrashKind::AccessViolation: {
            int* volatile nowhere = nullptr;
            *nowhere = 1;
            break;
        }
        case CrashKind::StackOverflow:
            Overflow(0);
            break;
        case CrashKind::Abort:
            break;
        case CrashKind::Exception:
            throw std::runtime_error("the crash asked for with --crash exception");
    }
    std::abort();
}

}  // namespace tsuzuku

#ifdef Q_OS_WIN

namespace {

// Each thread started, also those of the libraries and of Windows: the room
// for the handler that the thread installing it has (CrashHandler::Install()),
// unless its stack is small. Whether the handler is installed yet or not: it
// may be later, from the settings, while the thread runs (code review).
// Windows keeps less by default: a stack overflow on another thread ended the
// program now and then with an access violation, before the handler could
// write the dump (M27-R1: on CI's Windows; docs/milestones/M28-layout.md,
// 設計重點 10).
void NTAPI KeepRoomForTheHandler(PVOID /*module*/, DWORD reason, PVOID /*reserved*/)
{
    if (reason != DLL_THREAD_ATTACH) {
        return;
    }
    ULONG_PTR low = 0;
    ULONG_PTR high = 0;
    GetCurrentThreadStackLimits(&low, &high);
    if (high - low >= tsuzuku::kSmallestStackWithRoom) {
        ULONG guarantee = tsuzuku::kStackGuarantee;
        SetThreadStackGuarantee(&guarantee);
    }
}

}  // namespace

// A callback of the program's thread-local storage, called as each thread
// starts (DLL_THREAD_ATTACH).
#pragma comment(linker, "/INCLUDE:_tls_used")
#pragma comment(linker, "/INCLUDE:tsuzuku_keep_room_for_the_handler")
#pragma const_seg(".CRT$XLB")
extern "C" const PIMAGE_TLS_CALLBACK tsuzuku_keep_room_for_the_handler = KeepRoomForTheHandler;
#pragma const_seg()

#endif
