// tsuzuku-decode-check: decodes every image of a folder as Tsuzuku does and
// lists the results (docs/milestones/M4-image-decoding.md, 解碼檢查工具).

#include <QCoreApplication>
#include <QLoggingCategory>
#include <QString>

#include <cstdio>

#ifdef Q_OS_WIN
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#include "DecodeCheck.h"

namespace {

// Writes a line to stdout or stderr. A Windows console gets UTF-16 text, so
// that any file name shows whatever the console's code page; a file or a pipe
// gets UTF-8.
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
    QCoreApplication app(argc, argv);
    // The table already says what the log would (ImageLoader logs every failure).
    QLoggingCategory::setFilterRules(QStringLiteral("tsuzuku.*=false"));

    using namespace tsuzuku::decode_check;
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
    return Run(*options, [](const QString& line) { WriteLine(stdout, line); });
}
