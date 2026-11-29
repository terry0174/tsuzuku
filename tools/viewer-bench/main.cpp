// tsuzuku-viewer-bench: compares how fast Tsuzuku, MangaMeeyaCE and
// Honeyview show the pages of the same test data, on this computer's screen
// (docs/milestones/M19.5-quality.md, 效能的對照).

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QThread>

#include <cstdio>
#include <utility>

#include "Bench.h"
#include "Desktop.h"
#include "ViewerBench.h"
#include "Viewers.h"

namespace {

using namespace tsuzuku::viewer_bench;

// Writes a line to stdout or stderr. A Windows console gets UTF-16 text, so
// that any path shows whatever the console's code page; a file or a pipe
// gets UTF-8 (as tsuzuku-memory-check).
void WriteLine(FILE* stream, const QString& line)
{
    const QString text = line + QLatin1Char('\n');
    const HANDLE handle = GetStdHandle(stream == stderr ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (handle != INVALID_HANDLE_VALUE && GetConsoleMode(handle, &mode)) {
        DWORD written = 0;
        WriteConsoleW(handle, reinterpret_cast<const wchar_t*>(text.utf16()),
                      static_cast<DWORD>(text.size()), &written, nullptr);
        return;
    }
    const QByteArray utf8 = text.toUtf8();
    std::fwrite(utf8.constData(), 1, static_cast<size_t>(utf8.size()), stream);
    std::fflush(stream);
}

bool WriteFile(const QString& path, const QByteArray& bytes)
{
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}

// A viewer's name in the report: its kind's, with the version (5.53) when
// another of the same kind is measured too (and its place among them when
// the versions are the same).
QString NameFor(Viewer viewer, const QString& source,
                const QList<std::pair<Viewer, QString>>& sources)
{
    const QString version = FileVersion(SourceProgram(viewer, source));
    int same_kind = 0;
    int same_version = 0;
    int place = 0;
    for (const auto& [kind, folder] : sources) {
        if (kind != viewer) {
            continue;
        }
        ++same_kind;
        if (FileVersion(SourceProgram(kind, folder)) == version) {
            ++same_version;
        }
        if (folder == source) {
            place = same_kind;
        }
    }
    if (same_kind < 2) {
        return NameOf(viewer);
    }
    QStringList parts = version.split(QLatin1Char('.'), Qt::SkipEmptyParts);
    while (parts.size() > 2 && parts.last() == QLatin1String("0")) {
        parts.removeLast();
    }
    QString name = NameOf(viewer) + QLatin1Char(' ') +
                   (parts.isEmpty() ? QString::number(place) : parts.join(QLatin1Char('.')));
    if (!parts.isEmpty() && same_version > 1) {
        name += QStringLiteral(" (%1)").arg(place);
    }
    return name;
}

// The environment as lines for summary.txt.
QStringList Describe(const QJsonObject& environment)
{
    QStringList lines;
    for (auto it = environment.begin(); it != environment.end(); ++it) {
        QString value;
        if (it.value().isObject()) {
            const QJsonObject object = it.value().toObject();
            QStringList parts;
            for (auto part = object.begin(); part != object.end(); ++part) {
                parts << QStringLiteral("%1 %2").arg(
                    part.key(),
                    part.value().toObject().value(QStringLiteral("version")).toString());
            }
            value = parts.join(QStringLiteral(", "));
        } else if (it.value().isArray()) {
            QStringList parts;
            for (const QJsonValue& part : it.value().toArray()) {
                parts << part.toString();
            }
            value = parts.join(QStringLiteral(", "));
        } else {
            value = it.value().toVariant().toString();
        }
        lines << QStringLiteral("%1: %2").arg(it.key(), value);
    }
    return lines;
}

}  // namespace

int main(int argc, char* argv[])
{
    // The screen's own pixels, as Desktop Duplication's: windows' places not
    // scaled for the display scale.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    QCoreApplication app(argc, argv);

    QString error;
    std::optional<Options> options = ParseArguments(QCoreApplication::arguments().mid(1), &error);
    if (!options) {
        WriteLine(stderr, error);
        WriteLine(stderr, QStringLiteral("Run with --help for the options."));
        return 2;
    }
    if (options->help) {
        WriteLine(stdout, Usage());
        return 0;
    }
    const QString tool_folder = QCoreApplication::applicationDirPath();
    if (options->tsuzuku.isEmpty()) {
        options->tsuzuku = tool_folder;
    }
    if (options->work.isEmpty()) {
        options->work = QDir(tool_folder).filePath(QStringLiteral("../scratch/viewer-bench"));
    }
    options->work = QDir::cleanPath(QDir(options->work).absolutePath());
    options->data = QDir::cleanPath(QDir(options->data).absolutePath());

    for (const QString& data :
         {QStringLiteral("1000-images/0001.jpg"), QStringLiteral("archive-pages.zip")}) {
        if (!QFileInfo::exists(QDir(options->data).filePath(data))) {
            WriteLine(stderr, QStringLiteral("no %1 in %2: make the test data with "
                                             "scripts/make-test-folders.ps1")
                                  .arg(data, QDir::toNativeSeparators(options->data)));
            return 3;
        }
    }

    QList<std::pair<Viewer, QString>> sources{{Viewer::Tsuzuku, options->tsuzuku}};
    if (!options->mangameeya.isEmpty()) {
        sources.append({Viewer::MangaMeeya, options->mangameeya});
    }
    for (const QString& honeyview : options->honeyview) {
        sources.append({Viewer::Honeyview, honeyview});
    }
    if (!options->prepare_only) {
        QStringList running;
        for (const auto& [viewer, source] : sources) {
            running << RunningPrograms(ProgramNames(viewer));
        }
        if (!running.isEmpty()) {
            WriteLine(stderr, QStringLiteral("Close %1 first: it would get the files of the copy "
                                             "measured.")
                                  .arg(running.join(QStringLiteral(", "))));
            return 3;
        }
    }

    WriteLine(
        stdout,
        QStringLiteral("Copying the viewers into %1").arg(QDir::toNativeSeparators(options->work)));
    QList<ViewerSetup> setups;
    for (const auto& [viewer, source] : sources) {
        const QString name = NameFor(viewer, source, sources);
        std::optional<ViewerSetup> setup = PrepareCopy(viewer, source, options->work, name, &error);
        if (!setup) {
            WriteLine(stderr, error);
            return 3;
        }
        if (setup->version.isEmpty() && viewer == Viewer::Tsuzuku &&
            QDir(source) == QDir(tool_folder)) {
            setup->version = QStringLiteral(TSUZUKU_VERSION);  // built with this tool
        }
        WriteLine(stdout, QStringLiteral("  %1 %2").arg(name, setup->version.isEmpty()
                                                                  ? QStringLiteral("(no version)")
                                                                  : setup->version));
        setups << *setup;
    }
    if (options->prepare_only) {
        WriteLine(stdout, QStringLiteral("Prepared; the viewers would be started as:"));
        for (const ViewerSetup& setup : setups) {
            for (const QString& path :
                 {QDir(options->data).filePath(QStringLiteral("1000-images/0001.jpg")),
                  QDir(options->data).filePath(QStringLiteral("archive-pages.zip"))}) {
                WriteLine(stdout,
                          QStringLiteral("  ") +
                              CommandLine(setup.program, OpenArguments(setup.viewer, path)));
            }
        }
        return 0;
    }

    WriteLine(stdout, QStringLiteral("\nThis takes about %1 minutes. Do not use the mouse or the "
                                     "keyboard until it is done: it stops when they are used.\n"
                                     "Starting in %2 s (Ctrl+C to cancel).")
                          .arg(EstimatedMinutes(*options, static_cast<int>(setups.size())))
                          .arg(options->start_s));
    QThread::sleep(static_cast<unsigned long>(options->start_s));

    Bench bench(*options, setups, [](const QString& line) { WriteLine(stdout, line); });
    const Bench::Outcome outcome = bench.Run();

    const QString folder =
        QDir(options->work)
            .filePath(QStringLiteral("results/") +
                      QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")));
    QStringList summary = Describe(bench.GetEnvironment());
    summary << QString() << FormatSummary(bench.GetMeasurements());
    if (outcome == Bench::Outcome::Stopped) {
        summary << QString() << QStringLiteral("Stopped: the mouse or the keyboard was used.");
    } else if (outcome == Bench::Outcome::Failed) {
        summary << QString() << QStringLiteral("Failed: %1").arg(bench.GetError());
    }
    const QByteArray json =
        QJsonDocument(ToJson(bench.GetMeasurements(), bench.GetEnvironment())).toJson();
    if (!QDir().mkpath(folder) ||
        !WriteFile(QDir(folder).filePath(QStringLiteral("summary.txt")),
                   (summary.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n")).toUtf8()) ||
        !WriteFile(QDir(folder).filePath(QStringLiteral("results.json")), json)) {
        WriteLine(stderr, QStringLiteral("cannot write the results into %1")
                              .arg(QDir::toNativeSeparators(folder)));
    }

    WriteLine(stdout, QString());
    for (const QString& line : summary) {
        WriteLine(stdout, line);
    }
    WriteLine(stdout,
              QStringLiteral("\nThe results are in %1").arg(QDir::toNativeSeparators(folder)));
    switch (outcome) {
        case Bench::Outcome::Stopped:
            return 4;
        case Bench::Outcome::Failed:
            return 3;
        case Bench::Outcome::Done:
            break;
    }
    for (const Measurement& measurement : bench.GetMeasurements()) {
        if (measurement.failures > 0) {
            return 1;
        }
    }
    return 0;
}
