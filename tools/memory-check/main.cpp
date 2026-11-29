// tsuzuku-memory-check: runs a scenario with the program's window and
// measures its memory against the budget (docs/milestones/M18.5-memory.md,
// 量測工具).

#include <QApplication>
#include <QString>

#include <cstdio>

#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "MemoryCheck.h"
#include "ProcessMemory.h"
#include "Runner.h"
#include "core/Allocator.h"

namespace {

// Writes a line to stdout or stderr. A Windows console gets UTF-16 text, so
// that any file name shows whatever the console's code page; a file or a pipe
// gets UTF-8 (as tsuzuku-decode-check).
void WriteLine(FILE* stream, const QString& line)
{
    const QString text = line + QLatin1Char('\n');
#ifdef Q_OS_WIN
    const HANDLE handle = GetStdHandle(stream == stderr ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode)) {
        DWORD written = 0;
        WriteConsoleW(handle, reinterpret_cast<const wchar_t*>(text.utf16()),
                      static_cast<DWORD>(text.size()), &written, nullptr);
        return;
    }
#endif
    const QByteArray utf8 = text.toUtf8();
    std::fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stream);
    std::fflush(stream);
}

}  // namespace

int main(int argc, char* argv[])
{
    tsuzuku::TuneAllocator();  // as the program
#ifdef Q_OS_WIN
    // Run unattended, made to run out of memory (--limit-mb): should a crash
    // get past the crash handler, no window of Windows' error reporting waits.
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
#endif
    // As the program: the name decides the standard locations (unused here:
    // the data is portable, in a temporary folder).
    QApplication::setApplicationName(QStringLiteral("Tsuzuku"));
    QApplication app(argc, argv);

    using namespace tsuzuku::memory_check;
    QString error;
    const std::optional<Options> options =
        ParseArguments(QCoreApplication::arguments().mid(1), &error);
    if (!options) {
        WriteLine(stderr, error + QLatin1Char('\n'));
        WriteLine(stderr, Usage());
        return 2;
    }
    if (options->help) {
        WriteLine(stdout, Usage());
        return 0;
    }
    // Before the scenario allocates anything much.
    if (options->limit_mb > 0 && !LimitCommit(options->limit_mb, &error)) {
        WriteLine(stderr, error);
        return 2;
    }
    return Run(*options, [](const QString& line) { WriteLine(stdout, line); });
}
