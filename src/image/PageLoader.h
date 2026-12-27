#pragma once

#include <QByteArray>
#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QRect>
#include <QSize>

#include <array>
#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <optional>

#include "core/Interpolation.h"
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
    // Not read: only in the cloud, and asked to leave such files alone
    // (PageLoader::LoadOriginal(), docs/milestones/M31-bug-fixes.md).
    bool only_in_the_cloud = false;
    // The image scaled to the size it is shown at (scaled_size), as the
    // geometry given to PageLoader::Load() shows it: the whole page shrunk,
    // or enlarged by an interpolation that enlarges beforehand (docs/
    // milestones/M11-interpolation.md, 放大時的繪製); of a page enlarged
    // beyond the view, only the part in view (scaled_part). Null when it is
    // shown at 100%, enlarged as it is drawn (nearest neighbour, bilinear),
    // or when memory ran out: the page is drawn from the image itself.
    QImage scaled;
    QSize scaled_size;  // the whole page as shown: what scaled is part of
    QRect scaled_part;  // where scaled is in it
    // The quarter turns clockwise scaled is turned by, as the geometry turned
    // the page, also automatically (M27): what its size may not tell.
    int scaled_turns = 0;
    // What scaled was scaled with, resolved for the direction
    // (Resampler::Resolve()).
    Interpolation interpolation = Interpolation::Bilinear;
    double read_ms = 0.0;
    double decode_ms = 0.0;
    double scale_ms = 0.0;

    // Whether scaled is the whole page.
    bool IsScaledWhole() const
    {
        return !scaled.isNull() && scaled_part == QRect(QPoint(0, 0), scaled_size);
    }
};

// Keeps of page what is drawn (docs/milestones/M8-cache-and-timing.md, 方案 B):
// shown scaled, its whole image goes; shown at 100%, enlarged as it is drawn,
// or of a part only, the whole image is what is drawn from, and stays.
void KeepOnlyWhatIsDrawn(LoadedPage& page);

// Loads the pages of the preview in the background (docs/milestones/
// M7-preview-mode.md, 載入與繪製; M8-cache-and-timing.md, 預載): reads each file
// on a reading thread of the TaskScheduler, decodes it on a decoding thread
// and scales it there to the size it is shown at with the interpolation
// (docs/milestones/M11-interpolation.md), so that the main thread only draws
// it 1:1. The page shown comes first (Priority::Current), then the pages
// preloaded around it (Priority::Preload), then the thumbnails. Up to two
// pages shown at a time (the double page, M13), each in its slot of the
// geometry: in a slot, loading a page drops the page and the scaling asked
// for there before, and scaling again (the window, the zoom or the turn
// changed) drops the scaling before; what was dropped never arrives. The
// slots load and scale apart, and what arrives says its slot. Each page's
// times are logged at the debug level. Use it from the main thread.
class PageLoader : public QObject {
    Q_OBJECT

public:
    // How much of a page enlarged beyond the view is scaled beyond each side
    // of the view, in parts of the view: the view can move that far before
    // the part is scaled again (docs/milestones/M11-interpolation.md, 放大時的
    // 繪製).
    static constexpr double kPartMargin = 0.25;

    // How far a page is scaled once it is decoded (DecodeAndScale()): not at
    // all (its image only); whole only (preloading: a page enlarged beyond
    // the view keeps its whole image); or as it is shown, of a page enlarged
    // beyond the view the part in view.
    enum class Scaling { None, WholeOnly, AsShown };

    // The pages shown at a time: slots 0 and 1 (PageGeometry::SetPages()).
    static constexpr int kSlots = 2;

    // A page to preload, shown in slot as geometry shows the pages: once it
    // is decoded, its size replaces the size given for slot.
    struct PreloadPage {
        VfsPath path;
        PageGeometry geometry;
        int slot = 0;
    };

    // The tasks use loader and scheduler: the scheduler, which waits for its
    // tasks when destroyed, must go before loader.
    PageLoader(const ImageLoader& loader, TaskScheduler& scheduler, QObject* parent = nullptr);
    // Drops the work: the results of tasks still running never arrive.
    ~PageLoader() override;

