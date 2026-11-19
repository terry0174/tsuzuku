#pragma once

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QSize>

#include <atomic>
#include <exception>
#include <functional>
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
    // The image, upright, with what was learned on the way; nothing when it
    // failed. Shown much smaller than it is, decoded smaller (M8, docs/
    // milestones/M8-cache-and-timing.md, 縮小解碼); its pixels are let go once
    // it is shown scaled down from the cache (快取的內容): null then.
    std::optional<LoadedImage> image;
    // The size of the whole image, upright: also when it was decoded smaller
    // or let go.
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

// Keeps of page what is drawn (docs/milestones/M8-cache-and-timing.md, 方案 B):
// shown scaled down, its whole image goes; shown at 100% or more, the whole
// image is what is drawn, and stays.
void KeepOnlyWhatIsDrawn(LoadedPage& page);

// Loads the pages of the preview in the background (docs/milestones/
// M7-preview-mode.md, 載入與繪製; M8-cache-and-timing.md, 預載): reads each file
// on a reading thread of the TaskScheduler, decodes it on a decoding thread
// and scales it down there to the size it is shown at, so that the main thread
// only draws it 1:1. The page shown comes first (Priority::Current), then the
// pages preloaded around it (Priority::Preload), then the thumbnails. One page
// shown at a time: loading a page drops the page and the scaling asked for
// before, and scaling again (the window, the zoom or the turn changed) drops
// the scaling before; what was dropped never arrives. Each page's times are
// logged at the debug level. Use it from the main thread.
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
    // image. PageLoaded() follows. A page being decoded already for the
    // cache, at the same viewport and display mode, is not loaded again: it
    // arrives as the page, with its whole image. One not decoded yet is
    // loaded afresh, first: its decoding would wait behind the others'.
    void Load(const VfsPath& path, const PageGeometry& geometry);
    // Hands page over as loaded (from the cache): PageLoaded() follows from
    // the event loop, as after Load(), unless another page is asked for
    // first.
    void Deliver(const LoadedPage& page);
    // Loads the whole image of the page at path, not scaled: a page shown
    // from the cache has only its scaled image, until it is zoomed, turned or
    // shown at another size (M8, 方案 B). OriginalLoaded() follows. Asking for
    // another drops the one asked for before.
    void LoadOriginal(const VfsPath& path);
    // Scales image, turned by quarter_turns quarters clockwise, to size (the
    // page as shown, turned), for a screen of device_pixel_ratio, which the
    // result has: drawn as it is. PageScaled() follows.
    void Scale(const QImage& image, int quarter_turns, QSize size, qreal device_pixel_ratio = 1.0);
    // Drops all the work, the preloading too: nothing arrives.
    void Cancel();
    // Drops the scaling asked for, not the loading: the page it was for is
    // no longer shown.
    void CancelScale();
    // Drops the whole image asked for: another page is shown.
    void CancelOriginal();
    // A page asked for by Load() or Deliver() has not arrived yet.
    bool IsLoading() const { return loading_; }
    bool IsLoadingOriginal() const { return original_token_ != nullptr; }

    // Preloads the pages at paths, nearest first (M8, 預載): as Load() does,
    // after the page shown and before the thumbnails, each with one decoder
    // thread (they decode several at once). A page shown scaled down keeps
    // only its scaled image. PagePreloaded() follows for each.
    // Replaces the pages asked for before: those being read or decoded
    // already finish, unless they are asked for again at another size; those
    // still waiting are dropped, and queued again in the new order when they
    // are still asked for.
    void Preload(const QList<VfsPath>& paths, const PageGeometry& geometry);
    // Whether the page at path is being preloaded: asked for, not arrived.
    bool IsPreloading(const VfsPath& path) const { return preloads_.contains(path); }
    // Drops the pages being preloaded, also those read or decoded already,
    // which may be of files changed since (refreshing, the location listed
    // again); not the one Load() waits for.
    void CancelPreloads();

    // The threads a page decodes with where the library decodes with several
    // (AVIF, JPEG XL): the processors, at most kMaxDecoderThreads; a
    // thumbnail decodes with one (docs/milestones/M8-cache-and-timing.md,
    // 解碼器的執行緒).
    static constexpr int kMaxDecoderThreads = 4;
    static int GetDecoderThreads();
    // The box a page is shown fitted in as geometry shows a new page, for
    // decoding it smaller (LoadOptions::shown_within); none when it is not
    // fitted (original size) or the viewport is not known.
    static std::optional<QSize> ShownWithin(const PageGeometry& geometry);

    // Decodes data, the file read for page.path, into page with threads
    // decoder threads, then scales it down as geometry shows it once its page
    // is the image, for its screen's pixel ratio, with the times: what Load()
    // does on a decoding thread, which the decode check tool measures
    // (--page). Any thread.
    static void DecodeAndScale(const ImageLoader& loader, const PageGeometry& geometry,
                               QByteArray data, LoadedPage& page, int threads);

    // How the pages are scaled: TurnAndScale() unless replaced, and again
    // after null. Tests replace it with one that throws, as one running out
    // of memory might (M7-R3); set it before pages load.
    using Scaler = QImage (*)(const QImage& image, int quarter_turns, QSize size);
    static void SetScaler(Scaler scaler);

