#pragma once

#include <QString>

#include <optional>

namespace tsuzuku {

// When the program crashes (docs/project_plan.md, 當機處理; docs/milestones/
// M10-progress-diagnostics.md, 當機傾印): on Windows, a minidump in the log
// folder and a last line in the log saying why; elsewhere nothing, the
// system's crash reports. Caught: unhandled exceptions (access violations,
// stack overflows, C++ exceptions nothing catches), abort() (Qt's qFatal()
// too), std::terminate(), pure virtual calls and the C runtime's invalid
// parameters. The dump is written by a thread made when installing: the
// thread that crashed may have no stack left; and with memory kept aside
// when installing, let go of first: the program may have run out of it
// (docs/milestones/M18.5-memory.md, 工作項目 6). Then the program ends at once,
// without Windows' "stopped working" window. Use it from the main thread.
class CrashHandler {
public:
    // The dumps kept in the folder: the older ones go when installing.
    static constexpr int kDumpsKept = 5;

    // The ways --crash crashes the program (acceptance; tests in a child
    // process).
    enum class CrashKind {
        AccessViolation,
        StackOverflow,
        Abort,
        Exception,  // a C++ exception nothing catches
    };

    // Starts handling crashes: dumps go to dump_dir (made when missing), named
    // tsuzuku-<date>-<time>.dmp, and the last line to log_file (none when
    // empty); only the newest keep dumps stay, the others are deleted now.
    // False, with why in *error, when it cannot, and always outside Windows.
    static bool Install(const QString& dump_dir, const QString& log_file, int keep = kDumpsKept,
                        QString* error = nullptr);
    // Stops handling crashes: the handlers before are back.
    static void Uninstall();
    static bool IsInstalled();

    // Puts the handler of the unhandled exceptions back where another module
    // replaced it (M10-02): Windows keeps one for a process, and some modules
    // loaded into it set their own, which end the program without a dump; the
    // input method Weasel does when a window gets the focus. The name of the
    // module that had replaced it, or empty when it was in place or is not
    // installed. Any thread; the handler also does it itself each second.
    static QString Reinstall();

    // The name of the dump the last crash wrote in dump_dir, told once: the
    // next start says so. Empty when there was none.
    static QString TakeLastCrash(const QString& dump_dir);

    // --crash's names: access, stack, abort, exception.
    static std::optional<CrashKind> ParseKind(const QString& name);
    // Crashes the program as kind says.
    [[noreturn]] static void Crash(CrashKind kind);
};

}  // namespace tsuzuku
