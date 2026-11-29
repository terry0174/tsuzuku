#include "MemoryCheck.h"

#include <QRegularExpression>

#include <algorithm>

namespace tsuzuku::memory_check {

namespace {

struct ScenarioInfo {
    Scenario scenario;
    const char* name;
    bool needs_path;
    bool takes_count;
    int default_count;
    const char* usage;  // its lines in Usage(), after the name and arguments
};

constexpr ScenarioInfo kScenarios[] = {
    {Scenario::Idle, "idle", false, false, 0, "the window without a location"},
    {Scenario::Thumbnails, "thumbs", true, true, 12,
     "the thumbnail mode, scrolled to the end,\n"
     "then [s] seconds more (12)"},
    {Scenario::Preview, "preview", true, true, 40, "the preview mode, turning [pages] (40)"},
    {Scenario::Jump, "jump", true, false, 0, "the preview mode: 5 pages, the last, the first"},
    {Scenario::Double, "double", true, true, 20,
     "the preview mode with the double page,\n"
     "turning [pages] (20)"},
    {Scenario::Reading, "reading", true, true, 40, "the reading mode, going down [pages] (40)"},
    {Scenario::Original, "original", true, false, 0, "the preview mode, fitted, then at 100 %"},
    {Scenario::Animation, "animation", true, true, 8000,
     "the preview mode, the animation playing\n"
     "for [ms] (8000)"},
    {Scenario::Browse, "browse", true, true, 400,
     "the preview mode, [pages] one after\n"
     "another, quickly (400)"},
    {Scenario::Session, "session", true, false, 0,
     "a typical session over the folders of\n"
     "scripts/make-test-folders.ps1: thumbnails,\n"
     "the preview turning pages, the reading\n"
     "mode, back to the thumbnails, a ZIP, a\n"
     "solid 7z, an animation, idle"},
    {Scenario::Soak, "soak", true, true, 20,
     "the session's steps, shorter, [rounds]\n"
     "times (20); at rest at the end of each\n"
     "round, the program should not keep growing"},
};

const ScenarioInfo& InfoOf(Scenario scenario)
{
    for (const ScenarioInfo& info : kScenarios) {
        if (info.scenario == scenario) {
            return info;
        }
    }
    return kScenarios[0];
}

const ScenarioInfo* FindScenario(const QString& name)
{
    for (const ScenarioInfo& info : kScenarios) {
        if (name == QLatin1String(info.name)) {
            return &info;
        }
    }
    return nullptr;
}

// A whole number of at least minimum; nothing otherwise.
std::optional<int> ToNumber(const QString& text, int minimum)
{
    bool ok = false;
    const int value = text.toInt(&ok);
    if (!ok || value < minimum) {
        return std::nullopt;
    }
    return value;
}

QString Mib(double value, int width)
{
    return QStringLiteral("%1").arg(value, width, 'f', 0);
}

QString Seconds(double value, int width)
{
    return QStringLiteral("%1").arg(value, width, 'f', 1);
}

}  // namespace

QString Usage()
{
    QString usage =
        QStringLiteral(
            "Usage: tsuzuku-memory-check <scenario> [path] [count] [options]\n"
            "\n"
            "Runs a scenario with the program's window, drawn off screen, with the default\n"
            "settings in a temporary folder. Measures what the program commits apart from\n"
            "the caches the settings limit (page, thumbnail, solid archive) every %1 ms, in\n"
            "MiB, against the budget: usually (the whole run's median) %2, at most (its\n"
            "peak) %3.\n"
            "\n"
            "Scenarios:\n")
            .arg(kSampleMs)
            .arg(kUsualBudgetMb)
            .arg(kPeakBudgetMb);
    for (const ScenarioInfo& info : kScenarios) {
        QString head = QLatin1String(info.name);
        if (info.needs_path) {
            const bool test_folder =
                info.scenario == Scenario::Session || info.scenario == Scenario::Soak;
            head += test_folder                             ? QStringLiteral(" <test folder>")
                    : info.scenario == Scenario::Original   ? QStringLiteral(" <image>")
                    : info.scenario == Scenario::Thumbnails ? QStringLiteral(" <folder>")
                                                            : QStringLiteral(" <path>");
        }
        if (info.takes_count) {
            head += info.scenario == Scenario::Thumbnails  ? QStringLiteral(" [s]")
                    : info.scenario == Scenario::Animation ? QStringLiteral(" [ms]")
                    : info.scenario == Scenario::Soak      ? QStringLiteral(" [rounds]")
                                                           : QStringLiteral(" [pages]");
        }
        const QStringList lines = QString::fromLatin1(info.usage).split(QLatin1Char('\n'));
        for (qsizetype i = 0; i < lines.size(); ++i) {
            usage +=
                QStringLiteral("  %1 %2\n").arg(i == 0 ? head : QString(), -26).arg(lines.at(i));
        }
    }
    usage += QStringLiteral(
        "\n"
        "Options:\n"
        "  --timeline <file>          every sample as a CSV line\n"
        "  --limit-mb <n>             let the process commit at most n MiB (Windows: a\n"
        "                             job object), to see what running out does\n"
        "  --page-mb <n>              the page cache's limit (default: the settings')\n"
        "  --thumbnail-mb <n>         the thumbnail cache's limit\n"
        "  --decode-mb <n>            the decoding memory budget (default: the settings')\n"
        "  --threads <n>              decoding threads (0: one per processor)\n"
        "  --window <width>x<height>  the window's size (1920x1040)\n"
        "  --keep                     keep the data folder: settings, log, crash dumps\n"
        "  --help                     this text\n"
        "\n"
        "Exit code: 0 within the budget, 1 over it (soak: or growing), 2 wrong\n"
        "arguments, 3 the scenario could not run.\n");
    return usage;
}

QString ScenarioName(Scenario scenario)
{
    return QLatin1String(InfoOf(scenario).name);
}

int DefaultCount(Scenario scenario)
{
    return InfoOf(scenario).default_count;
}

std::optional<Options> ParseArguments(const QStringList& arguments, QString* error)
{
    Options options;
    QStringList positional;
    for (qsizetype i = 0; i < arguments.size(); ++i) {
        const QString& argument = arguments.at(i);
        if (!argument.startsWith(QLatin1String("--"))) {
            positional << argument;
            continue;
        }
        if (argument == QLatin1String("--help")) {
            options.help = true;
            return options;
        }
        if (argument == QLatin1String("--keep")) {
            options.keep = true;
            continue;
        }
        static const QStringList with_value{
            QStringLiteral("--timeline"),  QStringLiteral("--limit-mb"),
            QStringLiteral("--page-mb"),   QStringLiteral("--thumbnail-mb"),
            QStringLiteral("--decode-mb"), QStringLiteral("--threads"),
            QStringLiteral("--window")};
        if (!with_value.contains(argument)) {
            *error = QStringLiteral("unknown option %1").arg(argument);
            return std::nullopt;
        }
        if (i + 1 >= arguments.size()) {
            *error = QStringLiteral("%1 needs a value").arg(argument);
            return std::nullopt;
        }
        const QString value = arguments.at(++i);
        if (argument == QLatin1String("--timeline")) {
            options.timeline = value;
            continue;
        }
        if (argument == QLatin1String("--window")) {
            static const QRegularExpression size(QStringLiteral("^(\\d{1,5})x(\\d{1,5})$"));
            const QRegularExpressionMatch match = size.match(value);
            const int width = match.hasMatch() ? match.captured(1).toInt() : 0;
            const int height = match.hasMatch() ? match.captured(2).toInt() : 0;
            if (width < 1 || height < 1) {
                *error = QStringLiteral("--window takes <width>x<height>, e.g. 1920x1040");
                return std::nullopt;
            }
            options.window = QSize(width, height);
            continue;
        }
        const int minimum = argument == QLatin1String("--threads") ? 0 : 1;
        const std::optional<int> number = ToNumber(value, minimum);
        if (!number) {
            *error = QStringLiteral("%1 takes a whole number of at least %2, not %3")
                         .arg(argument)
                         .arg(minimum)
                         .arg(value);
            return std::nullopt;
        }
        if (argument == QLatin1String("--limit-mb")) {
            options.limit_mb = *number;
        } else if (argument == QLatin1String("--page-mb")) {
            options.page_mb = *number;
        } else if (argument == QLatin1String("--thumbnail-mb")) {
            options.thumbnail_mb = *number;
        } else if (argument == QLatin1String("--decode-mb")) {
            options.decode_mb = *number;
        } else {
            options.threads = *number;
        }
    }

    if (positional.isEmpty()) {
        *error = QStringLiteral("no scenario");
        return std::nullopt;
    }
    const ScenarioInfo* info = FindScenario(positional.first());
    if (info == nullptr) {
        *error = QStringLiteral("unknown scenario %1").arg(positional.first());
        return std::nullopt;
    }
    options.scenario = info->scenario;
    qsizetype next = 1;
    if (info->needs_path) {
        if (positional.size() <= next) {
            *error = QStringLiteral("%1 needs a path").arg(positional.first());
            return std::nullopt;
        }
        options.path = positional.at(next++);
    }
    if (info->takes_count && positional.size() > next) {
        const std::optional<int> count = ToNumber(positional.at(next), 0);
        if (!count) {
            *error = QStringLiteral("the count is a whole number, not %1").arg(positional.at(next));
            return std::nullopt;
        }
        options.count = *count;
        ++next;
        if (info->scenario == Scenario::Soak && options.count > 0 && options.count < 3) {
            // No growth to tell from fewer: the first is a warm-up.
            *error = QStringLiteral("soak takes 3 rounds or more, not %1").arg(options.count);
            return std::nullopt;
        }
    }
    if (positional.size() > next) {
        *error = QStringLiteral("too many arguments: %1").arg(positional.at(next));
        return std::nullopt;
    }
    return options;
}

QList<StepSummary> Summarize(const QList<Sample>& samples)
{
    QList<StepSummary> steps;
    qsizetype begin = 0;
    while (begin < samples.size()) {
        qsizetype end = begin + 1;
        while (end < samples.size() && samples.at(end).step == samples.at(begin).step) {
            ++end;
        }
        StepSummary summary;
        summary.step = samples.at(begin).step;
        QList<double> program;
        for (qsizetype i = begin; i < end; ++i) {
            const Sample& sample = samples.at(i);
            const qint64 next =
                i + 1 < samples.size() ? samples.at(i + 1).ms : sample.ms + kSampleMs;
            const double span = double(next - sample.ms) / 1000.0;
            const double value = sample.Program();
            summary.seconds += span;
            if (value > kUsualBudgetMb) {
                summary.over_usual_seconds += span;
            }
            if (value > kPeakBudgetMb) {
                summary.over_peak_seconds += span;
            }
            summary.peak_commit = std::max(summary.peak_commit, sample.commit);
            program << value;
        }
        std::sort(program.begin(), program.end());
        const qsizetype count = program.size();
        summary.median = program.at(count / 2);
        summary.p90 = program.at(std::min(count - 1, qsizetype(double(count) * 0.9)));
        summary.peak = program.last();
        summary.last = samples.at(end - 1);
        steps << summary;
        begin = end;
    }
    return steps;
}

StepSummary SummarizeRun(const QList<Sample>& samples)
{
    QList<Sample> all = samples;
    for (Sample& sample : all) {
        sample.step = kRunStep;
    }
    const QList<StepSummary> run = Summarize(all);
    if (run.isEmpty()) {
        StepSummary empty;
        empty.step = kRunStep;
        return empty;
    }
    return run.first();
}

bool WithinBudget(const StepSummary& run)
{
    return run.median <= kUsualBudgetMb && run.peak <= kPeakBudgetMb;
}

QStringList FormatSummary(const QList<StepSummary>& steps, const StepSummary& run)
{
    QStringList lines;
    lines << QStringLiteral("Summary (MiB; the program is the commit apart from the caches):");
    lines << QStringLiteral(
                 "%1 seconds median   p90  peak  >%2 s  >%3 s  commit | caches at the "
                 "end: page thumbs archive")
                 .arg(QStringLiteral("step"), -20)
                 .arg(kUsualBudgetMb)
                 .arg(kPeakBudgetMb);
    QList<StepSummary> rows = steps;
    rows << run;
    for (const StepSummary& step : rows) {
        lines << QStringLiteral("%1 %2 %3 %4 %5 %6 %7 %8 | %9 %10 %11")
                     .arg(step.step, -20)
                     .arg(Seconds(step.seconds, 7))
                     .arg(Mib(step.median, 6))
                     .arg(Mib(step.p90, 5))
                     .arg(Mib(step.peak, 5))
                     .arg(Seconds(step.over_usual_seconds, 6))
                     .arg(Seconds(step.over_peak_seconds, 6))
                     .arg(Mib(step.peak_commit, 7))
                     .arg(Mib(step.last.page, 4))
                     .arg(Mib(step.last.thumbnails, 6))
                     .arg(Mib(step.last.archive, 7));
    }
    QStringList over;
    if (run.median > kUsualBudgetMb) {
        over << QStringLiteral("the median %1 is over %2")
                    .arg(Mib(run.median, 0))
                    .arg(kUsualBudgetMb);
    }
    if (run.peak > kPeakBudgetMb) {
        over << QStringLiteral("the peak %1 is over %2").arg(Mib(run.peak, 0)).arg(kPeakBudgetMb);
    }
    const QString budget =
        QStringLiteral("Budget (the whole run's median within %1, its peak within %2 MiB): ")
            .arg(kUsualBudgetMb)
            .arg(kPeakBudgetMb);
    lines << (over.isEmpty()
                  ? budget + QStringLiteral("within the budget")
                  : budget + QStringLiteral("over the budget: ") + over.join(QStringLiteral("; ")));
    return lines;
}

std::optional<Growth> GrowthOf(const QList<double>& round_ends)
{
    if (round_ends.size() < 3) {
        return std::nullopt;
    }
    const QList<double> counted = round_ends.mid(1);
    QList<double> slopes;
    for (qsizetype i = 0; i < counted.size(); ++i) {
        for (qsizetype j = i + 1; j < counted.size(); ++j) {
            slopes << (counted.at(j) - counted.at(i)) / double(j - i);
        }
    }
    std::sort(slopes.begin(), slopes.end());
    const qsizetype middle = slopes.size() / 2;
    Growth growth;
    growth.rounds = int(counted.size());
    growth.from = counted.first();
    growth.to = counted.last();
    growth.per_round = slopes.size() % 2 == 1 ? slopes.at(middle)
                                              : (slopes.at(middle - 1) + slopes.at(middle)) / 2;
    return growth;
}

bool KeepsGrowing(const Growth& growth)
{
    return growth.per_round > kGrowthPerRoundMb;
}

QStringList FormatGrowth(const QList<double>& round_ends)
{
    QStringList ends;
    for (const double end : round_ends) {
        ends << Mib(end, 0);
    }
    QStringList lines;
    lines << QStringLiteral("Rounds (the program at rest at the end of each, MiB): %1")
                 .arg(ends.join(QLatin1Char(' ')));
    const std::optional<Growth> growth = GrowthOf(round_ends);
    if (!growth) {
        lines << QStringLiteral("Growth: needs 3 rounds or more (the first is a warm-up)");
        return lines;
    }
    lines << QStringLiteral(
                 "Growth after the first round (a warm-up): %1 to %2 MiB over %3 rounds, "
                 "%4%5 MiB a round")
                 .arg(Mib(growth->from, 0), Mib(growth->to, 0))
                 .arg(growth->rounds)
                 .arg(growth->per_round >= 0 ? QStringLiteral("+") : QString())
                 .arg(growth->per_round, 0, 'f', 2);
    lines << QStringLiteral("Growth (at most %1 MiB a round): %2")
                 .arg(kGrowthPerRoundMb)
                 .arg(KeepsGrowing(*growth) ? QStringLiteral("keeps growing")
                                            : QStringLiteral("not growing"));
    return lines;
}

QString TimelineHeader()
{
    return QStringLiteral("ms,step,commit,working_set,page,thumbnails,archive,program");
}

QString TimelineLine(const Sample& sample)
{
    const auto number = [](double value) {
        return QString::number(value, 'f', 1);
    };
    return QStringLiteral("%1,%2,%3,%4,%5,%6,%7,%8")
        .arg(sample.ms)
        .arg(sample.step, number(sample.commit), number(sample.working_set), number(sample.page),
             number(sample.thumbnails), number(sample.archive), number(sample.Program()));
}

std::optional<ProcStatus> ParseProcStatus(const QByteArray& text)
{
    std::optional<double> resident;
    std::optional<double> anonymous;
    double swap = 0;
    for (const QByteArray& line : text.split('\n')) {
        const qsizetype colon = line.indexOf(':');
        if (colon < 0) {
            continue;
        }
        const QByteArray key = line.left(colon);
        bool ok = false;
        const double kib = line.mid(colon + 1).simplified().split(' ').value(0).toDouble(&ok);
        if (!ok) {
            continue;
        }
        if (key == "VmRSS") {
            resident = kib / 1024.0;
        } else if (key == "RssAnon") {
            anonymous = kib / 1024.0;
        } else if (key == "VmSwap") {
            swap = kib / 1024.0;
        }
    }
    if (!resident || !anonymous) {
        return std::nullopt;
    }
    return ProcStatus{*anonymous + swap, *resident};
}

}  // namespace tsuzuku::memory_check
