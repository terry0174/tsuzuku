#include "Runner.h"

#include <QAction>
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QListView>
#include <QPointer>
#include <QScrollBar>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>

#include "ProcessMemory.h"
#include "archive/ArchiveDataCache.h"
#include "core/AppPaths.h"
#include "core/Application.h"
#include "core/DisplayMode.h"
#include "core/KeyAction.h"
#include "core/Settings.h"
#include "core/ViewMode.h"
#include "diagnostics/CrashHandler.h"
#include "image/ImageCache.h"
#include "image/ThumbnailService.h"
#include "ui/Appearance.h"
#include "ui/MainWindow.h"
#include "ui/PreviewPanel.h"
#include "ui/ReadingPanel.h"
#include "utils/TaskScheduler.h"

namespace tsuzuku::memory_check {

namespace {

using Write = std::function<void(const QString&)>;

constexpr int kTimeoutMs = 300'000;  // for anything to load or list
constexpr double kBytesPerMib = 1024.0 * 1024.0;

// Runs the event loop for ms milliseconds.
void Wait(int ms)
{
    QEventLoop loop;
    QTimer::singleShot(ms, &loop, &QEventLoop::quit);
    loop.exec();
}

// Runs the event loop until done, at most timeout_ms; whether done.
bool WaitFor(const std::function<bool()>& done, int timeout_ms = kTimeoutMs)
{
    QElapsedTimer clock;
    clock.start();
    while (!done()) {
        if (clock.elapsed() > timeout_ms) {
            return false;
        }
        Wait(10);
    }
    return true;
}

QString Mib(double value)
{
    return QString::number(value, 'f', 0);
}

// Samples the memory every kSampleMs on the event loop, and the commit's
// peak every 2 ms on a thread of its own (what decoding takes can come and go
// between two samples). Writes the timeline as it goes, so that it is there
// even when the program crashes.
class Meter {
public:
    Meter(MainWindow& window, const QString& timeline, Write write)
        : window_(window), preview_(window.findChild<PreviewPanel*>()), write_(std::move(write))
    {
        if (!timeline.isEmpty()) {
            timeline_.setFileName(timeline);
            if (timeline_.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                timeline_.write((TimelineHeader() + QLatin1Char('\n')).toUtf8());
            } else {
                write_(QStringLiteral("cannot write the timeline %1: %2")
                           .arg(QDir::toNativeSeparators(timeline), timeline_.errorString()));
            }
        }
        clock_.start();
        sampler_ = std::thread([this] {
            while (!stop_) {
                if (const std::optional<ProcessMemory> memory = ReadOwnMemory()) {
                    double peak = peak_commit_.load();
                    while (memory->commit > peak &&
                           !peak_commit_.compare_exchange_weak(peak, memory->commit)) {
                    }
                }
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        });
        QObject::connect(&timer_, &QTimer::timeout, [this] { TakeSample(); });
        timer_.start(kSampleMs);
    }

    ~Meter()
    {
        stop_ = true;
        sampler_.join();
    }

    Meter(const Meter&) = delete;
    Meter& operator=(const Meter&) = delete;

    // The step the samples from now on are in.
    void Step(const QString& step) { step_ = step; }

    // A checkpoint: now, and the peaks so far (MiB).
    void Report(const QString& checkpoint)
    {
        TakeSample();
        if (samples_.isEmpty()) {
            write_(QStringLiteral("%1 the memory cannot be read here").arg(checkpoint, -20));
            return;
        }
        const Sample& now = samples_.last();
        double peak_program = 0;
        for (const Sample& sample : samples_) {
            peak_program = std::max(peak_program, sample.Program());
        }
        write_(QStringLiteral("%1 program %2 (peak %3) | commit %4 (peak %5) | working set %6 | "
                              "caches: page %7, thumbnails %8, archive %9")
                   .arg(checkpoint, -20)
                   .arg(Mib(now.Program()), 5)
                   .arg(Mib(peak_program), 5)
                   .arg(Mib(now.commit), 5)
                   .arg(Mib(std::max(peak_commit_.load(), now.commit)), 5)
                   .arg(Mib(now.working_set), 5)
                   .arg(Mib(now.page))
                   .arg(Mib(now.thumbnails))
                   .arg(Mib(now.archive)));
    }

    const QList<Sample>& GetSamples() const { return samples_; }

private:
    void TakeSample()
    {
        const std::optional<ProcessMemory> memory = ReadOwnMemory();
        if (!memory) {
            return;
        }
        Sample sample;
        sample.ms = clock_.elapsed();
        sample.step = step_;
        sample.commit = memory->commit;
        sample.working_set = memory->working_set;
        if (preview_ != nullptr) {
            // The reading mode's too, and the pages being freed on another
            // thread, cache memory until they are (M19.5).
            const ImageCache& cache = preview_->GetCache();
            sample.page = double(cache.GetBytes() + cache.GetFreeingBytes()) / kBytesPerMib;
        }
        sample.thumbnails = double(window_.GetThumbnailService().GetCacheBytes()) / kBytesPerMib;
        sample.archive = double(ArchiveDataCache::Instance().GetBytes()) / kBytesPerMib;
        samples_ << sample;
        if (timeline_.isOpen()) {
            timeline_.write((TimelineLine(sample) + QLatin1Char('\n')).toUtf8());
            timeline_.flush();
        }
    }

    MainWindow& window_;
    QPointer<PreviewPanel> preview_;
    Write write_;
    QFile timeline_;
    QElapsedTimer clock_;
    QTimer timer_;
    std::thread sampler_;
    std::atomic<bool> stop_{false};
    std::atomic<double> peak_commit_{0};
    QString step_ = QStringLiteral("start");
    QList<Sample> samples_;
};

// What a scenario works with; failure says why it stopped.
struct Context {
    MainWindow& window;
    Settings& settings;
    Meter& meter;
    PreviewPanel* preview;
    QString path;
    int count = 0;
    QString failure;
    QList<double> round_ends;  // the soak scenario's: the program at rest, MiB