    // How the pages are scaled from now on (viewer.preview_mode.
    // interpolation): Bilinear, the scaling before M11, unless set. What is
    // being scaled already keeps the interpolation it was asked for with.
    void SetInterpolation(Interpolation interpolation) { interpolation_ = interpolation; }
    Interpolation GetInterpolation() const { return interpolation_; }

    // Loads the page at path into slot: reads and decodes it, then scales it
    // as geometry (its viewport and display mode, and the pages it shows)
    // shows it in slot once its size is the page's, from their start: of a
    // page enlarged beyond the view, the part in view. PageLoaded() follows.
    // A page being decoded already for the cache, at the same viewport and
    // display mode beside a page of the same size, with the same
    // interpolation, is not loaded again: it arrives as the page, with its
    // whole image (and its part in view). One not decoded yet is loaded
    // afresh, first: its decoding would wait behind the others'.
    void Load(const VfsPath& path, const PageGeometry& geometry, int slot = 0);
    // Hands page over as loaded into slot (from the cache): PageLoaded()
    // follows from the event loop, as after Load(), unless another page is
    // asked for first. Shown scaled by geometry (shrunk, or enlarged
    // beforehand) with its whole image and without its page scaled so, it is
    // scaled first in the background, as a page loaded is (of a page enlarged
    // beyond the view, the part in view): not drawn from its image first.
    void Deliver(const LoadedPage& page, const PageGeometry& geometry = PageGeometry(),
                 int slot = 0);
    // Loads the image of the page at path, not scaled: a page shown from the
    // cache has only its scaled image, until it is zoomed, turned, shown at
    // another size or with another interpolation (M8, 方案 B). Its whole
    // image, unless shown_within, the box the page is shown fitted in, lets
    // it be decoded smaller (縮小解碼). OriginalLoaded() follows. Asking for
    // another in slot drops the one asked for there before.
    // leave_cloud_only: a file only in the cloud is not downloaded, the page
    // only_in_the_cloud instead.
    void LoadOriginal(const VfsPath& path, std::optional<QSize> shown_within = std::nullopt,
                      int slot = 0, bool leave_cloud_only = false);
    // Scales image, turned by quarter_turns quarters clockwise, to size (the
    // page as shown, turned), for a screen of device_pixel_ratio, which the
    // result has: drawn as it is. With part (within size), only that part of
    // it, with an interpolation that enlarges beforehand. With interpolation,
    // resolved for the page's direction by the caller (Auto otherwise goes by
    // the sizes of image and size). PageScaled() follows, for slot.
    void Scale(const QImage& image, int quarter_turns, QSize size, qreal device_pixel_ratio = 1.0,
               const QRect& part = QRect(), Interpolation interpolation = Interpolation::Bilinear,
               int slot = 0);
    // Drops all the work, the preloading too: nothing arrives.
    void Cancel();
    // Drops the page asked for in slot, and its scaling: the spread shown now
    // has no page there (code review).
    void CancelLoad(int slot);
    // Drops the scaling asked for (in slot), not the loading: the page it
    // was for is no longer shown.
    void CancelScale();
    void CancelScale(int slot);
    // Drops the whole image asked for (in slot): another page is shown.
    void CancelOriginal();
    void CancelOriginal(int slot);
    // A page asked for by Load() or Deliver() (in slot) has not arrived yet.
    bool IsLoading() const;
    bool IsLoading(int slot) const;
    bool IsLoadingOriginal() const;
    bool IsLoadingOriginal(int slot) const;

    // Preloads the pages at paths, nearest first (M8, 預載): as Load() does,
    // after the page shown and before the thumbnails, each with one decoder
    // thread (they decode several at once). A page shown scaled whole keeps
    // only its scaled image; one enlarged beyond the view keeps its whole
    // image, without a part. PagePreloaded() follows for each.
    // Replaces the pages asked for before: those being read or decoded
    // already finish, unless they are asked for again at another size or
    // with another interpolation; those still waiting are dropped, and
    // queued again in the new order when they are still asked for.
    void Preload(const QList<VfsPath>& paths, const PageGeometry& geometry);
    // The same, each page shown in its slot of its geometry (the double page).
    void Preload(const QList<PreloadPage>& pages);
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
    // How DecodeAndScale() decodes a page as geometry shows it, with threads
    // decoder threads: what its memory is estimated for (docs/milestones/
    // M18.5-memory.md, 解碼的記憶體預算). Scaled, the page is not larger
    // than the image decoded, except a small one enlarged.
    static LoadOptions DecodeOptionsFor(const PageGeometry& geometry, int threads);

