#include "Bench.h"

#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>

#include <algorithm>
#include <cmath>

namespace tsuzuku::viewer_bench {

namespace {

// Starting: finished when the screen has stayed the same for 1.5 s (a
// viewer may show its window a while before the page).
const WatchSettings kStart{1500, 30000, false};
const WatchSettings kStartThumbnails{1500, 60000, false};
// A page: finished once another page has stayed 0.5 s.
const WatchSettings kPage{500, 5000, true};
const WatchSettings kLastPage{500, 15000, true};
// The first page: nothing changes when it is there already.
const WatchSettings kFirstPage{500, 3000, false};
const WatchSettings kFullScreen{1000, 5000, false};

constexpr int kCloseMs = 10000;
constexpr int kSampleMs = 100;
// The keys stop after this many pages in a row that showed no other page.
constexpr int kFailuresInARow = 3;

qint64 RoundMs(double ms)
{
    return std::llround(ms);
}

QString Describe(const WatchResult& result)
{
    switch (result.outcome) {
        case WatchResult::Outcome::Done:
            return QStringLiteral("%1 ms").arg(result.done_ms);
        case WatchResult::Outcome::NoChange:
            return QStringLiteral("no change");
        case WatchResult::Outcome::TimedOut:
            break;
    }
    return QStringLiteral("still changing");
}

}  // namespace

Bench::Bench(Options options, QList<ViewerSetup> viewers, Log log)
    : options_(std::move(options)), viewers_(std::move(viewers)), log_(std::move(log))
{
}

QString Bench::PathOf(Data data) const
{
    return data == Data::Folder
               ? QDir(options_.data).filePath(QStringLiteral("1000-images/0001.jpg"))
               : QDir(options_.data).filePath(QStringLiteral("archive-pages.zip"));
}

QStringList Bench::ArgumentsFor(const ViewerSetup& setup, QStringList arguments) const
{
    if (options_.verbose_log && setup.viewer == Viewer::Tsuzuku) {
        arguments.prepend(QStringLiteral("--verbose"));
    }
    return arguments;
}

QString Bench::ThumbnailFolder() const
{
    return QDir(options_.data).filePath(QStringLiteral("1000-images"));
}

Bench::Outcome Bench::Run()
{
    StayAwake awake;
    const HMONITOR monitor = PrimaryMonitor();
    MovePointerAway(monitor);  // before watching the mouse
    QString error;
    if (!capture_.Open(monitor, &error)) {
        error_ = QStringLiteral("cannot watch the screen: %1").arg(error);
        return Outcome::Failed;
    }
    if (!guard_.Start(&error)) {
        error_ = error;
        return Outcome::Failed;
    }

    const Signature& screen = capture_.GetLast();
    QJsonObject viewers;
    for (const ViewerSetup& setup : viewers_) {
        viewers.insert(setup.name, QJsonObject{{QStringLiteral("version"), setup.version},
                                               {QStringLiteral("program"),
                                                QFileInfo(setup.program).fileName()}});
    }
    QJsonArray tests;
    for (const Test test : options_.tests) {
        tests.append(NameOf(test));
    }
    const int delay = RepeatDelayMs(KeyboardDelaySetting());
    const double interval = RepeatIntervalMs(KeyboardSpeedSetting());
    environment_ = {
        {QStringLiteral("time"), QDateTime::currentDateTime().toString(Qt::ISODate)},
        {QStringLiteral("screen"), QStringLiteral("%1x%2").arg(screen.width).arg(screen.height)},
        {QStringLiteral("refresh_hz"), capture_.GetRefreshRate()},
        {QStringLiteral("processor"), ProcessorName()},
        {QStringLiteral("memory_gb"), std::round(InstalledMemoryGb() * 10) / 10},
        {QStringLiteral("windows"), WindowsVersion()},
        {QStringLiteral("viewers"), viewers},
        {QStringLiteral("tests"), tests},
        {QStringLiteral("turns"), options_.turns},
        {QStringLiteral("repeat"), options_.repeat},
        {QStringLiteral("holds"), options_.holds},
        {QStringLiteral("hold_s"), options_.hold_s},
        {QStringLiteral("key_repeat"),
         QStringLiteral("after %1 ms, every %2 ms").arg(delay).arg(interval, 0, 'f', 1)},
    };

    const auto runs = [this](Test test) {
        return options_.tests.contains(test);
    };
    for (const Data data : {Data::Folder, Data::Zip}) {
        if (runs(Test::Open)) {
            for (const ViewerSetup& setup : viewers_) {
                if (!IsHalted()) {
                    RunStarts(setup, data, Test::Open);
                }
            }
        }
        if (runs(Test::Turn) || runs(Test::Hold) || runs(Test::Last)) {
            for (const ViewerSetup& setup : viewers_) {
                if (!IsHalted()) {
                    RunSession(setup, data);
                }
            }
        }
    }
    if (runs(Test::Thumbnails)) {
        for (const ViewerSetup& setup : viewers_) {
            if (!IsHalted() && HasThumbnailMode(setup.viewer)) {
                RunStarts(setup, Data::Folder, Test::Thumbnails);
            }
        }
    }
    guard_.Stop();
    if (stopped_) {
        return Outcome::Stopped;
    }
    return error_.isEmpty() ? Outcome::Done : Outcome::Failed;
}

bool Bench::Pump(qint64 until, const FrameHandler& on_frame, const std::function<bool()>& done)
{
    for (;;) {
        if (guard_.WasUsed()) {
            stopped_ = true;
            return false;
        }
        if (!error_.isEmpty()) {
            return false;
        }
        if (done && done()) {
            return true;
        }
        const qint64 now = Now();
        if (now >= until) {
            return true;
        }
        SampleMemory(now);
        // At most 10 ms at a time, so that done() is asked often enough.
        const int wait = static_cast<int>(std::clamp(TicksToMs(until - now), 0.0, 10.0));
        QString error;
        const std::optional<ScreenCapture::Frame> frame = capture_.Next(wait, &error);
        if (!error.isEmpty()) {
            error_ = QStringLiteral("watching the screen failed: %1").arg(error);
            return false;
        }
        if (frame && on_frame) {
            on_frame(*frame);
        }
    }
}

WatchResult Bench::Watch(qint64 t0, const Signature& before, const WatchSettings& settings,
                         const std::function<bool()>& ready, const std::function<bool()>& give_up)
{
    ScreenWatch watch(before, thresholds_, settings);
    qint64 now_ms = 0;
    bool is_ready = !ready;
    Pump(
        t0 + MsToTicks(settings.timeout_ms + 100),
        [&](const ScreenCapture::Frame& frame) {
            watch.Add(RoundMs(TicksToMs(frame.time - t0)), frame.signature);
        },
        [&] {
            now_ms = RoundMs(TicksToMs(Now() - t0));
            is_ready = !ready || ready();
            return watch.IsFinished(now_ms, is_ready) || (give_up && give_up());
        });
    return watch.Result(now_ms, is_ready);
}

bool Bench::SendKeys(HWND window, const Keys& keys, Signature* before, qint64* t0)
{
    if (!IsInFront(window) && !BringToFront(window)) {
        return false;
    }
    QString error;
    if (!capture_.CatchUp(&error)) {
        error_ = QStringLiteral("watching the screen failed: %1").arg(error);
        return false;
    }
    *before = capture_.GetLast();
    *t0 = Now();
    Press(keys);
    return true;
}

HWND Bench::Start(ViewerProcess& process, const ViewerSetup& setup, const QStringList& arguments,
                  const WatchSettings& settings, Measurement* measurement, WatchResult* result)
{
    QString error;
    if (!capture_.CatchUp(&error)) {
        error_ = QStringLiteral("watching the screen failed: %1").arg(error);
        return nullptr;
    }
    const Signature before = capture_.GetLast();
    const qint64 t0 = Now();
    if (!process.Start(setup.program, arguments, &error)) {
        measurement->notes << error;
        return nullptr;
    }
    // Started by this tool, which is not in front (the terminal is), a
    // window may open behind the one in front: brought to the front.
    HWND window = nullptr;
    qint64 next_front = 0;
    *result = Watch(
        t0, before, settings,
        [&] {
            window = process.FindMainWindow();
            if (window != nullptr && !IsInFront(window) && Now() >= next_front) {
                BringToFront(window);
                next_front = Now() + MsToTicks(500);
            }
            return window != nullptr && MonitorOf(window) == capture_.GetMonitor();
        },
        [&] { return !process.IsRunning(); });
    if (IsHalted()) {
        return nullptr;
    }
    if (!process.IsRunning()) {
        measurement->notes << QStringLiteral("it ended by itself on starting (another one open?)");
        return nullptr;
    }
    if (window == nullptr) {
        measurement->notes
            << QStringLiteral("no window within %1 s").arg(settings.timeout_ms / 1000);
        return nullptr;
    }
    if (MonitorOf(window) != capture_.GetMonitor()) {
        measurement->notes << QStringLiteral(
            "its window is on another screen: move it to the main screen and measure again");
        return nullptr;
    }
    if (result->outcome != WatchResult::Outcome::Done) {
        measurement->notes << QStringLiteral("not drawn within %1 s: %2")
                                  .arg(settings.timeout_ms / 1000)
                                  .arg(DescribeFailure(*result));
        return nullptr;
    }
    return window;
}

HWND Bench::MakeFullScreen(ViewerProcess& process, const ViewerSetup& setup, HWND window,
                           Measurement* measurement)
{
    if (CoversMonitor(window)) {
        return window;
    }
    Signature before;
    qint64 t0 = 0;
    if (!SendKeys(window, FullScreenKeys(setup.viewer), &before, &t0)) {
        if (!IsHalted()) {
            measurement->notes << QStringLiteral("its window could not be brought to the front");
        }
        return nullptr;
    }
    Watch(t0, before, kFullScreen, [&] { return CoversMonitor(process.FindMainWindow()); });
    window = process.FindMainWindow();
    if (!CoversMonitor(window)) {
        measurement->notes << QStringLiteral("it did not turn full screen: measured as it was");
    }
    return window;
}

std::optional<Signature> Bench::GoToFirstPage(ViewerProcess& process, Measurement* measurement)
{
    // At the first page already, as its title says: not pressed, for Home
    // there may go elsewhere (Honeyview, in a folder: to the last image).
    if (PageFromTitle(WindowTitle(process.FindMainWindow())) == 1) {
        QString error;
        if (!capture_.CatchUp(&error)) {
            error_ = QStringLiteral("watching the screen failed: %1").arg(error);
            return std::nullopt;
        }
        return capture_.GetLast();
    }
    Signature before;
    qint64 t0 = 0;
    if (!SendKeys(process.FindMainWindow(), FirstPageKeys(), &before, &t0)) {
        if (!IsHalted()) {
            measurement->notes << QStringLiteral("its window could not be brought to the front");
        }
        return std::nullopt;
    }
    const WatchResult result = Watch(t0, before, kFirstPage);
    if (IsHalted() || result.outcome == WatchResult::Outcome::TimedOut) {
        if (!IsHalted()) {
            measurement->notes << QStringLiteral("the first page (Home) kept changing");
        }
        return std::nullopt;
    }
    const std::optional<int> page = PageFromTitle(WindowTitle(process.FindMainWindow()));
    if (page && *page != 1) {
        measurement->notes << QStringLiteral("Home showed page %1, as its title says").arg(*page);
        return std::nullopt;
    }
    return capture_.GetLast();
}

void Bench::Close(ViewerProcess& process, Measurement* measurement)
{
    if (!process.Close(kCloseMs)) {
        measurement->notes
            << QStringLiteral("it did not close within %1 s: ended").arg(kCloseMs / 1000);
    }
    // The windows below drawn again before the next one.
    Pump(Now() + MsToTicks(1000), {});
}

void Bench::RunStarts(const ViewerSetup& setup, Data data, Test test)
{
    Measurement measurement;
    measurement.viewer = setup.viewer;
    measurement.name = setup.name;
    measurement.data = data;
    measurement.test = test;
    const bool thumbnails = test == Test::Thumbnails;
    QString error;
    if (thumbnails && !SetThumbnailStart(setup, true, &error)) {
        measurement.notes << error;
        measurements_ << measurement;
        return;
    }
    const QStringList arguments =
        ArgumentsFor(setup, thumbnails ? ThumbnailArguments(setup.viewer, ThumbnailFolder())
                                       : OpenArguments(setup.viewer, PathOf(data)));
    // The first run reads the files into the system's cache and is not
    // counted; it leaves the window as the later runs start: maximized,
    // unless full screen.
    for (int run = 0; run <= options_.repeat && !IsHalted(); ++run) {
        ViewerProcess process;
        WatchResult result;
        const HWND window = Start(process, setup, arguments, thumbnails ? kStartThumbnails : kStart,
                                  &measurement, &result);
        if (run == 0) {
            if (window != nullptr && !CoversMonitor(window) && !IsZoomed(window)) {
                Maximize(window);
                Pump(Now() + MsToTicks(1500), {});
            }
        } else if (window != nullptr) {
            measurement.first_ms << static_cast<double>(result.first_change_ms);
            measurement.done_ms << static_cast<double>(result.done_ms);
            measurement.frames << DescribeFrames(result);
        } else if (!IsHalted()) {
            ++measurement.failures;
        }
        if (!IsHalted()) {
            log_(QStringLiteral("%1 %2 %3 %4/%5: %6")
                     .arg(setup.name, NameOf(data), NameOf(test))
                     .arg(run)
                     .arg(options_.repeat)
                     .arg(run == 0 ? QStringLiteral("first run, not counted") : Describe(result)));
        }
        Close(process, &measurement);
    }
    if (thumbnails && !SetThumbnailStart(setup, false, &error)) {
        measurement.notes << error;
    }
    measurements_ << measurement;
}

void Bench::RunSession(const ViewerSetup& setup, Data data)
{
    QList<Measurement> session;
    for (const Test test : {Test::Turn, Test::Hold, Test::Last}) {
        if (options_.tests.contains(test)) {
            Measurement measurement;
            measurement.viewer = setup.viewer;
            measurement.name = setup.name;
            measurement.data = data;
            measurement.test = test;
            session << measurement;
        }
    }
    const auto find = [&session](Test test) -> Measurement* {
        for (Measurement& measurement : session) {
            if (measurement.test == test) {
                return &measurement;
            }
        }
        return nullptr;
    };
    if (session.isEmpty()) {
        return;
    }
    Measurement* notes = &session.first();  // where starting is noted

    ViewerProcess process;
    WatchResult started;
    HWND window =
        Start(process, setup, ArgumentsFor(setup, OpenArguments(setup.viewer, PathOf(data))),
              kStart, notes, &started);
    if (window != nullptr) {
        window = MakeFullScreen(process, setup, window, notes);
    }
    std::optional<Signature> first_page;
    if (window != nullptr) {
        sampled_ = &process;
        next_sample_ = Now();
        peak_commit_mb_ = 0;
        peak_working_set_mb_ = 0;
        first_page = GoToFirstPage(process, notes);
    }

    // The pages turned, from the first: which page a screen shows.
    PageTable pages;
    if (first_page) {
        pages.Add(*first_page);
    }
    if (Measurement* turn = find(Test::Turn); turn != nullptr && first_page && !IsHalted()) {
        log_(QStringLiteral("%1 %2 turn: %3 pages")
                 .arg(setup.name, NameOf(data))
                 .arg(options_.turns));
        turn->titles << WindowTitle(process.FindMainWindow());
        int failures_in_a_row = 0;
        for (int i = 0; i < options_.turns && !IsHalted(); ++i) {
            Signature before;
            qint64 t0 = 0;
            if (!SendKeys(process.FindMainWindow(), NextPageKeys(), &before, &t0)) {
                if (!IsHalted()) {
                    turn->notes << QStringLiteral("its window could not be brought to the front");
                }
                break;
            }
            const WatchResult result = Watch(t0, before, kPage);
            if (result.outcome == WatchResult::Outcome::Done) {
                turn->first_ms << static_cast<double>(result.first_change_ms);
                turn->done_ms << static_cast<double>(result.done_ms);
                if (turn->failures == 0) {
                    pages.Add(result.last);  // the page's place is known while none failed
                }
                if (i < 5) {
                    turn->titles << WindowTitle(process.FindMainWindow());
                }
                failures_in_a_row = 0;
            } else if (!IsHalted()) {
                ++turn->failures;
                // Why, for the first ones: when and where it changed, and the
                // window's title (a viewer may show the file's name).
                if (turn->failures <= kFailuresInARow) {
                    turn->notes << QStringLiteral("page %1 to %2: %3; title \"%4\"")
                                       .arg(i + 1)
                                       .arg(i + 2)
                                       .arg(DescribeFailure(result),
                                            WindowTitle(process.FindMainWindow()));
                }
                if (++failures_in_a_row == kFailuresInARow) {
                    turn->notes << QStringLiteral(
                                       "stopped turning: %1 pages in a row showed no other "
                                       "page")
                                       .arg(kFailuresInARow);
                    break;
                }
            }
            Pump(t0 + MsToTicks(500), {});  // the next page 0.5 s after this one at the earliest
        }
        if (const auto memory = process.GetMemory(); memory) {
            turn->end_commit_mb = memory->commit_mb;
            turn->end_working_set_mb = memory->working_set_mb;
        }
        if (!IsHalted()) {
            const Stats done = StatsOf(turn->done_ms);
            log_(QStringLiteral("%1 %2 turn: drawn in %3 ms (median), %4 ms (p90); %5 failed")
                     .arg(setup.name, NameOf(data))
                     .arg(done.median, 0, 'f', 0)
                     .arg(done.p90, 0, 'f', 0)
                     .arg(turn->failures));
            // Home shows the first page again: the keys turned the pages of
            // this data, not of another folder.
            const std::optional<Signature> back = GoToFirstPage(process, turn);
            turn->titles << WindowTitle(process.FindMainWindow());
            const std::optional<int> page = back ? pages.Find(*back, thresholds_) : std::nullopt;
            if (back && page != 0) {
                const QString differ =
                    QStringLiteral("%1 % of the cells differ from the first, at %2")
                        .arg(qRound(ChangedShare(*back, *first_page) * 100))
                        .arg(DescribeBox(ChangedCells(*back, *first_page), back->width,
                                         back->height));
                turn->notes << (page ? QStringLiteral("Home showed page %1 of those turned, not "
                                                      "the first (%2)")
                                           .arg(*page + 1)
                                           .arg(differ)
                                     : QStringLiteral("Home showed none of the pages turned (%1)")
                                           .arg(differ));
            }
        }
    }

    if (Measurement* hold = find(Test::Hold); hold != nullptr && first_page && !IsHalted()) {
        for (int i = 0; i < options_.holds && !IsHalted(); ++i) {
            if (!GoToFirstPage(process, hold)) {
                break;
            }
            RunHold(process, pages, hold);
            if (!IsHalted() && !hold->pages.isEmpty()) {
                log_(QStringLiteral("%1 %2 hold %3/%4: went on %5 pages, showed %6")
                         .arg(setup.name, NameOf(data))
                         .arg(i + 1)
                         .arg(options_.holds)
                         .arg(hold->advanced.last() < 0 ? QStringLiteral("?")
                                                        : QString::number(hold->advanced.last()))
                         .arg(hold->pages.last()));
            }
        }
    }

    if (Measurement* last = find(Test::Last); last != nullptr && first_page && !IsHalted()) {
        for (int i = 0; i < options_.repeat && !IsHalted(); ++i) {
            if (!GoToFirstPage(process, last)) {
                break;
            }
            Signature before;
            qint64 t0 = 0;
            if (!SendKeys(process.FindMainWindow(), LastPageKeys(), &before, &t0)) {
                break;
            }
            const WatchResult result = Watch(t0, before, kLastPage);
            if (result.outcome == WatchResult::Outcome::Done) {
                last->first_ms << static_cast<double>(result.first_change_ms);
                last->done_ms << static_cast<double>(result.done_ms);
            } else if (!IsHalted()) {
                ++last->failures;
                last->notes << DescribeFailure(result);
            }
            if (!IsHalted()) {
                log_(QStringLiteral("%1 %2 last %3/%4: %5")
                         .arg(setup.name, NameOf(data))
                         .arg(i + 1)
                         .arg(options_.repeat)
                         .arg(Describe(result)));
            }
        }
    }

    if (sampled_ != nullptr) {
        if (Measurement* turn = find(Test::Turn); turn != nullptr) {
            turn->peak_commit_mb = peak_commit_mb_;
            turn->peak_working_set_mb = peak_working_set_mb_;
        }
        sampled_ = nullptr;
    }
    Close(process, notes);
    measurements_ << session;
}

void Bench::RunHold(ViewerProcess& process, const PageTable& pages, Measurement* measurement)
{
    const HWND window = process.FindMainWindow();
    if (!IsInFront(window) && !BringToFront(window)) {
        measurement->notes << QStringLiteral("its window could not be brought to the front");
        return;
    }
    QString error;
    if (!capture_.CatchUp(&error)) {
        error_ = QStringLiteral("watching the screen failed: %1").arg(error);
        return;
    }
    const int hold_ms = options_.hold_s * 1000;
    const QList<qint64> downs = RepeatTimes(RepeatDelayMs(KeyboardDelaySetting()),
                                            RepeatIntervalMs(KeyboardSpeedSetting()), hold_ms);
    const WORD key = NextPageKeys().key;
    PageCounter counter(capture_.GetLast(), thresholds_);
    const auto count = [&counter](const ScreenCapture::Frame& frame) {
        counter.Add(frame.signature);
    };
    const qint64 t0 = Now();
    bool held = true;
    for (const qint64 at : downs) {
        if (!Pump(t0 + MsToTicks(static_cast<double>(at)), count)) {
            held = false;
            break;
        }
        if (!IsInFront(window)) {
            measurement->notes << QStringLiteral(
                "its window left the front while the key was held");
            held = false;
            break;
        }
        KeyDown(key);  // the first press, then as a held key repeats
    }
    if (held) {
        held = Pump(t0 + MsToTicks(hold_ms), count);
    }
    KeyUp(key);  // whatever happened: never left down
    if (!held) {
        return;
    }
    // After letting go: how long the screen still changes (the keys a
    // viewer has not caught up with), until it stays the same for 1 s.
    const qint64 released = Now();
    qint64 last_change = released;
    Signature shown = capture_.GetLast();
    Pump(
        released + MsToTicks(60000),
        [&](const ScreenCapture::Frame& frame) {
            if (!IsSame(frame.signature, shown, thresholds_)) {
                shown = frame.signature;
                last_change = std::max(last_change, frame.time);
            }
        },
        [&] { return Now() - last_change >= MsToTicks(1000); });
    if (IsHalted()) {
        return;
    }
    measurement->pages << counter.GetCount();
    measurement->after_ms << TicksToMs(last_change - released);
    measurement->key_downs = static_cast<int>(downs.size());
    // The page reached, among those turned (from the first, where it began).
    const std::optional<int> page = pages.Find(capture_.GetLast(), thresholds_);
    measurement->advanced << (page ? *page : -1);
    if (!page && pages.GetSize() > 1) {
        measurement->notes
            << QStringLiteral("the page reached is none of the %1 turned").arg(pages.GetSize());
    }
}

void Bench::SampleMemory(qint64 now)
{
    if (sampled_ == nullptr || now < next_sample_) {
        return;
    }
    next_sample_ = now + MsToTicks(kSampleMs);
    if (const auto memory = sampled_->GetMemory(); memory) {
        peak_commit_mb_ = std::max(peak_commit_mb_, memory->commit_mb);
        peak_working_set_mb_ = std::max(peak_working_set_mb_, memory->working_set_mb);
    }
}

}  // namespace tsuzuku::viewer_bench
