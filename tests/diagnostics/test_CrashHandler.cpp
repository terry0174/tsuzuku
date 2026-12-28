#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QTest>

#include <atomic>
#include <cstring>
#include <thread>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h.
#include <psapi.h>

#include <crtdbg.h>
// After windows.h, which they need.
#include <dbghelp.h>
#include <werapi.h>

#pragma comment(lib, "wer.lib")
#endif

#include "diagnostics/CrashHandler.h"
#include "diagnostics/Logger.h"

#ifdef Q_OS_WIN

// What a pure virtual function's place in a class's table calls (the C++
// runtime), declared in no header.
extern "C" int __cdecl _purecall();

namespace {

std::atomic<bool> g_crash_at_exit{false};

// What another module's filter may do, the input method Weasel's for one
// (M10-02): end the program, without a dump.
LONG WINAPI EndQuietly(EXCEPTION_POINTERS* /*exception*/)
{
    TerminateProcess(GetCurrentProcess(), 77);
    return EXCEPTION_EXECUTE_HANDLER;
}

// In place of the C runtime's way with an invalid parameter (a path too long
// for the handler, before M24): the child ends with 9, without its window.
void __cdecl EndForInvalidParameter(const wchar_t* /*expression*/, const wchar_t* /*function*/,
                                    const wchar_t* /*file*/, unsigned int /*line*/,
                                    uintptr_t /*reserved*/)
{
    TerminateProcess(GetCurrentProcess(), 9);
}

// A TLS callback of the program: ExitProcess() calls it once Windows has
// ended the other threads, the dump thread too, as it calls the libraries
// to end and destroy their static objects. Windows ignores an exception
// there, but not abort(), std::terminate(), a pure virtual function called
// or an invalid parameter; with the debug runtime only the pure virtual
// function reaches the handler.
void NTAPI CrashAtExit(PVOID /*module*/, DWORD reason, PVOID /*reserved*/)
{
    if (reason == DLL_PROCESS_DETACH && g_crash_at_exit.load()) {
        _purecall();
    }
}

// A handler before the program's that needs more of the stack than Windows
// keeps for handling a stack overflow, as dispatching it may itself (M27-R1:
// on CI's processors now and then); "stack-thread-deep".
LONG WINAPI TakeRoom(EXCEPTION_POINTERS* exception)
{
    if (exception->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW) {
        volatile char room[32 * 1024];
        room[0] = 1;
        room[sizeof room - 1] = room[0];
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

#pragma comment(linker, "/INCLUDE:_tls_used")
#pragma comment(linker, "/INCLUDE:tsuzuku_test_crash_at_exit")
#pragma const_seg(".CRT$XLB")
extern "C" const PIMAGE_TLS_CALLBACK tsuzuku_test_crash_at_exit = CrashAtExit;
#pragma const_seg()

#endif

namespace tsuzuku {

namespace {

// The child process of the tests: crashes as asked, with the handler
// installed, its dumps and log in dir; "at-exit" while the process ends,
// "replaced" by an access violation once another module has set its filter,
// "out-of-memory" by one once memory ran out, "stack-thread" by a stack
// overflow on another thread, "stack-thread-deep" by one there handled by
// one more taking room (Windows). "long-path": only installs the
// handler in dir, which is too long for it, and ends with 0 when that fails
// as it should.
int CrashChild(const QString& kind, const QString& dir)
{
#ifdef Q_OS_WIN
    // Should the handler fail, no window of Windows' error reporting.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
#ifdef Q_OS_WIN
    if (kind == QLatin1String("qfatal")) {
        // Qt's fatal message (M31.5, CF-08) through the program's logger,
        // as in the program. No window should anything go wrong: the debug
        // runtime's report to the debugger only, none of Windows' error
        // reporting for a fast fail (build/scratch/m315-harness/
        // fastfail_check.cpp checked it first).
        WerSetFlags(WER_FAULT_REPORTING_NO_UI);
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
        _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_DEBUG);
        LoggerOptions options;
        options.log_dir = dir;
        options.echo = false;
        if (!Logger::Start(options)) {
            return 3;
        }
        if (!CrashHandler::Install(dir, Logger::GetCurrentFile())) {
            return 4;
        }
        qFatal("the test's fatal message");
    }
    const bool at_exit = kind == QLatin1String("at-exit");
    const bool replaced = kind == QLatin1String("replaced");
    const bool out_of_memory = kind == QLatin1String("out-of-memory");
    const bool on_thread =
        kind == QLatin1String("stack-thread") || kind == QLatin1String("stack-thread-deep");
    if (kind == QLatin1String("long-path")) {
        // The debug runtime's report of its check to the debugger only, not
        // in a window.
        _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
        _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_DEBUG);
        _set_invalid_parameter_handler(EndForInvalidParameter);
        QString error;
        if (CrashHandler::Install(dir, dir + QStringLiteral("/test.log"), CrashHandler::kDumpsKept,
                                  &error)) {
            return 8;
        }
        return error == QLatin1String("the path is too long") ? 0 : 7;
    }
#else
    const bool at_exit = false;
    const bool replaced = false;
    const bool out_of_memory = false;
    const bool on_thread = false;
#endif
    std::optional<CrashHandler::CrashKind> crash = CrashHandler::ParseKind(kind);
    if (replaced || out_of_memory) {
        crash = CrashHandler::CrashKind::AccessViolation;
    } else if (on_thread) {
        crash = CrashHandler::CrashKind::StackOverflow;
    }
    if (!crash && !at_exit) {
        return 2;
    }
    QFile log(dir + QStringLiteral("/test.log"));
    if (!log.open(QIODevice::WriteOnly)) {
        return 3;
    }
    log.write("the first line\n");
    log.flush();  // kept open, as the logger keeps its file
    if (!CrashHandler::Install(dir, log.fileName())) {
        return 4;
    }
#ifdef Q_OS_WIN
    if (at_exit) {
        g_crash_at_exit = true;
        ExitProcess(0);
    }
    if (out_of_memory) {
        // A job lets this process take 64 MB more than it has, and it takes
        // all of them: memory runs out for it alone, as at the system's
        // limit (docs/milestones/M18.5-memory.md, 工作項目 6).
        PROCESS_MEMORY_COUNTERS_EX counters{};
        GetProcessMemoryInfo(GetCurrentProcess(),
                             reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&counters),
                             sizeof counters);
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit{};
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
        limit.ProcessMemoryLimit = counters.PrivateUsage + (SIZE_T(64) << 20);
        const HANDLE job = CreateJobObjectW(nullptr, nullptr);
        if (job == nullptr ||
            !SetInformationJobObject(job, JobObjectExtendedLimitInformation, &limit,
                                     sizeof limit) ||
            !AssignProcessToJobObject(job, GetCurrentProcess())) {
            return 5;
        }
        for (SIZE_T size = SIZE_T(16) << 20; size >= 4096; size /= 2) {
            while (VirtualAlloc(nullptr, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE) !=
                   nullptr) {
            }
        }
    }
    if (replaced) {
        SetUnhandledExceptionFilter(EndQuietly);
        // Until the handler is back: a look puts EndQuietly() in its place,
        // and it back again.
        for (int i = 0; i < 100; ++i) {
            Sleep(50);
            const LPTOP_LEVEL_EXCEPTION_FILTER current = SetUnhandledExceptionFilter(EndQuietly);
            if (current != EndQuietly) {
                SetUnhandledExceptionFilter(current);
                break;
            }
        }
    }
    if (on_thread) {
        if (kind == QLatin1String("stack-thread-deep")) {
            AddVectoredExceptionHandler(1, TakeRoom);
        }
        std::thread([overflow = *crash] { CrashHandler::Crash(overflow); }).join();
    }
#endif
    CrashHandler::Crash(*crash);
}

}  // namespace

class TestCrashHandler : public QObject {
    Q_OBJECT

private slots:
    void parseKind_names_giveTheKinds();
    void takeLastCrash_noMarker_isEmpty();
#ifdef Q_OS_WIN
    void crash_eachKind_leavesADumpAndALastLogLine_data();
    void crash_eachKind_leavesADumpAndALastLogLine();
    void crash_whileTheProcessEnds_endsAtOnce();
    void crash_afterAnotherModuleSetItsFilter_stillWritesTheDump();
    void crash_memoryRanOut_stillWritesTheDump();
    void crash_qtFatalMessage_leavesADumpAndTheMessage();
    void crash_folderPastMaxPath_stillWritesTheDump();
    void crash_stackOverflowOnAnotherThread_stillWritesTheDump_data();
    void crash_stackOverflowOnAnotherThread_stillWritesTheDump();
    void install_pathTooLong_failsAndSaysWhy();
    void reinstall_replacedByAnotherModule_putsItBackAndNamesIt();
    void install_moreDumpsThanKept_deletesTheOldest();
    void install_again_isFineAndUninstallUndoesIt();
    void threadsStarted_haveRoomForTheHandlerUnlessTheirStackIsSmall();
#else
    void install_notOnWindows_saysWhy();
#endif
};

void TestCrashHandler::parseKind_names_giveTheKinds()
{
    using Kind = CrashHandler::CrashKind;
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("access")), Kind::AccessViolation);
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("stack")), Kind::StackOverflow);
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("abort")), Kind::Abort);
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("exception")), Kind::Exception);
    QCOMPARE(CrashHandler::ParseKind(QStringLiteral("other")), std::nullopt);
}

