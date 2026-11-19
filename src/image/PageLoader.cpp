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

// The debug log of a page loaded: what it was, how it is shown, the times.
void LogPage(const char* what, const LoadedPage& page)
{
    if (!page.image) {
        return;  // a failure, logged by the image loader
    }
    const QString shown = page.scaled.isNull()
                              ? QStringLiteral("not scaled")
                              : QStringLiteral("scaled to %1").arg(SizeText(page.scaled.size()));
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
    if (!page.scaled.isNull() && page.image) {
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
    Cancel();
}

void PageLoader::Load(const VfsPath& path, const PageGeometry& geometry)
{
    DropLoad();
    DropScale();
    loading_ = true;
    const auto preloading = preloads_.find(path);
    if (preloading != preloads_.end()) {
        if (preloading->progress->decoding.load() && SameFit(preloading->geometry, geometry)) {
            // Being decoded: it arrives as the page, with its whole image.
            preloading->progress->keep_whole = true;
            awaited_ = path;
            return;
        }
        // Not decoded yet, its decoding would wait behind the other pages
        // preloaded; or for another size. Loaded first instead.
        preloading->token->Cancel();
        preloads_.erase(preloading);
    }
    const int generation = load_generation_;
    auto token = std::make_shared<TaskToken>();
    load_token_ = token;
    Submit(TaskScheduler::Priority::Current, token, path, geometry, GetDecoderThreads(), nullptr,
           [receiver = receiver_, generation](LoadedPage page) {
               Post(receiver, [generation, page = std::move(page)](PageLoader* loader) {
                   loader->OnLoaded(generation, page, false);
               });
           });
}

void PageLoader::Deliver(const LoadedPage& page)
{
    DropLoad();
    DropScale();
    loading_ = true;
    const int generation = load_generation_;
    // From the event loop, as a page loaded arrives: dropped as it is when
    // another is asked for first, and dropped with the loader.
    QMetaObject::invokeMethod(
        this, [this, generation, page] { OnLoaded(generation, page, true); }, Qt::QueuedConnection);
}

void PageLoader::LoadOriginal(const VfsPath& path)
{
    DropOriginal();
    const int generation = original_generation_;
    auto token = std::make_shared<TaskToken>();
    original_token_ = token;
    // Without a viewport, the page is not scaled.
    Submit(TaskScheduler::Priority::Current, token, path, PageGeometry(), GetDecoderThreads(),
           nullptr, [receiver = receiver_, generation](LoadedPage page) {
               Post(receiver, [generation, page = std::move(page)](PageLoader* loader) {
                   loader->OnOriginal(generation, page);
               });
           });
}

void PageLoader::Scale(const QImage& image, int quarter_turns, QSize size, qreal device_pixel_ratio)
{
    DropScale();
    const int generation = scale_generation_;
    auto token = std::make_shared<TaskToken>();
    scale_token_ = token;
    scheduler_.Submit(
        TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
        [receiver = receiver_, generation, image, quarter_turns, size,
         device_pixel_ratio](const TaskToken& scaling) {
            if (scaling.IsCancelled()) {
                return;
            }
            QElapsedTimer timer;
            timer.start();
            // Null when memory ran out: the page stays drawn from the image.
            QImage scaled = ScaleSafely(image, quarter_turns, size);
            // Here, not on the main thread, where it would copy the image.
            scaled.setDevicePixelRatio(device_pixel_ratio);
            const double ms = Milliseconds(timer);
            Post(receiver, [generation, scaled = std::move(scaled), quarter_turns, size,
                            ms](PageLoader* loader) {
                loader->OnScaled(generation, scaled, quarter_turns, size, ms);
            });
        },
        token);
}

void PageLoader::Cancel()
{
    DropLoad();  // first: no page is waited for then
    DropOriginal();
    DropScale();
    CancelPreloads();
}

void PageLoader::CancelScale()
{
    DropScale();
}

void PageLoader::CancelOriginal()
{
    DropOriginal();
}

void PageLoader::Preload(const QList<VfsPath>& paths, const PageGeometry& geometry)
{
    const QSet<VfsPath> wanted(paths.begin(), paths.end());
    for (auto it = preloads_.begin(); it != preloads_.end();) {
        // Being read or decoded, it finishes unless it is wanted at another
        // size; awaited by Load(), it finishes as it is. Waiting, it goes, to
        // be queued again below if it is still wanted.
        const bool again = wanted.contains(it.key()) && !SameFit(it->geometry, geometry);
        const bool keep = it.key() == awaited_ || (it->progress->reading.load() && !again);
        if (keep) {
            ++it;
        } else {
            it->token->Cancel();
            it = preloads_.erase(it);
        }
    }
    for (const VfsPath& path : paths) {
        if (!preloads_.contains(path)) {
            StartPreload(path, geometry);
        }
    }
}

QImage PageLoader::TurnAndScale(const QImage& image, int quarter_turns, QSize size)
{
    const int turns = (quarter_turns % 4 + 4) % 4;
    // Scaled before it is turned: turning the smaller image is quicker.
    QImage result = image.scaled(PageGeometry::Rotated(size, turns), Qt::IgnoreAspectRatio,
                                 Qt::SmoothTransformation);
    if (turns != 0 && !result.isNull()) {
        result = result.transformed(QTransform().rotate(90.0 * turns));
    }
    if (!result.isNull()) {
        result.setColorSpace(image.colorSpace());
    }
    return result;
}

QImage PageLoader::ScaleSafely(const QImage& image, int quarter_turns, QSize size) noexcept
{
    try {
        return scaler_.load()(image, quarter_turns, size);
    } catch (...) {
        return QImage();
    }
}

void PageLoader::SetScaler(Scaler scaler)
{
    scaler_ = scaler != nullptr ? scaler : &TurnAndScale;
}

bool PageLoader::SameFit(const PageGeometry& a, const PageGeometry& b)
{
    return a.GetViewport() == b.GetViewport() &&
           qFuzzyCompare(a.GetDevicePixelRatio(), b.GetDevicePixelRatio()) &&
           a.GetDisplayMode() == b.GetDisplayMode();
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
            break;
    }
    return std::nullopt;
}

