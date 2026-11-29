#pragma once

#include <QJsonObject>
#include <QList>
#include <QString>

#include <functional>

#include "Desktop.h"
#include "ScreenCapture.h"
#include "ViewerBench.h"
#include "Viewers.h"

namespace tsuzuku::viewer_bench {

// Runs the tests on the main screen: for each data, each test, each viewer
// in turn (so that what changes over the run, e.g. the processor's heat,
// falls on all three).
class Bench {
public:
    using Log = std::function<void(const QString&)>;

    Bench(Options options, QList<ViewerSetup> viewers, Log log);

    enum class Outcome {
        Done,
        Failed,   // the screen could not be watched: GetError()
        Stopped,  // the mouse or the keyboard was used
    };
    Outcome Run();

    QString GetError() const { return error_; }
    const QList<Measurement>& GetMeasurements() const { return measurements_; }
    QJsonObject GetEnvironment() const { return environment_; }

private:
    using FrameHandler = std::function<void(const ScreenCapture::Frame&)>;

    QString PathOf(Data data) const;
    // The viewer's arguments, with Tsuzuku's --verbose for --verbose-log.
    QStringList ArgumentsFor(const ViewerSetup& setup, QStringList arguments) const;
    QString ThumbnailFolder() const;
    bool IsHalted() const { return stopped_ || !error_.isEmpty(); }

    // Takes the screen's changes until the time `until` (ticks), or until
    // done says so; each goes to on_frame. Samples the memory meanwhile.
    // False when halted.
    bool Pump(qint64 until, const FrameHandler& on_frame, const std::function<bool()>& done = {});
    // Watches the screen after an action at t0 until it is finished, or
    // until give_up says so (e.g. the viewer ended).
    WatchResult Watch(qint64 t0, const Signature& before, const WatchSettings& settings,
                      const std::function<bool()>& ready = {},
                      const std::function<bool()>& give_up = {});
    // Brings the window to the front and presses the keys: the screen
    // before and when they were pressed. False when it is not in front.
    bool SendKeys(HWND window, const Keys& keys, Signature* before, qint64* t0);

    // Starts the viewer and waits until it has drawn: its main window, or
    // nullptr (noted in the measurement) when it did not.
    HWND Start(ViewerProcess& process, const ViewerSetup& setup, const QStringList& arguments,
               const WatchSettings& settings, Measurement* measurement, WatchResult* result);
    // Full screen, unless it is: the window then, or nullptr when it failed.
    HWND MakeFullScreen(ViewerProcess& process, const ViewerSetup& setup, HWND window,
                        Measurement* measurement);
    // The first page (Home): the screen then; nothing when it failed.
    std::optional<Signature> GoToFirstPage(ViewerProcess& process, Measurement* measurement);
    void Close(ViewerProcess& process, Measurement* measurement);

    void RunStarts(const ViewerSetup& setup, Data data, Test test);  // Open, Thumbnails
    void RunSession(const ViewerSetup& setup, Data data);            // Turn, Hold, Last
    // Holds the next page from the first; pages: the pages turned, to tell
    // the page reached.
    void RunHold(ViewerProcess& process, const PageTable& pages, Measurement* measurement);

    void SampleMemory(qint64 now);

    Options options_;
    QList<ViewerSetup> viewers_;
    Log log_;
    Thresholds thresholds_;
    ScreenCapture capture_;
    InputGuard guard_;
    QList<Measurement> measurements_;
    QJsonObject environment_;
    QString error_;
    bool stopped_ = false;

    // The memory of the viewer in a session, every 100 ms.
    ViewerProcess* sampled_ = nullptr;
    qint64 next_sample_ = 0;
    double peak_commit_mb_ = 0;
    double peak_working_set_mb_ = 0;
};

}  // namespace tsuzuku::viewer_bench