void TestCrashHandler::takeLastCrash_noMarker_isEmpty()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(CrashHandler::TakeLastCrash(dir.path()).isEmpty());
}

#ifdef Q_OS_WIN

void TestCrashHandler::crash_eachKind_leavesADumpAndALastLogLine_data()
{
    QTest::addColumn<QString>("kind");
    QTest::addColumn<quint32>("code");
    QTest::addColumn<QString>("reason");

    QTest::newRow("access violation")
        << QStringLiteral("access") << quint32(0xC0000005) << QStringLiteral("access violation");
    QTest::newRow("stack overflow")
        << QStringLiteral("stack") << quint32(0xC00000FD) << QStringLiteral("stack overflow");
    QTest::newRow("abort") << QStringLiteral("abort") << quint32(0xE0000001)
                           << QStringLiteral("abort()");
    QTest::newRow("C++ exception") << QStringLiteral("exception") << quint32(0xE06D7363)
                                   << QStringLiteral("C++ exception nothing caught");
}

void TestCrashHandler::crash_eachKind_leavesADumpAndALastLogLine()
{
    // docs/milestones/M10-progress-diagnostics.md, 當機傾印.
    QFETCH(QString, kind);
    QFETCH(quint32, code);
    QFETCH(QString, reason);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), kind, dir.path()});
    QVERIFY(child.waitForFinished(60'000));

    // The program ended with the crash's code: no window waited.
    QCOMPARE(quint32(child.exitCode()), code);
    const QStringList dumps =
        QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files);
    QCOMPARE(dumps.size(), 1);
    QFile dump(dir.filePath(dumps.first()));
    QVERIFY(dump.open(QIODevice::ReadOnly));
    QByteArray data = dump.readAll();
    QVERIFY(data.startsWith("MDMP"));
    // The exception, on the thread that crashed.
    PMINIDUMP_DIRECTORY directory = nullptr;
    void* stream = nullptr;
    ULONG size = 0;
    QVERIFY(MiniDumpReadDumpStream(data.data(), ExceptionStream, &directory, &stream, &size));
    QVERIFY(size >= sizeof(MINIDUMP_EXCEPTION_STREAM));
    const auto* exception = static_cast<const MINIDUMP_EXCEPTION_STREAM*>(stream);
    QCOMPARE(quint32(exception->ExceptionRecord.ExceptionCode), code);
    QVERIFY(exception->ThreadId != 0);

    // The log: what it had, then why it crashed and where the dump is.
    QFile log(dir.filePath(QStringLiteral("test.log")));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QStringList lines = QString::fromUtf8(log.readAll()).trimmed().split(u'\n');
    QCOMPARE(lines.size(), 2);
    QCOMPARE(lines[0], QStringLiteral("the first line"));
    QVERIFY2(lines[1].contains(QStringLiteral("[critical] tsuzuku.app")), qPrintable(lines[1]));
    QVERIFY2(lines[1].contains(QStringLiteral("Crashed: ")), qPrintable(lines[1]));
    QVERIFY2(lines[1].contains(reason), qPrintable(lines[1]));
    QVERIFY2(lines[1].contains(QStringLiteral("0x%1").arg(code, 8, 16, QLatin1Char('0')),
                               Qt::CaseInsensitive),
             qPrintable(lines[1]));
    QVERIFY2(lines[1].endsWith(QStringLiteral("minidump written to ") + dumps.first()),
             qPrintable(lines[1]));

    // The next start is told, once.
    QCOMPARE(CrashHandler::TakeLastCrash(dir.path()), dumps.first());
    QVERIFY(CrashHandler::TakeLastCrash(dir.path()).isEmpty());
}