signals:
    // The page Load() or Deliver() asked for: loaded, or why it failed.
    void PageLoaded(const tsuzuku::LoadedPage& page);
    // A page Preload() asked for.
    void PagePreloaded(const tsuzuku::LoadedPage& page);
    // The whole image LoadOriginal() asked for, or why it failed.
    void OriginalLoaded(const tsuzuku::LoadedPage& page);
    // The image Scale() asked for, turned and scaled, with quarter_turns and
    // size as asked, and the milliseconds it took; null when memory ran out.
    void PageScaled(const QImage& image, int quarter_turns, QSize size, double ms);

private:
    struct Receiver;
    // How far a page's tasks are: shared with them.
    struct Progress {
        std::atomic<bool> reading{false};   // its file is being read, or was
        std::atomic<bool> decoding{false};  // it is being decoded, or was
        // Load() waits for it: its whole image stays.
        std::atomic<bool> keep_whole{false};
    };
    // A page being preloaded, for geometry.
    struct Preloading {
        int id = 0;
        TaskTokenPtr token;
        std::shared_ptr<Progress> progress;
        PageGeometry geometry;
    };
    // Gets a page loaded, or failed, on the thread that loaded it.
    using Done = std::function<void(LoadedPage)>;

    // image turned by quarter_turns quarters clockwise and scaled to size (as
    // turned) with Qt's smooth scaling; null when memory runs out.
    static QImage TurnAndScale(const QImage& image, int quarter_turns, QSize size);
    // The scaler, run with the image null when it throws: the page is then
    // drawn from the whole image. Never throws.
    static QImage ScaleSafely(const QImage& image, int quarter_turns, QSize size) noexcept;

    static std::atomic<Scaler> scaler_;
    // Whether a new page is shown at the same size by both: the same
    // viewport and display mode.
    static bool SameFit(const PageGeometry& a, const PageGeometry& b);

    // Reads path on a reading thread, then decodes it with threads decoder
    // threads and scales it as geometry shows it on a decoding thread, at
    // priority, as the job of token; done gets the page, or a failure (also
    // from an exception). progress, if any, follows the tasks.
    void Submit(TaskScheduler::Priority priority, const TaskTokenPtr& token, const VfsPath& path,
                const PageGeometry& geometry, int threads, std::shared_ptr<Progress> progress,
                Done done);
    // Hands a failure from an exception (null when it was not a
    // std::exception) to done. Never throws.
    static void Fail(const Done& done, const VfsPath& path, LoadError::Stage stage,
                     const std::exception* exception) noexcept;
    // Calls call(loader) on the loader's thread, if it still exists. Any
    // thread; never throws.
    template <typename Call>
    static void Post(const std::shared_ptr<Receiver>& receiver, Call call) noexcept;
    void StartPreload(const VfsPath& path, const PageGeometry& geometry);

    void OnLoaded(int generation, const LoadedPage& page, bool delivered);
    void OnPreloaded(int id, const LoadedPage& page);
    void OnOriginal(int generation, const LoadedPage& page);
    void OnScaled(int generation, const QImage& image, int quarter_turns, QSize size, double ms);
    // Drop the work asked for: its result no longer arrives.
    void DropLoad();
    void DropOriginal();
    void DropScale();

    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::shared_ptr<Receiver> receiver_;
    // Only the results of the work asked for last arrive.
    int load_generation_ = 0;
    int original_generation_ = 0;
    int scale_generation_ = 0;
    TaskTokenPtr load_token_;
    TaskTokenPtr original_token_;
    TaskTokenPtr scale_token_;
    bool loading_ = false;
    QHash<VfsPath, Preloading> preloads_;
    int last_preload_id_ = 0;
    // A page being preloaded that Load() asked for: it arrives as the page.
    VfsPath awaited_;
};

}  // namespace tsuzuku