void PageLoader::DecodeAndScale(const ImageLoader& loader, const PageGeometry& geometry,
                                QByteArray data, LoadedPage& page, int threads)
{
    LoadOptions options;
    options.threads = threads;
    // Shown much smaller than it is, JPEG and WebP decode smaller (縮小解碼).
    options.shown_within = ShownWithin(geometry);
    LoadError error;
    std::optional<LoadedImage> image = loader.Decode(page.path, data, options, &error);
    data.clear();  // no longer needed while scaling
    if (!image) {
        page.error = std::move(error);
        return;
    }
    page.decode_ms = image->decode_ms;
    // The size of the whole image, also when it was decoded smaller.
    page.size = OrientedSize(image->stored_size, image->orientation);
    PageGeometry shown = geometry;
    shown.SetPage(page.size);
    if (shown.GetScale() < 1.0) {
        QElapsedTimer timer;
        timer.start();
        // Null when memory ran out, thrown or not: drawn from the whole image
        // then, not failed (M7-R3).
        page.scaled = ScaleSafely(image->image, 0, shown.GetScaledSize());
        // For the screen, here: setting it on the main thread would copy it.
        page.scaled.setDevicePixelRatio(geometry.GetDevicePixelRatio());
        page.scale_ms = Milliseconds(timer);
        if (page.scaled.isNull()) {
            qCWarning(lcImage).noquote()
                << QStringLiteral(
                       "Could not scale %1 down to %2 (out of memory): drawn from "
                       "the whole image")
                       .arg(page.path.ToDisplayString(), SizeText(shown.GetScaledSize()));
        }
    }
    page.image = std::move(image);
}