void TestCrashHandler::crash_qtFatalMessage_leavesADumpAndTheMessage()
{
    // Qt's fatal messages (qFatal(); Qt's own, as "QThread: Destroyed while
    // thread is still running") end in a fast fail on Windows, which no
    // handler sees: no dump, nothing told at the next start (M31.5, CF-08).
    // Logged, then ended as abort() is.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), QStringLiteral("qfatal"), dir.path()});
    QVERIFY(child.waitForFinished(60'000));
    QCOMPARE(quint32(child.exitCode()), quint32(0xE0000001));  // as abort()
    const QStringList dumps =
        QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files);
    QCOMPARE(dumps.size(), 1);
    const QStringList logs =
        QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.log")}, QDir::Files);
    QCOMPARE(logs.size(), 1);
    QFile log(dir.filePath(logs.first()));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QStringList lines = QString::fromUtf8(log.readAll()).trimmed().split(u'\n');
    QVERIFY(lines.size() >= 2);
    const QString fatal = lines[lines.size() - 2];
    QVERIFY2(fatal.contains(QStringLiteral("[fatal]")) &&
                 fatal.contains(QStringLiteral("the test's fatal message")),
             qPrintable(fatal));
    QVERIFY2(lines.last().contains(QStringLiteral("Crashed: ")) &&
                 lines.last().contains(QStringLiteral("abort()")),
             qPrintable(lines.last()));
    QCOMPARE(CrashHandler::TakeLastCrash(dir.path()), dumps.first());
}

void TestCrashHandler::crash_whileTheProcessEnds_endsAtOnce()
{
    // Windows has ended the other threads, the dump thread too: nothing can
    // be written, and nothing is waited for.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QProcess child;
    QElapsedTimer timer;
    timer.start();
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), QStringLiteral("at-exit"), dir.path()});
    QVERIFY(child.waitForFinished(120'000));

    // Ended by the handler, with its code for a pure virtual function called.
    QCOMPARE(quint32(child.exitCode()), quint32(0xE0000003));
    QVERIFY2(timer.elapsed() < 30'000, qPrintable(QString::number(timer.elapsed())));
}

void TestCrashHandler::crash_afterAnotherModuleSetItsFilter_stillWritesTheDump()
{
    // M10-02: the input method Weasel sets its own filter when a window gets
    // the focus, which ended the program without a dump. The handler is put
    // back within a second.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), QStringLiteral("replaced"), dir.path()});
    QVERIFY(child.waitForFinished(60'000));

    QCOMPARE(quint32(child.exitCode()), quint32(0xC0000005));  // not 77, EndQuietly()'s
    QCOMPARE(QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files).size(), 1);
}

void TestCrashHandler::crash_memoryRanOut_stillWritesTheDump()
{
    // docs/milestones/M18.5-memory.md, 工作項目 6: crashed for memory running
    // out (the thumbnail cache of 4096 MB in 512, a 2026-11-27 test), the
    // dump could not be written either. Memory kept aside for it is let go
    // first.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), QStringLiteral("out-of-memory"), dir.path()});
    QVERIFY(child.waitForFinished(60'000));

    QCOMPARE(quint32(child.exitCode()), quint32(0xC0000005));
    const QStringList dumps =
        QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files);
    QCOMPARE(dumps.size(), 1);
    QFile log(dir.filePath(QStringLiteral("test.log")));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QString last = QString::fromUtf8(log.readAll()).trimmed().section(u'\n', -1);
    QVERIFY2(last.endsWith(QStringLiteral("minidump written to ") + dumps.first()),
             qPrintable(last));
}

void TestCrashHandler::crash_folderPastMaxPath_stillWritesTheDump()
{
    // A portable copy in a deep folder: its log folder past MAX_PATH (260),
    // which Windows refuses without \\?\ unless the program says it takes
    // long paths (M24: nothing was written).
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString deep = dir.path() + QLatin1Char('/') + QString(120, QLatin1Char('a')) +
                         QLatin1Char('/') + QString(120, QLatin1Char('b'));
    QVERIFY(QDir().mkpath(deep));
    QVERIFY(QDir::toNativeSeparators(deep).size() > MAX_PATH);
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), QStringLiteral("access"), deep});
    QVERIFY(child.waitForFinished(60'000));

    QCOMPARE(quint32(child.exitCode()), quint32(0xC0000005));
    const QStringList dumps = QDir(deep).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files);
    QCOMPARE(dumps.size(), 1);
    QFile log(deep + QStringLiteral("/test.log"));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QString last = QString::fromUtf8(log.readAll()).trimmed().section(u'\n', -1);
    QVERIFY2(last.endsWith(QStringLiteral("minidump written to ") + dumps.first()),
             qPrintable(last));
    QCOMPARE(CrashHandler::TakeLastCrash(deep), dumps.first());
}

void TestCrashHandler::crash_stackOverflowOnAnotherThread_stillWritesTheDump_data()
{
    QTest::addColumn<QString>("kind");
    QTest::newRow("as it is") << QStringLiteral("stack-thread");
    // docs/milestones/M28-layout.md, 設計重點 10 (M27-R1): on CI's Windows
    // now and then an access violation, no dump: the handling needed more of
    // the stack than Windows keeps for it on a thread other than the one
    // that installed the handler.
    QTest::newRow("its handling taking room") << QStringLiteral("stack-thread-deep");
}

void TestCrashHandler::crash_stackOverflowOnAnotherThread_stillWritesTheDump()
{
    // Not the main thread (the scheduler's, a decoding library's): the room
    // kept on the stack for the handler (M24, 5.2), on each thread (M28).
    QFETCH(QString, kind);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), kind, dir.path()});
    QVERIFY(child.waitForFinished(60'000));

    QCOMPARE(quint32(child.exitCode()), quint32(0xC00000FD));
    const QStringList dumps =
        QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files);
    QCOMPARE(dumps.size(), 1);
    QFile log(dir.filePath(QStringLiteral("test.log")));
    QVERIFY(log.open(QIODevice::ReadOnly));
    const QString last = QString::fromUtf8(log.readAll()).trimmed().section(u'\n', -1);
    QVERIFY2(last.contains(QStringLiteral("stack overflow")), qPrintable(last));
    QVERIFY2(last.endsWith(QStringLiteral("minidump written to ") + dumps.first()),
             qPrintable(last));
}