    bool Fail(const QString& why)
    {
        failure = why;
        return false;
    }
};

// The window's action for a key action, found by its name, as the user's
// key or menu would trigger it.
bool Trigger(Context& context, KeyAction action)
{
    const QString name = QStringLiteral("action_%1_%2")
                             .arg(KeyContextName(KeyContext::Global), KeyActionName(action));
    QAction* qaction = context.window.findChild<QAction*>(name);
    if (qaction == nullptr) {
        return context.Fail(QStringLiteral("no action %1").arg(name));
    }
    qaction->trigger();
    return true;
}

// The preview shows its page: listed, and not loading.
bool WaitShown(Context& context)
{
    PreviewPanel* preview = context.preview;
    if (!WaitFor([preview] { return preview->GetPageCount() > 0 && !preview->IsLoading(); })) {
        return context.Fail(QStringLiteral("the preview did not show its page"));
    }
    return true;
}

bool Open(Context& context, const QString& path)
{
    if (!QFileInfo::exists(path)) {
        return context.Fail(
            QStringLiteral("%1 does not exist").arg(QDir::toNativeSeparators(path)));
    }
    context.window.OpenPaths({path});
    return true;
}

// Turns pages as one reads: each one looked at for look_ms, the preloading
// going on meanwhile.
bool TurnPages(Context& context, int pages, int look_ms = 300)
{
    PreviewPanel* preview = context.preview;
    for (int i = 0; i < pages && preview->GetPageIndex() + 1 < preview->GetPageCount(); ++i) {
        preview->NextPage();
        if (!WaitShown(context)) {
            return false;
        }
        Wait(look_ms);
    }
    return true;
}

QListView* ThumbnailList(Context& context)
{
    return context.window.findChild<QListView*>(QStringLiteral("thumbnailList"));
}

// The thumbnail view lists its items and has made the thumbnails asked for.
bool WaitThumbnails(Context& context)
{
    QListView* list = ThumbnailList(context);
    if (list == nullptr ||
        !WaitFor([list] { return list->model() != nullptr && list->model()->rowCount() > 0; })) {
        return context.Fail(QStringLiteral("nothing was listed"));
    }
    const ThumbnailService& service = context.window.GetThumbnailService();
    Wait(100);  // the requests go out on the next pass
    if (!WaitFor([&service] { return service.GetJobCount() == 0; })) {
        return context.Fail(QStringLiteral("the thumbnails were not made"));
    }
    return true;
}

bool WaitReading(Context& context)
{
    MainWindow& window = context.window;
    if (!WaitFor([&window] {
            const auto* panel = window.findChild<ReadingPanel*>();
            return panel != nullptr && panel->isVisible();
        })) {
        return context.Fail(QStringLiteral("the reading mode did not show"));
    }
    return true;
}

bool ReadPages(Context& context, int from, int pages)
{
    auto* panel = context.window.findChild<ReadingPanel*>();
    for (int page = from; page < from + pages; ++page) {
        panel->GoToPage(page);
        Wait(250);
    }
    return true;
}

bool RunIdle(Context& context)
{
    context.meter.Step(QStringLiteral("idle"));
    Wait(3000);
    context.meter.Report(QStringLiteral("idle"));
    return true;
}

bool RunThumbnails(Context& context)
{
    Meter& meter = context.meter;
    meter.Step(QStringLiteral("first screen"));
    if (!Open(context, context.path) || !WaitThumbnails(context)) {
        return false;
    }
    meter.Report(QStringLiteral("first screen"));
    meter.Step(QStringLiteral("scrolling"));
    QScrollBar* bar = ThumbnailList(context)->verticalScrollBar();
    while (bar->value() < bar->maximum()) {
        bar->setValue(std::min(bar->value() + bar->pageStep(), bar->maximum()));
        Wait(60);
        if (!WaitThumbnails(context)) {
            return false;
        }
    }
    Wait(500);
    meter.Report(QStringLiteral("scrolled to the end"));
    meter.Step(QStringLiteral("later"));
    Wait(context.count * 1000);
    meter.Report(QStringLiteral("later"));
    return true;
}

bool RunPreview(Context& context)
{
    Meter& meter = context.meter;
    meter.Step(QStringLiteral("first page"));
    if (!Open(context, context.path) || !WaitShown(context)) {
        return false;
    }
    Wait(1000);
    meter.Report(QStringLiteral("first page"));
    meter.Step(QStringLiteral("turning pages"));
    if (!TurnPages(context, context.count)) {
        return false;
    }
    Wait(2000);
    meter.Report(QStringLiteral("pages turned"));
    return true;
}

bool RunJump(Context& context)
{
    Meter& meter = context.meter;
    meter.Step(QStringLiteral("first pages"));
    if (!Open(context, context.path) || !WaitShown(context) || !TurnPages(context, 5)) {
        return false;
    }
    Wait(1000);
    meter.Report(QStringLiteral("page 6"));
    meter.Step(QStringLiteral("last page"));
    context.preview->LastPage();
    if (!WaitShown(context)) {
        return false;
    }
    Wait(1500);
    meter.Report(QStringLiteral("last page"));
    meter.Step(QStringLiteral("first page again"));
    context.preview->FirstPage();
    if (!WaitShown(context)) {
        return false;
    }
    Wait(1500);
    meter.Report(QStringLiteral("first page again"));
    return true;
}

bool RunDouble(Context& context)
{
    Meter& meter = context.meter;
    meter.Step(QStringLiteral("double page"));
    if (!Open(context, context.path) || !WaitShown(context)) {
        return false;
    }
    context.preview->SetDoublePage(true);
    if (!WaitShown(context)) {
        return false;
    }
    Wait(1000);
    meter.Report(QStringLiteral("double page"));
    meter.Step(QStringLiteral("turning pages"));
    if (!TurnPages(context, context.count)) {
        return false;
    }
    Wait(2000);
    meter.Report(QStringLiteral("pages turned"));
    return true;
}

bool RunReading(Context& context)
{
    Meter& meter = context.meter;
    meter.Step(QStringLiteral("first page"));
    if (!Open(context, context.path) || !WaitReading(context)) {
        return false;
    }
    Wait(1500);
    meter.Report(QStringLiteral("first page"));
    meter.Step(QStringLiteral("reading"));
    ReadPages(context, 1, context.count);
    Wait(2000);
    meter.Report(QStringLiteral("pages read"));
    return true;
}

bool RunOriginal(Context& context)
{
    Meter& meter = context.meter;
    meter.Step(QStringLiteral("fitted"));
    if (!Open(context, context.path) || !WaitShown(context)) {
        return false;
    }
    Wait(1500);
    meter.Report(QStringLiteral("fitted"));
    meter.Step(QStringLiteral("at 100 %"));
    context.preview->SetDisplayMode(DisplayMode::OriginalSize);
    if (!WaitShown(context)) {
        return false;
    }
    Wait(2000);
    meter.Report(QStringLiteral("at 100 %"));
    return true;
}

bool RunAnimation(Context& context)
{
    context.meter.Step(QStringLiteral("playing"));
    if (!Open(context, context.path) || !WaitShown(context)) {
        return false;
    }
    Wait(context.count);
    context.meter.Report(QStringLiteral("playing"));
    return true;
}

bool RunBrowse(Context& context)
{
    Meter& meter = context.meter;
    meter.Step(QStringLiteral("browsing"));
    if (!Open(context, context.path) || !WaitShown(context)) {
        return false;
    }
    PreviewPanel* preview = context.preview;
    for (int i = 0; i < context.count && preview->GetPageIndex() + 1 < preview->GetPageCount();
         ++i) {
        preview->NextPage();
        if (!WaitShown(context)) {
            return false;
        }
        Wait(50);
        if (i % 50 == 49) {
            meter.Report(QStringLiteral("page %1").arg(preview->GetPageIndex() + 1));
        }
    }
    Wait(1500);
    meter.Report(QStringLiteral("pages turned"));
    return true;
}

// A typical session over the test folders (scripts/make-test-folders.ps1).
bool RunSession(Context& context)
{
    Meter& meter = context.meter;
    const QDir root(context.path);
    meter.Step(QStringLiteral("thumbnails"));
    if (!Open(context, root.filePath(QStringLiteral("history"))) || !WaitThumbnails(context)) {
        return false;
    }
    Wait(2000);
    meter.Report(QStringLiteral("thumbnails"));

    // A folder of pages, turned as one reads.
    context.settings.SetOpenFolderMode(ViewMode::Preview);
    meter.Step(QStringLiteral("preview"));
    if (!Open(context, root.filePath(QStringLiteral("1000-images"))) || !WaitShown(context) ||
        !TurnPages(context, 40)) {
        return false;
    }
    Wait(1500);
    meter.Report(QStringLiteral("preview"));

    meter.Step(QStringLiteral("reading"));
    if (!Trigger(context, KeyAction::ToggleReadingMode) || !WaitReading(context)) {
        return false;
    }
    Wait(1000);
    ReadPages(context, context.preview->GetPageIndex() + 1, 40);
    Wait(1500);
    meter.Report(QStringLiteral("reading"));

    meter.Step(QStringLiteral("back to thumbnails"));
    if (!Trigger(context, KeyAction::ToggleThumbnailMode)) {
        return false;
    }
    Wait(300);
    const ThumbnailService& service = context.window.GetThumbnailService();
    if (!WaitFor([&service] { return service.GetJobCount() == 0; })) {
        return context.Fail(QStringLiteral("the thumbnails were not made"));
    }
    Wait(2000);
    meter.Report(QStringLiteral("back to thumbnails"));

    meter.Step(QStringLiteral("zip"));
    if (!Open(context, root.filePath(QStringLiteral("archive-pages.zip"))) || !WaitShown(context) ||
        !TurnPages(context, 30)) {
        return false;
    }
    Wait(1500);
    meter.Report(QStringLiteral("zip"));

    // Made only when 7-Zip is installed.
    const QString seven = root.filePath(QStringLiteral("archive-pages.7z"));
    if (QFileInfo::exists(seven)) {
        meter.Step(QStringLiteral("solid 7z"));
        if (!Open(context, seven) || !WaitShown(context) || !TurnPages(context, 30)) {
            return false;
        }
        Wait(1500);
        meter.Report(QStringLiteral("solid 7z"));
    }

    meter.Step(QStringLiteral("animation"));
    if (!Open(context, root.filePath(QStringLiteral("animation/10 large.webp"))) ||
        !WaitShown(context)) {
        return false;
    }
    Wait(8000);
    meter.Report(QStringLiteral("animation"));

    meter.Step(QStringLiteral("idle"));
    Wait(15000);
    meter.Report(QStringLiteral("idle after"));
    return true;
}

// The session's steps, shorter, count times, from the thumbnails of the
// history folder back to them: what the program uses at rest at the end of
// each round should not keep growing.
bool RunSoak(Context& context)
{
    Meter& meter = context.meter;
    Settings& settings = context.settings;
    const QDir root(context.path);
    const QString history = root.filePath(QStringLiteral("history"));
    // Made only when 7-Zip is installed.
    const QString seven = root.filePath(QStringLiteral("archive-pages.7z"));
    const ThumbnailService& service = context.window.GetThumbnailService();
    meter.Step(QStringLiteral("start"));
    if (!Open(context, history) || !WaitThumbnails(context)) {
        return false;
    }
    for (int round = 1; round <= context.count; ++round) {
        const QString name = QStringLiteral("round %1").arg(round);
        meter.Step(name);
        settings.SetOpenFolderMode(ViewMode::Preview);
        if (!Open(context, root.filePath(QStringLiteral("1000-images"))) || !WaitShown(context) ||
            !TurnPages(context, 10)) {
            return false;
        }
        if (!Trigger(context, KeyAction::ToggleReadingMode) || !WaitReading(context)) {
            return false;
        }
        ReadPages(context, context.preview->GetPageIndex() + 1, 10);
        if (!Trigger(context, KeyAction::ToggleThumbnailMode)) {
            return false;
        }
        Wait(300);
        if (!WaitFor([&service] { return service.GetJobCount() == 0; })) {
            return context.Fail(QStringLiteral("the thumbnails were not made"));
        }
        if (!Open(context, root.filePath(QStringLiteral("archive-pages.zip"))) ||
            !WaitShown(context) || !TurnPages(context, 10)) {
            return false;
        }
        if (QFileInfo::exists(seven) &&
            (!Open(context, seven) || !WaitShown(context) || !TurnPages(context, 10))) {
            return false;
        }
        if (!Open(context, root.filePath(QStringLiteral("animation/10 large.webp"))) ||
            !WaitShown(context)) {
            return false;
        }
        Wait(2000);
        settings.SetOpenFolderMode(ViewMode::Thumbnail);
        if (!Open(context, history) || !WaitThumbnails(context)) {
            return false;
        }
        Wait(3000);  // at rest
        meter.Report(name);
        if (!meter.GetSamples().isEmpty()) {
            context.round_ends << meter.GetSamples().last().Program();
        }
    }
    return true;
}

bool RunScenario(Scenario scenario, Context& context)
{
    switch (scenario) {
        case Scenario::Idle:
            return RunIdle(context);
        case Scenario::Thumbnails:
            return RunThumbnails(context);
        case Scenario::Preview:
            return RunPreview(context);
        case Scenario::Jump:
            return RunJump(context);
        case Scenario::Double:
            return RunDouble(context);
        case Scenario::Reading:
            return RunReading(context);
        case Scenario::Original:
            return RunOriginal(context);
        case Scenario::Animation:
            return RunAnimation(context);
        case Scenario::Browse:
            return RunBrowse(context);
        case Scenario::Session:
            return RunSession(context);
        case Scenario::Soak:
            return RunSoak(context);
    }
    return context.Fail(QStringLiteral("unknown scenario"));
}

}  // namespace

int Run(const Options& options, const Write& write)
{
    if (!ReadOwnMemory()) {
        write(QStringLiteral("The memory of a process cannot be read on this system."));
        return 3;
    }

    // Portable data in a temporary folder: the default settings, and nothing
    // of the user's read or written.
    QTemporaryDir data;
    if (!data.isValid()) {
        write(QStringLiteral("cannot create a temporary folder: %1").arg(data.errorString()));
        return 3;
    }
    data.setAutoRemove(!options.keep);
    {
        QFile marker(data.filePath(QStringLiteral("portable.ini")));
        if (!marker.open(QIODevice::WriteOnly)) {
            write(QStringLiteral("cannot write %1").arg(marker.fileName()));
            return 3;
        }
    }
    Application application(QStringList{QCoreApplication::applicationFilePath()}, data.path());
    application.Start();
    const AppPaths& paths = application.GetPaths();
    Settings& settings = application.GetSettings();
    {
        QString error;
        if (!CrashHandler::Install(paths.GetLogDir(), application.GetLogFile(),
                                   CrashHandler::kDumpsKept, &error) &&
            options.keep) {
            write(QStringLiteral("no crash dumps: %1").arg(error));
        }
    }
    ApplyTheme(settings.GetTheme());
    ApplyFontSize(settings.GetFontSize());
    ApplyFontFallbacks();

    // Folders open in the mode of the scenario; images in the preview mode,
    // or the reading mode for its scenario.
    const Scenario scenario = options.scenario;
    const bool thumbnails = scenario == Scenario::Idle || scenario == Scenario::Thumbnails ||
                            scenario == Scenario::Session || scenario == Scenario::Soak;
    const ViewMode mode = thumbnails                      ? ViewMode::Thumbnail
                          : scenario == Scenario::Reading ? ViewMode::Reading
                                                          : ViewMode::Preview;
    settings.SetOpenFolderMode(mode);
    settings.SetOpenImageMode(mode == ViewMode::Thumbnail ? ViewMode::Preview : mode);
    if (options.threads >= 0) {
        settings.SetThreadCount(options.threads);
    }
    if (options.page_mb > 0) {
        settings.SetPageMemoryLimitMb(options.page_mb);
    }
    if (options.thumbnail_mb > 0) {
        settings.SetThumbnailMemoryLimitMb(options.thumbnail_mb);
    }
    if (options.decode_mb > 0) {
        settings.SetDecodeMemoryLimitMb(options.decode_mb);
    }
    const int count = options.count > 0 ? options.count : DefaultCount(scenario);

    QString head = ScenarioName(scenario);
    if (!options.path.isEmpty()) {
        head += QLatin1Char(' ') + QDir::toNativeSeparators(options.path);
    }
    if (DefaultCount(scenario) > 0) {
        head += QStringLiteral(" %1").arg(count);
    }
    write(QStringLiteral("tsuzuku-memory-check: %1").arg(head));
    write(QStringLiteral("page cache %1 MiB, thumbnail cache %2 MiB, decoding %3 MiB on %4 "
                         "threads, window %5x%6%7")
              .arg(settings.GetPageMemoryLimitMb())
              .arg(settings.GetThumbnailMemoryLimitMb())
              .arg(settings.GetDecodeMemoryLimitMb())
              .arg(settings.GetThreadCount() > 0 ? QString::number(settings.GetThreadCount())
                                                 : QStringLiteral("automatic"))
              .arg(options.window.width())
              .arg(options.window.height())
              .arg(options.limit_mb > 0
                       ? QStringLiteral(", the process may commit %1 MiB").arg(options.limit_mb)
                       : QString()));
    if (options.keep) {
        write(QStringLiteral("data folder (kept): %1").arg(QDir::toNativeSeparators(data.path())));
    }

    MainWindow window(settings, paths);
    window.setAttribute(Qt::WA_DontShowOnScreen);
    window.resize(options.window);
    window.show();
    Meter meter(window, options.timeline, write);
    Wait(1500);
    meter.Report(QStringLiteral("started"));

    Context context{window,       settings, meter,     window.findChild<PreviewPanel*>(),
                    options.path, count,    QString(), {}};
    const bool done = context.preview != nullptr && RunScenario(scenario, context);
    if (!done) {
        write(QStringLiteral("The scenario stopped: %1")
                  .arg(context.failure.isEmpty() ? QStringLiteral("no preview") : context.failure));
    }

    const StepSummary run = SummarizeRun(meter.GetSamples());
    write(QString());
    for (const QString& line : FormatSummary(Summarize(meter.GetSamples()), run)) {
        write(line);
    }
    // What the decoding tasks were estimated to need, against what was
    // measured: for the estimates' factors (docs/milestones/M18.5-memory.md).
    write(QStringLiteral("Decoding: at most %1 MiB estimated at once (the budget %2 MiB)")
              .arg(QString::number(
                  double(window.GetScheduler().GetPeakMemoryInUse()) / kBytesPerMib, 'f', 0))
              .arg(settings.GetDecodeMemoryLimitMb()));
    bool growing = false;
    if (scenario == Scenario::Soak) {
        write(QString());
        for (const QString& line : FormatGrowth(context.round_ends)) {
            write(line);
        }
        const std::optional<Growth> growth = GrowthOf(context.round_ends);
        growing = growth && KeepsGrowing(*growth);
    }
    if (!done) {
        return 3;
    }
    return WithinBudget(run) && !growing ? 0 : 1;
}

}  // namespace tsuzuku::memory_check