void PageLoader::Submit(TaskScheduler::Priority priority, const TaskTokenPtr& token,
                        const VfsPath& path, const PageGeometry& geometry, int threads,
                        std::shared_ptr<Progress> progress, Done done)
{
    // The tasks hold what they use, not the loader, which may go first. Any
    // exception ends the loading as a failure, so that the page does not stay
    // loading.
    scheduler_.Submit(
        TaskScheduler::Lane::Read, priority,
        [&loader = loader_, &scheduler = scheduler_, priority, token, path, geometry, threads,
         progress = std::move(progress), done = std::move(done)](const TaskToken& reading) {
            if (reading.IsCancelled()) {
                return;
            }
            if (progress) {
                progress->reading = true;
            }
            try {
                LoadedPage page;
                page.path = path;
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
                // Decoding on a decoding thread: this one reads the next file.
                scheduler.Submit(
                    TaskScheduler::Lane::Decode, priority,
                    [&loader, path, geometry, threads, progress, done, data = std::move(*data),
                     page = std::move(page)](const TaskToken& decoding) mutable {
                        if (decoding.IsCancelled()) {
                            return;
                        }
                        if (progress) {
                            progress->decoding = true;
                        }
                        try {
                            DecodeAndScale(loader, geometry, std::move(data), page, threads);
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
                    token);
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

void PageLoader::StartPreload(const VfsPath& path, const PageGeometry& geometry)
{
    Preloading preloading;
    preloading.id = ++last_preload_id_;
    preloading.token = std::make_shared<TaskToken>();
    preloading.progress = std::make_shared<Progress>();
    preloading.geometry = geometry;
    // One decoder thread: the pages preloaded decode several at once, and
    // more would slow the page shown down.
    Submit(TaskScheduler::Priority::Preload, preloading.token, path, geometry, 1,
           preloading.progress,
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

void PageLoader::OnLoaded(int generation, const LoadedPage& page, bool delivered)
{
    if (generation != load_generation_) {
        return;  // dropped after it had passed its last check
    }
    load_token_.reset();
    loading_ = false;
    if (!delivered) {
        LogPage("Page loaded", page);
    }
    emit PageLoaded(page);
}

void PageLoader::OnPreloaded(int id, const LoadedPage& page)
{
    const auto preloading = preloads_.find(page.path);
    if (preloading == preloads_.end() || preloading->id != id) {
        return;  // dropped, or asked for again
    }
    preloads_.erase(preloading);
    if (!awaited_.host.isEmpty() && page.path == awaited_) {
        // Load() asked for it meanwhile.
        awaited_ = VfsPath();
        loading_ = false;
        LogPage("Page loaded (preloaded)", page);
        emit PageLoaded(page);
        return;
    }
    LogPage("Page preloaded", page);
    emit PagePreloaded(page);
}

void PageLoader::OnOriginal(int generation, const LoadedPage& page)
{
    if (generation != original_generation_) {
        return;
    }
    original_token_.reset();
    LogPage("Whole image loaded", page);
    emit OriginalLoaded(page);
}

void PageLoader::OnScaled(int generation, const QImage& image, int quarter_turns, QSize size,
                          double ms)
{
    if (generation != scale_generation_) {
        return;
    }
    scale_token_.reset();
    if (image.isNull()) {
        qCWarning(lcImage).noquote()
            << QStringLiteral(
                   "Could not scale the page to %1 (out of memory): drawn from the "
                   "whole image")
                   .arg(SizeText(size));
    } else {
        qCDebug(lcImage).noquote()
            << QStringLiteral("Page scaled to %1 in %2 ms").arg(SizeText(size)).arg(ms, 0, 'f', 1);
    }
    emit PageScaled(image, quarter_turns, size, ms);
}

void PageLoader::DropLoad()
{
    if (load_token_) {
        load_token_->Cancel();
        load_token_.reset();
    }
    ++load_generation_;
    loading_ = false;
    awaited_ = VfsPath();  // preloaded as the others, and kept
}

void PageLoader::DropOriginal()
{
    if (original_token_) {
        original_token_->Cancel();
        original_token_.reset();
    }
    ++original_generation_;
}

void PageLoader::DropScale()
{
    if (scale_token_) {
        scale_token_->Cancel();
        scale_token_.reset();
    }
    ++scale_generation_;
}

void PageLoader::CancelPreloads()
{
    for (auto it = preloads_.begin(); it != preloads_.end();) {
        if (!awaited_.host.isEmpty() && it.key() == awaited_) {
            ++it;  // Load() waits for it
        } else {
            it->token->Cancel();
            it = preloads_.erase(it);
        }
    }
}

}  // namespace tsuzuku
