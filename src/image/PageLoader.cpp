#include "image/PageLoader.h"

#include <QColorSpace>
#include <QElapsedTimer>
#include <QMutex>
#include <QSet>
#include <QThread>
#include <QTransform>

#include <algorithm>
#include <utility>

#include "diagnostics/LogCategories.h"
#include "image/Orientation.h"
#include "image/Resampler.h"

namespace tsuzuku {

namespace {

double Milliseconds(const QElapsedTimer& timer)
{
    return static_cast<double>(timer.nsecsElapsed()) / 1e6;
}

QString SizeText(QSize size)
{
    return QStringLiteral("%1x%2").arg(size.width()).arg(size.height());
}

QString RectText(const QRect& rect)
{
    return QStringLiteral("%1x%2 at %3,%4")
        .arg(rect.width())
        .arg(rect.height())
        .arg(rect.x())
        .arg(rect.y());
}

QString NameOf(Interpolation interpolation)
{
    switch (interpolation) {
        case Interpolation::Auto:
            return QStringLiteral("auto");
        case Interpolation::NearestNeighbor:
            return QStringLiteral("nearest neighbour");
        case Interpolation::Bilinear:
            return QStringLiteral("bilinear");
        case Interpolation::Bicubic:
            return QStringLiteral("bicubic");
        case Interpolation::Lanczos:
            return QStringLiteral("Lanczos");
    }
    return QString();
}

// The debug log of a page loaded: what it was, how it is shown, the times.
void LogPage(const char* what, const LoadedPage& page)
{
    if (!page.image) {
        return;  // a failure, logged by the image loader
    }
    QString shown = QStringLiteral("not scaled");
    if (page.IsScaledWhole()) {
        shown = QStringLiteral("scaled to %1 (%2)")
                    .arg(SizeText(page.scaled_size), NameOf(page.interpolation));
    } else if (!page.scaled.isNull()) {
        shown = QStringLiteral("scaled to %1, the part %2 (%3)")
                    .arg(SizeText(page.scaled_size), RectText(page.scaled_part),
                         NameOf(page.interpolation));
    }
    const QString times = QStringLiteral("read %1 ms, decode %2 ms, scale %3 ms")
                              .arg(page.read_ms, 0, 'f', 1)
                              .arg(page.decode_ms, 0, 'f', 1)
                              .arg(page.scale_ms, 0, 'f', 1);
    qCDebug(lcImage).noquote() << QStringLiteral("%1: %2 (%3, %4); %5")
                                      .arg(QLatin1String(what), page.path.ToDisplayString(),
                                           SizeText(page.size), shown, times);
}

}  // namespace

std::atomic<PageLoader::Scaler> PageLoader::scaler_{&PageLoader::TurnAndScale};

void KeepOnlyWhatIsDrawn(LoadedPage& page)
{
    if (page.IsScaledWhole() && page.image) {
        page.image->image = QImage();
    }
}

// Where the tasks hand their results: the loader, until it is destroyed.
struct PageLoader::Receiver {
    QMutex mutex;
    PageLoader* loader = nullptr;
};

PageLoader::PageLoader(const ImageLoader& loader, TaskScheduler& scheduler, QObject* parent)
    : QObject(parent),
      loader_(loader),
      scheduler_(scheduler),
      receiver_(std::make_shared<Receiver>())
{
    receiver_->loader = this;
}

PageLoader::~PageLoader()
{
    {
        const QMutexLocker lock(&receiver_->mutex);
        receiver_->loader = nullptr;
    }
    // Nothing to tell while going (LoadingChanged()): what listens may be
    // going too, as the panel that owns it.
    blockSignals(true);
    Cancel();
}

int PageLoader::Clamped(int slot)
{
    return std::clamp(slot, 0, kSlots - 1);
}

void PageLoader::Load(const VfsPath& path, const PageGeometry& geometry, int slot)
{
    slot = Clamped(slot);
    DropLoad(slot);
    DropScale(slot);
    Slot& state = slots_[slot];
    state.loading = true;
    const auto preloading = preloads_.find(path);
    if (preloading != preloads_.end()) {
        if (preloading->progress->decoding.load() &&
            SameFit(preloading->geometry, preloading->slot, geometry, slot) &&
            preloading->interpolation == interpolation_) {
            // Being decoded: it arrives as the page, with its whole image.
            preloading->progress->keep_whole = true;
            state.awaited = path;
            state.awaited_geometry = geometry;
            ReportLoading();
            return;
        }
        // Not decoded yet, its decoding would wait behind the other pages
        // preloaded; or for another size. Loaded first instead.
        preloading->token->Cancel();
        preloads_.erase(preloading);
    }
    const int generation = state.load_generation;
    auto token = std::make_shared<TaskToken>();
    state.load_token = token;
    Submit(TaskScheduler::Priority::Current, token, path, geometry, slot, interpolation_,
           Scaling::AsShown, GetDecoderThreads(), nullptr,
           [receiver = receiver_, slot, generation](LoadedPage page) {
               Post(receiver, [slot, generation, page = std::move(page)](PageLoader* loader) {
                   loader->OnLoaded(slot, generation, page, false);
               });
           });
    ReportLoading();
}

void PageLoader::Deliver(const LoadedPage& page, const PageGeometry& geometry, int slot)
{
    slot = Clamped(slot);
    DropLoad(slot);
    DropScale(slot);
    slots_[slot].loading = true;
    const int generation = slots_[slot].load_generation;
    ReportLoading();
    if (NeedsScaling(page, geometry, slot, interpolation_)) {
        FinishWithScaling(slot, generation, page, geometry, true);
        return;
    }
    // From the event loop, as a page loaded arrives: dropped as it is when
    // another is asked for first, and dropped with the loader.
    QMetaObject::invokeMethod(
        this, [this, slot, generation, page] { OnLoaded(slot, generation, page, true); },
        Qt::QueuedConnection);
}

void PageLoader::LoadOriginal(const VfsPath& path, std::optional<QSize> shown_within, int slot,
                              bool leave_cloud_only)
{
    slot = Clamped(slot);
    DropOriginal(slot);
    const int generation = slots_[slot].original_generation;
    auto token = std::make_shared<TaskToken>();
    slots_[slot].original_token = token;
    // Fitted in a viewport of shown_within, decoded smaller when it is much
    // smaller; without a viewport, whole. Not scaled.
    PageGeometry fitted;
    if (shown_within) {
        fitted.SetViewport(*shown_within, 1.0);
    }
    Submit(
        TaskScheduler::Priority::Current, token, path, fitted, 0, interpolation_, Scaling::None,
        GetDecoderThreads(), nullptr,
        [receiver = receiver_, slot, generation](LoadedPage page) {
            Post(receiver, [slot, generation, page = std::move(page)](PageLoader* loader) {
                loader->OnOriginal(slot, generation, page);
            });
        },
        leave_cloud_only);
}

void PageLoader::Scale(const QImage& image, int quarter_turns, QSize size, qreal device_pixel_ratio,
                       const QRect& part, Interpolation interpolation, int slot)
{
    slot = Clamped(slot);
    DropScale(slot);
    const int generation = slots_[slot].scale_generation;
    auto token = std::make_shared<TaskToken>();
    slots_[slot].scale_token = token;
    scheduler_.Submit(
        TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
        [receiver = receiver_, slot, generation, image, quarter_turns, size, device_pixel_ratio,
         part, interpolation](const TaskToken& scaling) {
            if (scaling.IsCancelled()) {
                return;
            }
            QElapsedTimer timer;
            timer.start();
            // Null when memory ran out: the page stays drawn from the image.
            QImage scaled =
                ScaleSafely(image, quarter_turns, size, part, interpolation, GetDecoderThreads());
            // Here, not on the main thread, where it would copy the image.
            scaled.setDevicePixelRatio(device_pixel_ratio);
            const double ms = Milliseconds(timer);
            const QRect scaled_part = part.isNull() ? QRect(QPoint(0, 0), size) : part;
            Post(receiver, [slot, generation, scaled = std::move(scaled), quarter_turns, size, ms,
                            scaled_part, interpolation](PageLoader* loader) {
                loader->OnScaled(slot, generation, scaled, quarter_turns, size, ms, scaled_part,
                                 interpolation);
            });
        },
        token);
}

void PageLoader::Cancel()
{
    for (int slot = 0; slot < kSlots; ++slot) {
        DropLoad(slot);  // first: no page is waited for then
        DropOriginal(slot);
        DropScale(slot);
    }
    CancelPreloads();
    ReportLoading();
}

void PageLoader::CancelLoad(int slot)
{
    slot = Clamped(slot);
    DropLoad(slot);
    DropScale(slot);
    ReportLoading();
}

void PageLoader::ReportLoading()
{
    if (IsLoading() != loading_told_) {
        loading_told_ = IsLoading();
        emit LoadingChanged();
    }
}

void PageLoader::CancelScale()
{
    for (int slot = 0; slot < kSlots; ++slot) {
        DropScale(slot);
    }
}

void PageLoader::CancelScale(int slot)
{
    DropScale(Clamped(slot));
}

void PageLoader::CancelOriginal()
{
    for (int slot = 0; slot < kSlots; ++slot) {
        DropOriginal(slot);
    }
}

void PageLoader::CancelOriginal(int slot)
{
    DropOriginal(Clamped(slot));
}

bool PageLoader::IsLoading() const
{
    return std::any_of(slots_.cbegin(), slots_.cend(),
                       [](const Slot& slot) { return slot.loading; });
}

bool PageLoader::IsLoading(int slot) const
{
    return slots_[Clamped(slot)].loading;
}

bool PageLoader::IsLoadingOriginal() const
{
    return std::any_of(slots_.cbegin(), slots_.cend(),
                       [](const Slot& slot) { return slot.original_token != nullptr; });
}

bool PageLoader::IsLoadingOriginal(int slot) const
{
    return slots_[Clamped(slot)].original_token != nullptr;
}

void PageLoader::Preload(const QList<VfsPath>& paths, const PageGeometry& geometry)
{
    QList<PreloadPage> pages;
    pages.reserve(paths.size());
    for (const VfsPath& path : paths) {
        pages.append(PreloadPage{path, geometry, 0});
    }
    Preload(pages);
}

void PageLoader::Preload(const QList<PreloadPage>& pages)
{
    QHash<VfsPath, const PreloadPage*> wanted;
    for (const PreloadPage& page : pages) {
        wanted.insert(page.path, &page);
    }
    for (auto it = preloads_.begin(); it != preloads_.end();) {
        // Being read or decoded, it finishes unless it is wanted at another
        // size; awaited by Load(), it finishes as it is. Waiting, it goes, to
        // be queued again below if it is still wanted.
        const PreloadPage* page = wanted.value(it.key(), nullptr);
        const bool again =
            page != nullptr && (!SameFit(it->geometry, it->slot, page->geometry, page->slot) ||
                                it->interpolation != interpolation_);
        const bool keep = IsAwaited(it.key()) || (it->progress->reading.load() && !again);
        if (keep) {
            ++it;
        } else {
            it->token->Cancel();
            it = preloads_.erase(it);
        }
    }
    for (const PreloadPage& page : pages) {
        if (!preloads_.contains(page.path)) {
            StartPreload(page.path, page.geometry, Clamped(page.slot));
        }
    }
}

QImage PageLoader::TurnAndScale(const QImage& image, int quarter_turns, QSize size,
                                const QRect& part, Interpolation interpolation, int threads)
{
    const int turns = (quarter_turns % 4 + 4) % 4;
    // Scaled before it is turned: turning the smaller image is quicker. A
    // part of the turned page is a part of the upright one turned.
    const QSize upright = PageGeometry::Rotated(size, turns);
    QImage result =
        part.isNull() || part == QRect(QPoint(0, 0), size)
            ? Resampler::Scale(image, upright, interpolation, threads)
            : Resampler::ScalePart(image, upright, PageGeometry::Rotated(part, size, -turns),
                                   interpolation, threads);
    if (turns != 0 && !result.isNull()) {
        result = result.transformed(QTransform().rotate(90.0 * turns));
    }
    if (!result.isNull()) {
        result.setColorSpace(image.colorSpace());
    }
    return result;
}

QImage PageLoader::ScaleSafely(const QImage& image, int quarter_turns, QSize size,
                               const QRect& part, Interpolation interpolation, int threads) noexcept
{
    try {
        return scaler_.load()(image, quarter_turns, size, part, interpolation, threads);
    } catch (...) {
        return QImage();
    }
}

void PageLoader::ScaleAsShown(const QImage& image, const PageGeometry& shown, int slot,
                              Interpolation interpolation, int threads, Scaling scaling,
                              LoadedPage& page)
{
    if (scaling == Scaling::None) {
        return;
    }
    const QSize size = shown.GetSlotScaledSize(slot);
    const double scale = shown.GetSlotScale(slot);
    const bool shrinking = scale < 1.0;
    const bool enlarging = scale > 1.0 && Resampler::EnlargesBeforehand(interpolation) &&
                           size != PageGeometry::Rotated(page.size, shown.GetRotation());
    if (!shrinking && !enlarging) {
        return;  // drawn from the image
    }
    const QRect whole(QPoint(0, 0), size);
    QRect part = whole;
    if (enlarging) {
        part = shown.GetSlotPartInView(slot, kPartMargin);
        if (part.isEmpty() || (part != whole && scaling == Scaling::WholeOnly)) {
            return;  // preloaded beyond the view: its whole image stays
        }
    }
    // The direction is the scale shown, not the size of image, which may be
    // decoded smaller by a pixel less than shown (WebP rounds down): what
    // the page says it was scaled with (code review).
    const Interpolation used = Resampler::Resolve(interpolation, shrinking);
    QElapsedTimer timer;
    timer.start();
    // Null when memory ran out, thrown or not: drawn from the whole image
    // then, not failed (M7-R3).
    page.scaled = ScaleSafely(image, shown.GetRotation(), size, part == whole ? QRect() : part,
                              used, threads);
    // For the screen, here: setting it on the main thread would copy it.
    page.scaled.setDevicePixelRatio(shown.GetDevicePixelRatio());
    page.scaled_size = size;
    page.scaled_part = part;
    page.scaled_turns = shown.GetRotation();
    page.interpolation = used;
    page.scale_ms = Milliseconds(timer);
    if (page.scaled.isNull()) {
        qCWarning(lcImage).noquote()
            << QStringLiteral(
                   "Could not scale %1 to %2 (out of memory): drawn from the whole image")
                   .arg(page.path.ToDisplayString(), SizeText(size));
    }
}

bool PageLoader::NeedsScaling(const LoadedPage& page, const PageGeometry& geometry, int slot,
                              Interpolation interpolation)
{
    if (!page.image || page.size.isEmpty() || page.image->image.size() != page.size ||
        geometry.GetViewport().isEmpty()) {
        return false;  // failed, without its whole image, or the view not known
    }
    const PageGeometry shown = ShownAs(geometry, slot, page.size);
    slot = SlotIn(shown, slot);
    const QSize size = shown.GetSlotScaledSize(slot);
    const double scale = shown.GetSlotScale(slot);
    const bool shrinking = scale < 1.0;
    const bool enlarging =
        scale > 1.0 && Resampler::EnlargesBeforehand(interpolation) && size != page.size;
    if (!shrinking && !enlarging) {
        return false;  // drawn from its image
    }
    const QRect needed = shrinking ? QRect(QPoint(0, 0), size) : shown.GetSlotPartInView(slot, 0.0);
    const bool scaled_already =
        !page.scaled.isNull() && page.scaled_size == size &&
        page.scaled_turns == shown.GetRotation() &&
        page.interpolation == Resampler::Resolve(interpolation, shrinking) &&
        page.scaled_part.contains(needed);
    return !needed.isEmpty() && !scaled_already;
}

void PageLoader::FinishWithScaling(int slot, int generation, const LoadedPage& page,
                                   const PageGeometry& geometry, bool delivered)
{
    auto token = std::make_shared<TaskToken>();
    slots_[slot].load_token = token;
    scheduler_.Submit(
        TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
        [receiver = receiver_, slot, generation, page = LoadedPage(page), geometry,
         interpolation = interpolation_, delivered](const TaskToken& scaling) mutable {
            if (scaling.IsCancelled()) {
                return;
            }
            // Whatever happens, the page arrives: drawn from its image when it
            // could not be scaled, not left loading (code review).
            try {
                const PageGeometry shown = ShownAs(geometry, slot, page.size);
                const QImage whole = page.image->image;
                ScaleAsShown(whole, shown, SlotIn(shown, slot), interpolation, GetDecoderThreads(),
                             Scaling::AsShown, page);
                LogPage("Page scaled before it is shown", page);
            } catch (...) {
                page.scaled = QImage();
            }
            Post(receiver,
                 [slot, generation, page = std::move(page), delivered](PageLoader* loader) {
                     loader->OnLoaded(slot, generation, page, delivered);
                 });
        },
        token);
}

void PageLoader::SetScaler(Scaler scaler)
{
    scaler_ = scaler != nullptr ? scaler : &TurnAndScale;
}

bool PageLoader::SameFit(const PageGeometry& a, int slot_a, const PageGeometry& b, int slot_b)
{
    if (a.GetViewport() != b.GetViewport() ||
        !qFuzzyCompare(a.GetDevicePixelRatio(), b.GetDevicePixelRatio()) ||
        a.GetDisplayMode() != b.GetDisplayMode()) {
        return false;
    }
    // Alone, or beside a page of the same size (the blank page is as large
    // as the page itself).
    const bool double_a = a.GetSlotCount() == 2;
    if (double_a != (b.GetSlotCount() == 2)) {
        return false;
    }
    return !double_a ||
           a.GetSlotImageSize(1 - SlotIn(a, slot_a)) == b.GetSlotImageSize(1 - SlotIn(b, slot_b));
}

PageGeometry PageLoader::ShownAs(const PageGeometry& geometry, int slot, QSize size)
{
    PageGeometry shown = geometry;
    if (geometry.GetSlotCount() < 2) {
        shown.SetPage(size);
        return shown;
    }
    QList<QSize> sizes{geometry.GetSlotImageSize(0), geometry.GetSlotImageSize(1)};
    sizes[SlotIn(geometry, slot)] = size;
    shown.SetPages(sizes);
    return shown;
}

int PageLoader::SlotIn(const PageGeometry& shown, int slot)
{
    return slot >= 0 && slot < shown.GetSlotCount() ? slot : 0;
}

int PageLoader::GetDecoderThreads()
{
    return std::clamp(QThread::idealThreadCount(), 1, kMaxDecoderThreads);
}

std::optional<QSize> PageLoader::ShownWithin(const PageGeometry& geometry)
{
    // In physical pixels, rounded as the page is scaled; unbounded along the
    // side the display mode does not fit.
    constexpr int kUnbounded = 1 << 20;
    const QSize viewport = geometry.GetPhysicalViewport().toSize();
    if (viewport.isEmpty()) {
        return std::nullopt;  // not shown yet: whole
    }
    switch (geometry.GetDisplayMode()) {
        case DisplayMode::FitWindow:
            return viewport;
        case DisplayMode::FitWidth:
            return QSize(viewport.width(), kUnbounded);
        case DisplayMode::FitHeight:
            return QSize(kUnbounded, viewport.height());
        case DisplayMode::OriginalSize:
        case DisplayMode::CustomScale:
            break;
    }
    return std::nullopt;
}

LoadOptions PageLoader::DecodeOptionsFor(const PageGeometry& geometry, int threads)
{
    LoadOptions options;
    options.threads = threads;
    // Shown much smaller than it is, JPEG and WebP decode smaller (縮小解碼).
    options.shown_within = ShownWithin(geometry);
    // A page alone, wider than high, in a viewport higher than wide, turned
    // a quarter by auto-rotate (PageGeometry::SetAutoRotation()): which
    // pages, the decoder tells once it reads their sizes (code review: they
    // were decoded smaller for the viewport as it is, then enlarged).
    const QSize viewport = geometry.GetViewport();
    options.wide_turned = geometry.GetAutoRotation() != AutoRotation::None &&
                          geometry.GetSlotCount() < 2 && viewport.height() > viewport.width();
    return options;
}

void PageLoader::DecodeAndScale(const ImageLoader& loader, const PageGeometry& geometry,
                                QByteArray data, LoadedPage& page, int threads,
                                Interpolation interpolation, Scaling scaling, int slot)
{
    LoadError error;
    std::optional<LoadedImage> image =
        loader.Decode(page.path, data, DecodeOptionsFor(geometry, threads), &error);
    if (image && image->frame_count >= 2) {
        image->file = data;  // to play it from (M12-R5)
    }
    data.clear();  // no longer needed while scaling
    if (!image) {
        page.error = std::move(error);
        return;
    }
    page.decode_ms = image->decode_ms;
    // The size of the whole image, also when it was decoded smaller.
    page.size = OrientedSize(image->stored_size, image->orientation);
    const PageGeometry shown = ShownAs(geometry, slot, page.size);
    ScaleAsShown(image->image, shown, SlotIn(shown, slot), interpolation, threads, scaling, page);
    page.image = std::move(image);
}

void PageLoader::Submit(TaskScheduler::Priority priority, const TaskTokenPtr& token,
                        const VfsPath& path, const PageGeometry& geometry, int slot,
                        Interpolation interpolation, Scaling scaling, int threads,
                        std::shared_ptr<Progress> progress, Done done, bool leave_cloud_only)
{
    // The tasks hold what they use, not the loader, which may go first. Any
    // exception ends the loading as a failure, so that the page does not stay
    // loading.
    scheduler_.Submit(
        TaskScheduler::Lane::Read, priority,
        [&loader = loader_, &scheduler = scheduler_, priority, token, path, geometry, slot,
         interpolation, scaling, threads, progress = std::move(progress), done = std::move(done),
         leave_cloud_only](const TaskToken& reading) {
            if (reading.IsCancelled()) {
                return;
            }
            if (progress) {
                progress->reading = true;
            }
            try {
                LoadedPage page;
                page.path = path;
                // Asked here, on the reading thread: attributes only.
                if (leave_cloud_only && loader.IsOnlyInTheCloud(path)) {
                    page.only_in_the_cloud = true;
                    done(std::move(page));
                    return;
                }
                QElapsedTimer timer;
                timer.start();
                LoadError error;
                std::optional<QByteArray> data = loader.Read(path, &error);
                page.read_ms = Milliseconds(timer);
                if (!data) {
                    page.error = std::move(error);
                    done(std::move(page));
                    return;
                }
                if (reading.IsCancelled()) {
                    return;
                }
                // Decoding on a decoding thread: this one reads the next
                // file. It waits there until the decoding memory budget has
                // room for it (docs/milestones/M18.5-memory.md).
                const TaskScheduler::Memory memory{
                    loader.EstimateMemory(*data, DecodeOptionsFor(geometry, threads)),
                    data->size()};
                scheduler.Submit(
                    TaskScheduler::Lane::Decode, priority,
                    [&loader, path, geometry, slot, interpolation, scaling, threads, progress, done,
                     data = std::move(*data),
                     page = std::move(page)](const TaskToken& decoding) mutable {
                        if (decoding.IsCancelled()) {
                            return;
                        }
                        if (progress) {
                            progress->decoding = true;
                        }
                        try {
                            DecodeAndScale(loader, geometry, std::move(data), page, threads,
                                           interpolation, scaling, slot);
                        } catch (const std::exception& exception) {
                            Fail(done, path, LoadError::Stage::Decode, &exception);
                            return;
                        } catch (...) {
                            Fail(done, path, LoadError::Stage::Decode, nullptr);
                            return;
                        }
                        if (!decoding.IsCancelled()) {
                            done(std::move(page));
                        }
                    },
                    token, memory);
            } catch (const std::exception& exception) {
                Fail(done, path, LoadError::Stage::Read, &exception);
            } catch (...) {
                Fail(done, path, LoadError::Stage::Read, nullptr);
            }
        },
        token);
}

void PageLoader::Fail(const Done& done, const VfsPath& path, LoadError::Stage stage,
                      const std::exception* exception) noexcept
{
    try {
        LoadedPage page;
        page.path = path;
        page.error = ImageLoader::Unexpected(path, stage, exception);
        done(std::move(page));
    } catch (...) {
        // Nothing more can be done: the page stays loading.
    }
}

template <typename Call>
void PageLoader::Post(const std::shared_ptr<Receiver>& receiver, Call call) noexcept
{
    try {
        // Locked while queuing: the loader cannot be destroyed in between, and
        // a call queued to it is dropped if it is destroyed before it runs.
        const QMutexLocker lock(&receiver->mutex);
        PageLoader* loader = receiver->loader;
        if (loader == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(
            loader, [loader, call = std::move(call)]() mutable { call(loader); },
            Qt::QueuedConnection);
    } catch (...) {
        // Nothing more can be done: the result is lost.
    }
}

void PageLoader::StartPreload(const VfsPath& path, const PageGeometry& geometry, int slot)
{
    Preloading preloading;
    preloading.id = ++last_preload_id_;
    preloading.token = std::make_shared<TaskToken>();
    preloading.progress = std::make_shared<Progress>();
    preloading.geometry = geometry;
    preloading.slot = slot;
    preloading.interpolation = interpolation_;
    // One decoder thread: the pages preloaded decode several at once, and
    // more would slow the page shown down. A page enlarged beyond the view
    // keeps its whole image: its part in view is scaled once it is shown.
    Submit(TaskScheduler::Priority::Preload, preloading.token, path, geometry, slot, interpolation_,
           Scaling::WholeOnly, 1, preloading.progress,
           [receiver = receiver_, id = preloading.id,
            progress = preloading.progress](LoadedPage page) {
               // Here, on the decoding thread, its whole image goes (方案 B),
               // unless it is to be the page shown.
               if (!progress->keep_whole) {
                   KeepOnlyWhatIsDrawn(page);
               }
               Post(receiver, [id, page = std::move(page)](PageLoader* loader) {
                   loader->OnPreloaded(id, page);
               });
           });
    preloads_.insert(path, std::move(preloading));
}

bool PageLoader::IsAwaited(const VfsPath& path) const
{
    return std::any_of(slots_.cbegin(), slots_.cend(), [&path](const Slot& slot) {
        return !slot.awaited.host.isEmpty() && slot.awaited == path;
    });
}

void PageLoader::OnLoaded(int slot, int generation, const LoadedPage& page, bool delivered)
{
    Slot& state = slots_[slot];
    if (generation != state.load_generation) {
        return;  // dropped after it had passed its last check
    }
    state.load_token.reset();
    state.loading = false;
    if (!delivered) {
        LogPage("Page loaded", page);
    }
    emit PageLoaded(page, slot);
    ReportLoading();  // what is shown with it is asked for first
}

void PageLoader::OnPreloaded(int id, const LoadedPage& page)
{
    const auto preloading = preloads_.find(page.path);
    if (preloading == preloads_.end() || preloading->id != id) {
        return;  // dropped, or asked for again
    }
    preloads_.erase(preloading);
    for (int slot = 0; slot < kSlots; ++slot) {
        Slot& state = slots_[slot];
        if (state.awaited.host.isEmpty() || page.path != state.awaited) {
            continue;
        }
        // Load() asked for it meanwhile.
        state.awaited = VfsPath();
        LogPage("Page loaded (preloaded)", page);
        if (NeedsScaling(page, state.awaited_geometry, slot, interpolation_)) {
            FinishWithScaling(slot, state.load_generation, page, state.awaited_geometry, true);
            return;
        }
        state.loading = false;
        emit PageLoaded(page, slot);
        ReportLoading();
        return;
    }
    LogPage("Page preloaded", page);
    emit PagePreloaded(page);
}

void PageLoader::OnOriginal(int slot, int generation, const LoadedPage& page)
{
    if (generation != slots_[slot].original_generation) {
        return;
    }
    slots_[slot].original_token.reset();
    LogPage("Whole image loaded", page);
    emit OriginalLoaded(page, slot);
}

void PageLoader::OnScaled(int slot, int generation, const QImage& image, int quarter_turns,
                          QSize size, double ms, const QRect& part, Interpolation interpolation)
{
    if (generation != slots_[slot].scale_generation) {
        return;
    }
    slots_[slot].scale_token.reset();
    if (image.isNull()) {
        qCWarning(lcImage).noquote()
            << QStringLiteral(
                   "Could not scale the page to %1 (out of memory): drawn from the "
                   "whole image")
                   .arg(SizeText(size));
    } else {
        const QString what =
            part == QRect(QPoint(0, 0), size)
                ? SizeText(size)
                : QStringLiteral("%1, the part %2").arg(SizeText(size), RectText(part));
        qCDebug(lcImage).noquote() << QStringLiteral("Page scaled to %1 (%2) in %3 ms")
                                          .arg(what, NameOf(interpolation))
                                          .arg(ms, 0, 'f', 1);
    }
    emit PageScaled(image, quarter_turns, size, ms, part, slot);
}

void PageLoader::DropLoad(int slot)
{
    Slot& state = slots_[slot];
    if (state.load_token) {
        state.load_token->Cancel();
        state.load_token.reset();
    }
    ++state.load_generation;
    state.loading = false;
    state.awaited = VfsPath();  // preloaded as the others, and kept
}

void PageLoader::DropOriginal(int slot)
{
    Slot& state = slots_[slot];
    if (state.original_token) {
        state.original_token->Cancel();
        state.original_token.reset();
    }
    ++state.original_generation;
}

void PageLoader::DropScale(int slot)
{
    Slot& state = slots_[slot];
    if (state.scale_token) {
        state.scale_token->Cancel();
        state.scale_token.reset();
    }
    ++state.scale_generation;
}

void PageLoader::CancelPreloads()
{
    for (auto it = preloads_.begin(); it != preloads_.end();) {
        if (IsAwaited(it.key())) {
            ++it;  // Load() waits for it
        } else {
            it->token->Cancel();
            it = preloads_.erase(it);
        }
    }
}

}  // namespace tsuzuku