void TestCrashHandler::install_pathTooLong_failsAndSaysWhy()
{
    // Past what the handler keeps for the crash (M24: the C runtime's check
    // ended the program at once, without a word). In a child process, so
    // that such an end is the child's.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString deep = dir.path();
    while (deep.size() <= 1100) {
        deep += QLatin1Char('/') + QString(200, QLatin1Char('c'));
    }
    QVERIFY(QDir().mkpath(deep));
    QProcess child;
    child.start(QCoreApplication::applicationFilePath(),
                {QStringLiteral("--crash-child"), QStringLiteral("long-path"), deep});
    QVERIFY(child.waitForFinished(60'000));

    // 0: Install() failed and said why; 9: the C runtime ended it.
    QCOMPARE(child.exitCode(), 0);
}

void TestCrashHandler::reinstall_replacedByAnotherModule_putsItBackAndNamesIt()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(CrashHandler::Install(dir.path(), QString()));
    QVERIFY(CrashHandler::Reinstall().isEmpty());  // in place

    SetUnhandledExceptionFilter(EndQuietly);
    const QString module = CrashHandler::Reinstall();

    // EndQuietly() is in this program.
    QCOMPARE(module, QFileInfo(QCoreApplication::applicationFilePath()).fileName());
    const LPTOP_LEVEL_EXCEPTION_FILTER handler = SetUnhandledExceptionFilter(EndQuietly);
    QVERIFY(handler != EndQuietly);
    SetUnhandledExceptionFilter(handler);
    CrashHandler::Uninstall();
    SetUnhandledExceptionFilter(EndQuietly);
    QVERIFY(CrashHandler::Reinstall().isEmpty());  // not installed: left as it is
    QCOMPARE(SetUnhandledExceptionFilter(nullptr), EndQuietly);
}

void TestCrashHandler::install_moreDumpsThanKept_deletesTheOldest()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    for (int day = 1; day <= 7; ++day) {
        QFile dump(dir.filePath(
            QStringLiteral("tsuzuku-202611%1-120000.dmp").arg(day, 2, 10, QLatin1Char('0'))));
        QVERIFY(dump.open(QIODevice::WriteOnly));
    }

    QString error;
    QVERIFY2(CrashHandler::Install(dir.path(), QString(), 5, &error), qPrintable(error));
    CrashHandler::Uninstall();

    QCOMPARE(QDir(dir.path()).entryList({QStringLiteral("tsuzuku-*.dmp")}, QDir::Files),
             (QStringList{QStringLiteral("tsuzuku-20261103-120000.dmp"),
                          QStringLiteral("tsuzuku-20261104-120000.dmp"),
                          QStringLiteral("tsuzuku-20261105-120000.dmp"),
                          QStringLiteral("tsuzuku-20261106-120000.dmp"),
                          QStringLiteral("tsuzuku-20261107-120000.dmp")}));
}