    // Decodes data, the file read for page.path, into page with threads
    // decoder threads (smaller when geometry shows it much smaller), then
    // scales it as scaling says, with interpolation, as geometry shows it in
    // slot once its size is the page's, from their start, for its screen's
    // pixel ratio, with the times: what Load() (and Preload(),
    // LoadOriginal()) does on a decoding thread, which the decode check tool
    // measures (--page). Any thread.
    static void DecodeAndScale(const ImageLoader& loader, const PageGeometry& geometry,
                               QByteArray data, LoadedPage& page, int threads,
                               Interpolation interpolation = Interpolation::Bilinear,
                               Scaling scaling = Scaling::AsShown, int slot = 0);
    // geometry showing a page of size in slot, from their start: as one page
    // (PageGeometry::SetPage()) when geometry shows fewer than two.
    static PageGeometry ShownAs(const PageGeometry& geometry, int slot, QSize size);
    // slot of shown when it has it; 0 otherwise.
    static int SlotIn(const PageGeometry& shown, int slot);

    // How the pages are scaled: TurnAndScale() unless replaced, and again
    // after null. Tests replace it with one that throws, as one running out
    // of memory might (M7-R3); set it before pages load.
    using Scaler = QImage (*)(const QImage& image, int quarter_turns, QSize size, const QRect& part,
                              Interpolation interpolation, int threads);
    static void SetScaler(Scaler scaler);
    // The scaler, run with the image null when it throws: the page is then
    // drawn from the whole image. Never throws. The frames of animations are
    // scaled with it too (AnimationPlayer).
    static QImage ScaleSafely(const QImage& image, int quarter_turns, QSize size, const QRect& part,
                              Interpolation interpolation, int threads) noexcept;

signals:
    // The page Load() or Deliver() asked for in slot: loaded, or why it
    // failed.
    void PageLoaded(const tsuzuku::LoadedPage& page, int slot);
    // IsLoading() changed: a page was asked for, or none is waited for any
    // more (arrived, or cancelled); once when another is asked for instead.
    void LoadingChanged();
    // A page Preload() asked for.
    void PagePreloaded(const tsuzuku::LoadedPage& page);
    // The whole image LoadOriginal() asked for in slot, or why it failed.
    void OriginalLoaded(const tsuzuku::LoadedPage& page, int slot);
    // The image Scale() asked for in slot, turned and scaled, with
    // quarter_turns and size as asked, the milliseconds it took and where it
    // is in the page (all of it unless a part was asked for); null when
    // memory ran out.
    void PageScaled(const QImage& image, int quarter_turns, QSize size, double ms,
                    const QRect& part, int slot);

private:
    struct Receiver;
    // How far a page's tasks are: shared with them.
    struct Progress {
        std::atomic<bool> reading{false};   // its file is being read, or was
        std::atomic<bool> decoding{false};  // it is being decoded, or was
        // Load() waits for it: its whole image stays.
        std::atomic<bool> keep_whole{false};
    };
    // A page being preloaded, for its slot of geometry and interpolation.
    struct Preloading {
        int id = 0;
        TaskTokenPtr token;
        std::shared_ptr<Progress> progress;
        PageGeometry geometry;
        int slot = 0;
        Interpolation interpolation = Interpolation::Bilinear;
    };
    // The work asked for in a slot: only the results of the work asked for
    // last arrive.
    struct Slot {
        int load_generation = 0;
        int original_generation = 0;
        int scale_generation = 0;
        TaskTokenPtr load_token;
        TaskTokenPtr original_token;
        TaskTokenPtr scale_token;
        bool loading = false;
        // A page being preloaded that Load() asked for: it arrives as the
        // page, shown as awaited_geometry shows it.
        VfsPath awaited;
        PageGeometry awaited_geometry;
    };
    // Gets a page loaded, or failed, on the thread that loaded it.
    using Done = std::function<void(LoadedPage)>;

