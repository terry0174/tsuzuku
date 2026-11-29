#pragma once

#include <QByteArray>
#include <QList>
#include <QSize>
#include <QString>
#include <QStringList>

#include <optional>

namespace tsuzuku::memory_check {

// The memory check tool (docs/milestones/M18.5-memory.md, 量測工具): runs a
// scenario with the program's own window, drawn off screen, and measures the
// memory the program uses apart from the caches the settings limit, against
// the owner's budget (core requirement 5). This part has no window: the
// options, the summary of the samples and the report.

// The owner's budget for the program apart from the configurable caches, in
// MiB: usually (the median of a step) and at most (its peak).
inline constexpr double kUsualBudgetMb = 128;
inline constexpr double kPeakBudgetMb = 256;

// How often the memory is sampled, in milliseconds.
inline constexpr int kSampleMs = 20;

enum class Scenario {
    Idle,        // the window without a location
    Thumbnails,  // the thumbnail mode on a folder, scrolled to its end
    Preview,     // the preview mode, turning pages
    Jump,        // the preview mode: a few pages, the last, the first again
    Double,      // the preview mode with the double page, turning pages
    Reading,     // the reading mode, going down the pages
    Original,    // the preview mode on an image, fitted, then at 100 %
    Animation,   // the preview mode, an animation playing
    Browse,      // the preview mode, many pages one after another
    Session,     // a typical session over the test folders
    Soak,        // the session's steps, shorter, again and again
};

struct Options {
    Scenario scenario = Scenario::Idle;
    QString path;  // what the scenario opens; for Session, the test folder
    // Pages to turn (Preview, Double, Reading, Browse), seconds to wait at
    // the end (Thumbnails), milliseconds to play (Animation) or rounds
    // (Soak); 0: the scenario's default.
    int count = 0;
    QString timeline;      // every sample as a CSV line; empty for none
    int limit_mb = 0;      // the most the process may commit (Windows); 0: no limit
    int page_mb = 0;       // the page cache's limit; 0: the settings' default
    int thumbnail_mb = 0;  // the thumbnail cache's limit; 0: the default
    int decode_mb = 0;     // the decoding memory budget; 0: the default
    int threads = -1;      // decoding threads; 0: automatic; -1: the default
    QSize window{1920, 1040};
    bool keep = false;  // keep the data folder (settings, log, crash dumps)
    bool help = false;
};

// The usage text, for --help and wrong arguments.
QString Usage();

// The options from the arguments, without the program name; nothing, with
// the reason in error, when they are wrong.
std::optional<Options> ParseArguments(const QStringList& arguments, QString* error);

// The scenario's name on the command line, e.g. "thumbs".
QString ScenarioName(Scenario scenario);

// The count a scenario takes when none is given (Options::count 0); 0 for
// one that takes none.
int DefaultCount(Scenario scenario);

// One measurement, in MiB.
struct Sample {
    qint64 ms = 0;           // since the scenario started
    QString step;            // the part of the scenario it is in
    double commit = 0;       // what the process committed (its private memory)
    double working_set = 0;  // what of it is in RAM
    double page = 0;         // the caches the settings limit
    double thumbnails = 0;
    double archive = 0;  // the solid archives'

    double Caches() const { return page + thumbnails + archive; }
    // What the budget is about: the commit apart from the caches.
    double Program() const { return commit - Caches(); }
};

// A step of the scenario, from its samples (MiB, seconds).
struct StepSummary {
    QString step;
    double seconds = 0;
    double median = 0;  // the program's
    double p90 = 0;
    double peak = 0;
    double over_usual_seconds = 0;  // the program over kUsualBudgetMb
    double over_peak_seconds = 0;   // over kPeakBudgetMb
    double peak_commit = 0;
    Sample last;  // the caches at the end of the step
};

// The samples grouped into their steps, in order (a step that comes again
// later is another). Each sample stands for the time until the next one;
// the last for kSampleMs.
QList<StepSummary> Summarize(const QList<Sample>& samples);

// The step of SummarizeRun().
inline const QString kRunStep = QStringLiteral("whole run");

// All the samples as one step, kRunStep: what the program usually uses is
// the median of the whole run. A step's median is not: a short step (the
// first screen of thumbnails, a fraction of a second) is all burst.
StepSummary SummarizeRun(const QList<Sample>& samples);

// Whether the run's median is within kUsualBudgetMb and its peak within
// kPeakBudgetMb.
bool WithinBudget(const StepSummary& run);

// The report: a line per step and one for the whole run, then the verdict
// against the budget.
QStringList FormatSummary(const QList<StepSummary>& steps, const StepSummary& run);

// The soak scenario (Scenario::Soak): what the program uses at rest at the
// end of each round should not keep growing (docs/milestones/
// M19.5-quality.md). The first round is a warm-up, left out: what the
// program keeps once (fonts, icons, Qt's caches) comes then.
inline constexpr double kGrowthPerRoundMb = 0.5;

struct Growth {
    int rounds = 0;   // those counted: after the first
    double from = 0;  // the program at the end of the second round, MiB
    double to = 0;    // at the end of the last
    // MiB a round: the median of the slopes between every two of them
    // (Theil-Sen), which one round that ends high or low does not tip.
    double per_round = 0;
};

// The growth from the program at the end of each round (MiB, in order);
// nothing with fewer than 3 rounds.
std::optional<Growth> GrowthOf(const QList<double>& round_ends);

// Whether it keeps growing: over kGrowthPerRoundMb a round.
bool KeepsGrowing(const Growth& growth);

// The report: the end of each round, the growth and the verdict.
QStringList FormatGrowth(const QList<double>& round_ends);

// The timeline's CSV: the header, and a sample's line.
QString TimelineHeader();
QString TimelineLine(const Sample& sample);

// What Linux's /proc/self/status says (MiB): the private memory in use
// (RssAnon and VmSwap: Linux commits nothing ahead) and the resident set
// (VmRSS). Nothing when the text lacks them.
struct ProcStatus {
    double private_mb = 0;
    double resident_mb = 0;
};
std::optional<ProcStatus> ParseProcStatus(const QByteArray& text);

}  // namespace tsuzuku::memory_check
