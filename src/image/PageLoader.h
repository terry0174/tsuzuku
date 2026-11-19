#pragma once

#include <QByteArray>
#include <QImage>
#include <QObject>
#include <QSize>

#include <exception>
#include <memory>
#include <optional>

#include "core/PageGeometry.h"
#include "diagnostics/LoadError.h"
#include "image/ImageLoader.h"
#include "utils/TaskScheduler.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// A page of the preview, loaded (docs/milestones/M7-preview-mode.md, 載入與繪製).
struct LoadedPage {
    VfsPath path;
    // The whole image, upright, with what was learned on the way; nothing when
    // it failed.
    std::optional<LoadedImage> image;
    // Its size, upright: also once the whole image is let go (a page kept in
    // the cache, docs/milestones/M8-cache-and-timing.md, 快取的內容).
    QSize size;
    std::optional<LoadError> error;  // why it failed
    // The image scaled down to the size it is shown at, as the geometry given
    // to PageLoader::Load() shows it. Null when that is 100% or more, and the
    // page is drawn from the image itself, or when memory ran out.
    QImage scaled;
    double read_ms = 0.0;
    double decode_ms = 0.0;
    double scale_ms = 0.0;
};

// Loads the page of the preview in the background (docs/milestones/
// M7-preview-mode.md, 載入與繪製): reads the file on a reading thread of the
// TaskScheduler, decodes it on a decoding thread and scales it down there to
// the size it is shown at, so that the main thread only draws it 1:1. Its
// tasks come before the thumbnails' (Priority::Current). One page at a time:
// loading a page drops the page and the scaling asked for before, and scaling
// again (the window, the zoom or the turn changed) drops the scaling before;
// what was dropped never arrives. Each page's times are logged at the debug
// level. Use it from the main thread.
class PageLoader : public QObject {
    Q_OBJECT

public:
    // The tasks use loader and scheduler: the scheduler, which waits for its
    // tasks when destroyed, must go before loader.
    PageLoader(const ImageLoader& loader, TaskScheduler& scheduler, QObject* parent = nullptr);
    // Drops the work: the results of tasks still running never arrive.
    ~PageLoader() override;

    // Loads the page at path: reads and decodes it, then scales it down as
    // geometry (its viewport and display mode) shows it once its page is the
    // image. PageLoaded() follows.
    void Load(const VfsPath& path, const PageGeometry& geometry);
    // Scales image, turned by quarter_turns quarters clockwise, to size (the
    // page as shown, turned). PageScaled() follows.
    void Scale(const QImage& image, int quarter_turns, QSize size);
    // Drops all the work: nothing arrives.
    void Cancel();
    // Drops the scaling asked for, not the loading: the page it was for is
    // no longer shown.
    void CancelScale();
    // A page asked for by Load() has not arrived yet.
    bool IsLoading() const { return loading_; }

    // Decodes data, the file read for page.path, into page, then scales it
    // down as geometry shows it once its page is the image, with the times:
    // what Load() does on a decoding thread, which the decode check tool
    // measures (--page). Any thread.
    static void DecodeAndScale(const ImageLoader& loader, const PageGeometry& geometry,
                               QByteArray data, LoadedPage& page);

signals:
    // The page Load() asked for: loaded, or why it failed.
    void PageLoaded(const tsuzuku::LoadedPage& page);
    // The image Scale() asked for, turned and scaled, with quarter_turns and
    // size as asked, and the milliseconds it took; null when memory ran out.
    void PageScaled(const QImage& image, int quarter_turns, QSize size, double ms);

private:
    struct Receiver;

    // image turned by quarter_turns quarters clockwise and scaled to size (as
    // turned) with Qt's smooth scaling; null when memory runs out.
    static QImage TurnAndScale(const QImage& image, int quarter_turns, QSize size);

    // Hand the results of the tasks to the loader, if it still exists. Any
    // thread.
    static void PostLoaded(const std::shared_ptr<Receiver>& receiver, int generation,
                           LoadedPage page);
    // Hands over a failure from an exception in a task (null when it was not
    // a std::exception), so that the page does not stay loading. Never throws.
    static void PostLoadFailure(const std::shared_ptr<Receiver>& receiver, int generation,
                                const VfsPath& path, LoadError::Stage stage,
                                const std::exception* exception) noexcept;
    static void PostScaled(const std::shared_ptr<Receiver>& receiver, int generation, QImage image,
                           int quarter_turns, QSize size, double ms) noexcept;
    void OnLoaded(int generation, LoadedPage page);
    void OnScaled(int generation, const QImage& image, int quarter_turns, QSize size, double ms);
    // Drop the loading (the scaling) asked for: its result no longer arrives.
    void DropLoad();
    void DropScale();

    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::shared_ptr<Receiver> receiver_;
    // Only the results of the work asked for last arrive.
    int load_generation_ = 0;
    int scale_generation_ = 0;
    TaskTokenPtr load_token_;
    TaskTokenPtr scale_token_;
    bool loading_ = false;
};

}  // namespace tsuzuku