    // slot, within the slots.
    static int Clamped(int slot);
    // image turned by quarter_turns quarters clockwise and scaled to size (as
    // turned) with interpolation and up to threads threads (Resampler):
    // within part only, unless it is null; null when memory runs out.
    static QImage TurnAndScale(const QImage& image, int quarter_turns, QSize size,
                               const QRect& part, Interpolation interpolation, int threads);
    // Scales image into page.scaled as shown (the geometry of the pages,
    // scrolled as they are shown) shows it in slot, with interpolation
    // resolved for the page's direction (the scale shown, not the size of
    // image, which may be decoded smaller): whole when shrunk, or enlarged
    // beforehand all in view; the part in view when enlarged beforehand
    // beyond the view, as scaling allows; otherwise not at all (drawn from
    // the image). Logs running out of memory.
    static void ScaleAsShown(const QImage& image, const PageGeometry& shown, int slot,
                             Interpolation interpolation, int threads, Scaling scaling,
                             LoadedPage& page);
    // Whether page, with its whole image, is to be scaled before it is shown
    // in slot as geometry shows new pages (Deliver()): shown scaled, without
    // its page scaled so.
    static bool NeedsScaling(const LoadedPage& page, const PageGeometry& geometry, int slot,
                             Interpolation interpolation);

    static std::atomic<Scaler> scaler_;
    // Whether a page is shown at the same size in slot_a of a as in slot_b of
    // b: the same viewport and display mode, beside a page of the same size.
    static bool SameFit(const PageGeometry& a, int slot_a, const PageGeometry& b, int slot_b);

    // Reads path on a reading thread, then decodes it with threads decoder
    // threads and scales it with interpolation as geometry shows it in slot,
    // as far as scaling says, on a decoding thread, at priority, as the job
    // of token; done gets the page, or a failure (also from an exception).
    // progress, if any, follows the tasks.
    void Submit(TaskScheduler::Priority priority, const TaskTokenPtr& token, const VfsPath& path,
                const PageGeometry& geometry, int slot, Interpolation interpolation,
                Scaling scaling, int threads, std::shared_ptr<Progress> progress, Done done,
                bool leave_cloud_only = false);
    // Scales page (Deliver(), a preloaded page Load() waited for) as geometry
    // shows it in slot, in the background, as the load of generation:
    // PageLoaded() follows, also when that fails (drawn from its image then).
    void FinishWithScaling(int slot, int generation, const LoadedPage& page,
                           const PageGeometry& geometry, bool delivered);
    // Hands a failure from an exception (null when it was not a
    // std::exception) to done. Never throws.
    static void Fail(const Done& done, const VfsPath& path, LoadError::Stage stage,
                     const std::exception* exception) noexcept;
    // Calls call(loader) on the loader's thread, if it still exists. Any
    // thread; never throws.
    template <typename Call>
    static void Post(const std::shared_ptr<Receiver>& receiver, Call call) noexcept;
    void StartPreload(const VfsPath& path, const PageGeometry& geometry, int slot);
    // Whether a slot waits for the page at path, being preloaded.
    bool IsAwaited(const VfsPath& path) const;

    void OnLoaded(int slot, int generation, const LoadedPage& page, bool delivered);
    // LoadingChanged() when IsLoading() is not what was told last.
    void ReportLoading();
    void OnPreloaded(int id, const LoadedPage& page);
    void OnOriginal(int slot, int generation, const LoadedPage& page);
    void OnScaled(int slot, int generation, const QImage& image, int quarter_turns, QSize size,
                  double ms, const QRect& part, Interpolation interpolation);
    // Drop the work asked for in slot: its result no longer arrives.
    void DropLoad(int slot);
    void DropOriginal(int slot);
    void DropScale(int slot);

    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::shared_ptr<Receiver> receiver_;
    std::array<Slot, kSlots> slots_;
    bool loading_told_ = false;  // IsLoading() as told last
    QHash<VfsPath, Preloading> preloads_;
    int last_preload_id_ = 0;
    Interpolation interpolation_ = Interpolation::Bilinear;
};

}  // namespace tsuzuku