void TestCrashHandler::install_again_isFineAndUninstallUndoesIt()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const LPTOP_LEVEL_EXCEPTION_FILTER before = SetUnhandledExceptionFilter(nullptr);
    SetUnhandledExceptionFilter(before);

    QVERIFY(CrashHandler::Install(dir.path(), QString()));
    QVERIFY(CrashHandler::IsInstalled());
    QVERIFY(CrashHandler::Install(dir.path(), QString()));
    CrashHandler::Uninstall();

    QVERIFY(!CrashHandler::IsInstalled());
    QCOMPARE(SetUnhandledExceptionFilter(before), before);
}

void TestCrashHandler::threadsStarted_haveRoomForTheHandlerUnlessTheirStackIsSmall()
{
    // M27-R1 (docs/milestones/M28-layout.md, 設計重點 10; code review): a
    // thread started keeps the room the installing one has for handling a
    // stack overflow, the handler installed or not (it may be later, from the
    // settings, while the thread runs); not one with a small stack (some
    // libraries' and Windows' may have), whose room it would take.
    const auto room_of_a_thread = [](SIZE_T stack) {
        ULONG room = 0;
        const HANDLE thread = CreateThread(
            nullptr, stack,
            [](LPVOID result) -> DWORD {
                ULONG size = 0;  // 0: what it is
                SetThreadStackGuarantee(&size);
                *static_cast<ULONG*>(result) = size;
                return 0;
            },
            &room, stack != 0 ? STACK_SIZE_PARAM_IS_A_RESERVATION : 0, nullptr);
        if (thread != nullptr) {
            WaitForSingleObject(thread, INFINITE);
            CloseHandle(thread);
        }
        return room;
    };
    QVERIFY(!CrashHandler::IsInstalled());
    QCOMPARE(room_of_a_thread(0), ULONG{64 * 1024});  // the executable's 1 MB
    const ULONG room_of_small = room_of_a_thread(256 * 1024);
    QVERIFY(room_of_small < 64 * 1024);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(CrashHandler::Install(dir.path(), QString()));
    QCOMPARE(room_of_a_thread(0), ULONG{64 * 1024});
    QCOMPARE(room_of_a_thread(256 * 1024), room_of_small);
    CrashHandler::Uninstall();
}

#else

void TestCrashHandler::install_notOnWindows_saysWhy()
{
    // The system's crash reports (docs/project_plan.md, 當機處理).
    QTemporaryDir dir;
    QString error;
    QVERIFY(!CrashHandler::Install(dir.path(), QString(), CrashHandler::kDumpsKept, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!CrashHandler::IsInstalled());
}

#endif

}  // namespace tsuzuku

int main(int argc, char* argv[])
{
    if (argc == 4 && std::strcmp(argv[1], "--crash-child") == 0) {
        return tsuzuku::CrashChild(QString::fromLocal8Bit(argv[2]),
                                   QString::fromLocal8Bit(argv[3]));
    }
    QCoreApplication app(argc, argv);
    tsuzuku::TestCrashHandler test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "test_CrashHandler.moc"
