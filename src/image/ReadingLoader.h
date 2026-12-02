#pragma once

#include <QHash>
#include <QImage>
#include <QList>
#include <QObject>
#include <QRect>
#include <QSize>

#include <atomic>
#include <exception>
#include <functional>
#include <memory>
#include <utility>

#include "core/Interpolation.h"
#include "image/ImageLoader.h"
#include "image/PageLoader.h"
#include "utils/TaskScheduler.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// Loads the pages of the reading mode in the background (docs/milestones/
// M14-reading-mode.md, 載入與記憶體): several at once, each read on a reading
// thread of the TaskScheduler and decoded on a decoding thread, decoded
// smaller when shown much narrower than it is (縮小解碼).
//
// A page shown narrower than its image is scaled there to the width it is
// shown at, whole, with the interpolation, and only that is kept: never more
// than the image. A page shown as wide as its image or wider keeps its image:
// with an interpolation that enlarges beforehand (Resampler::
// EnlargesBeforehand()) it is scaled a band at a time, as the panel asks for
// the bands near the view (ScaleBands()), so that a strip tens of thousands of
// pixels high is never scaled whole; with the others it is enlarged as it is
// drawn. What is in view comes first (Priority::Current), then what is
// preloaded (Priority::Preload). Use it from the main thread.
class ReadingLoader : public QObject {
    Q_OBJECT

public:
    // How high a band of a page is, in physical pixels of the page as shown.
    static constexpr int kBandHeight = 1024;

    // How a page shown width wide is scaled, its image image_width wide:
    // whole when shrunk; in bands when enlarged with an interpolation that
    // enlarges beforehand; otherwise not at all (drawn from its image).
    enum class Scaling { Whole, Bands, None };
    static Scaling ScalingFor(int image_width, int width, Interpolation interpolation);
    // A page of size shown width wide, as high as its width allows (as
    // ReadingLayout shows it: rounded, at least 1).
    static QSize ShownSize(QSize size, int width);
    // The bands of a page shown at size: kBandHeight high from the top, the
    // last one what is left; none for an empty size.
    static int GetBandCount(QSize size);
    // Within the page as shown; empty outside.
    static QRect GetBandRect(QSize size, int band);

    struct PageRequest {
        int page = 0;  // its place in the column: what arrives says it
        VfsPath path;
        int width = 0;         // shown, in physical pixels; 0: as large as it is (M14-01)
        bool in_view = false;  // first; else preloaded
    };
    struct BandRequest {
        int page = 0;
        int band = 0;
        QImage image;  // the page's image, upright
        QSize size;    // the page as shown, in physical pixels
        bool in_view = false;
    };

    // The tasks use loader and scheduler: the scheduler, which waits for its
    // tasks when destroyed, must go before loader.
    ReadingLoader(const ImageLoader& loader, TaskScheduler& scheduler, QObject* parent = nullptr);
    // Drops the work: the results of tasks still running never arrive.
    ~ReadingLoader() override;

    // How the pages are scaled from now on (the preview mode's interpolation);
    // Bilinear unless set. What was asked for with another goes on with it
    // until asked for again (LoadPages(), ScaleBands()); a band scaled with
    // another never arrives.
    void SetInterpolation(Interpolation interpolation) { interpolation_ = interpolation; }
    Interpolation GetInterpolation() const { return interpolation_; }

    // Loads the pages of requests, nearest first: PageLoaded() follows for
    // each. Replaces what was asked for before: a page asked for again at
    // the same width goes on, at the priority asked for now if it has not
    // started; one no longer asked for is dropped, unless it is being read or
    // decoded already, which then finishes and arrives; one asked for at
    // another width, or with another interpolation since, is loaded again
    // (what it started as never arrives).
    void LoadPages(const QList<PageRequest>& requests);
    // Scales the bands of requests, nearest first: BandScaled() follows for
    // each. Replaces what was asked for before, as LoadPages() does.
    void ScaleBands(const QList<BandRequest>& requests);
    // Drops all the work: nothing arrives.
    void Cancel();
    // A page (a band) asked for has not arrived yet.
    bool IsLoading(int page) const { return pages_.contains(page); }
    bool IsScaling(int page, int band) const { return bands_.contains({page, band}); }

    // The band of image (upright) scaled as the page is shown at size, with
    // interpolation resolved for enlarging, with up to threads threads: the
    // pixels the whole page scaled has there (Resampler::ScalePart()). Null
    // for an interpolation that does not enlarge beforehand, a band not in
    // the page, or when memory runs out. Any thread; never throws.
    static QImage ScaleBand(const QImage& image, QSize size, int band, Interpolation interpolation,
                            int threads) noexcept;
    // Decodes data, the file read for page.path, into page, as LoadPages()
    // does on a decoding thread: decoded smaller when shown much narrower,
    // then scaled whole to width when shrunk, keeping only that; a width of
    // 0 (the original size, M14-01), whole and as it is. Any thread.
    static void DecodePage(const ImageLoader& loader, int width, QByteArray data, LoadedPage& page,
                           int threads, Interpolation interpolation);
    // How DecodePage() decodes a page shown width wide, with threads decoder
    // threads: what its memory is estimated for (docs/milestones/
    // M18.5-memory.md, 解碼的記憶體預算); scaled, it is smaller than decoded.
    static LoadOptions DecodeOptionsFor(int width, int threads);

signals:
    // A page LoadPages() asked for: scaled whole (LoadedPage::scaled, the
    // page as shown at the width asked for) without its image, or with its
    // image; or why it failed.
    void PageLoaded(int page, const tsuzuku::LoadedPage& loaded);
    // A band ScaleBands() asked for, of the page shown at size; null when
    // it could not be scaled (drawn from the page's image then).
    void BandScaled(int page, int band, QSize size, const QImage& image);

private:
    struct Receiver;
    // Work asked for: its tasks' token, whether they started, and what it is
    // for. Only the results of the work in the table arrive.
    struct Work {
        int id = 0;
        TaskTokenPtr token;
        std::shared_ptr<std::atomic<bool>> started;
        VfsPath path;  // pages
        int width = 0;
        QSize size;            // bands
        qint64 image_key = 0;  // bands: the page's image (QImage::cacheKey())
        Interpolation interpolation = Interpolation::Bilinear;
        bool in_view = false;
    };
    using BandKey = std::pair<int, int>;
    // Gets a page loaded, or failed, on the thread that loaded it.
    using Done = std::function<void(LoadedPage)>;

    void SubmitPage(const PageRequest& request);
    void SubmitBand(const BandRequest& request);
    // Calls call(loader) on the loader's thread, if it still exists. Any
    // thread; never throws.
    template <typename Call>
    static void Post(const std::shared_ptr<Receiver>& receiver, Call call) noexcept;
    // Hands a failure from an exception (null when it was not a
    // std::exception) to done. Never throws.
    static void Fail(const Done& done, const VfsPath& path, LoadError::Stage stage,
                     const std::exception* exception) noexcept;
    void OnPageLoaded(int page, int id, const LoadedPage& loaded);
    void OnBandScaled(int page, int band, int id, QSize size, const QImage& image);

    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::shared_ptr<Receiver> receiver_;
    QHash<int, Work> pages_;
    QHash<BandKey, Work> bands_;
    int last_id_ = 0;
    Interpolation interpolation_ = Interpolation::Bilinear;
};

}  // namespace tsuzuku
