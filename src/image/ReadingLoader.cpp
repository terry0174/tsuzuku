#include "image/ReadingLoader.h"

#include <QElapsedTimer>
#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>
#include <QSet>

#include <algorithm>
#include <cmath>

#include "image/Orientation.h"
#include "image/Resampler.h"

namespace tsuzuku {

namespace {

double Milliseconds(const QElapsedTimer& timer)
{
    return static_cast<double>(timer.nsecsElapsed()) / 1e6;
}

// The height a page is decoded smaller within: none, only its width counts.
constexpr int kUnbounded = 1 << 20;

}  // namespace

struct ReadingLoader::Receiver {
    QMutex mutex;
    ReadingLoader* loader = nullptr;
};

ReadingLoader::ReadingLoader(const ImageLoader& loader, TaskScheduler& scheduler, QObject* parent)
    : QObject(parent),
      loader_(loader),
      scheduler_(scheduler),
      receiver_(std::make_shared<Receiver>())
{
    receiver_->loader = this;
}

ReadingLoader::~ReadingLoader()
{
    {
        const QMutexLocker lock(&receiver_->mutex);
        receiver_->loader = nullptr;
    }
    Cancel();
}

ReadingLoader::Scaling ReadingLoader::ScalingFor(int image_width, int width,
                                                 Interpolation interpolation)
{
    if (width < image_width) {
        return Scaling::Whole;
    }
    if (width > image_width && Resampler::EnlargesBeforehand(interpolation)) {
        return Scaling::Bands;
    }
    return Scaling::None;
}

QSize ReadingLoader::ShownSize(QSize size, int width)
{
    if (size.isEmpty() || width <= 0) {
        return {};
    }
    const qint64 height = std::llround(static_cast<double>(width) * size.height() /
                                       static_cast<double>(size.width()));
    return QSize(width, static_cast<int>(std::max<qint64>(1, height)));
}

int ReadingLoader::GetBandCount(QSize size)
{
    if (size.isEmpty()) {
        return 0;
    }
    return (size.height() + kBandHeight - 1) / kBandHeight;
}

QRect ReadingLoader::GetBandRect(QSize size, int band)
{
    if (band < 0 || band >= GetBandCount(size)) {
        return {};
    }
    const int top = band * kBandHeight;
    return QRect(0, top, size.width(), std::min(kBandHeight, size.height() - top));
}

QImage ReadingLoader::ScaleBand(const QImage& image, QSize size, int band,
                                Interpolation interpolation, int threads) noexcept
{
    try {
        const QRect rect = GetBandRect(size, band);
        if (rect.isEmpty() || image.isNull()) {
            return {};
        }
        return Resampler::ScalePart(
            image, size, rect, Resampler::Resolve(interpolation, /*shrinking=*/false), threads);
    } catch (...) {
        return {};  // drawn from the image
    }
}

LoadOptions ReadingLoader::DecodeOptionsFor(int width, int threads)
{
    LoadOptions options;
    options.threads = threads;
    // Shown much narrower than it is, JPEG and WebP decode smaller (縮小解碼);
    // as large as it is (a width of 0, M14-01), whole.
    if (width > 0) {
        options.shown_within = QSize(width, kUnbounded);
    }
    return options;
}

void ReadingLoader::DecodePage(const ImageLoader& loader, int width, QByteArray data,
                               LoadedPage& page, int threads, Interpolation interpolation)
{
    LoadError error;
    std::optional<LoadedImage> image =
        loader.Decode(page.path, data, DecodeOptionsFor(width, threads), &error);
    if (image && image->frame_count >= 2) {
        image->file = data;  // to play it from (M12-R5)
    }
    data.clear();  // no longer needed while scaling
    if (!image) {
        page.error = std::move(error);
        return;
    }
    page.decode_ms = image->decode_ms;
    // The size of the whole image, also when it was decoded smaller: the page
    // is as high as ReadingLayout shows it, by its width.
    page.size = OrientedSize(image->stored_size, image->orientation);
    if (width > 0 && ScalingFor(image->image.width(), width, interpolation) == Scaling::Whole) {
        const QSize size = ShownSize(page.size, width);
        const Interpolation shrinking = Resampler::Resolve(interpolation, /*shrinking=*/true);
        QElapsedTimer timer;
        timer.start();
        QImage scaled = PageLoader::ScaleSafely(image->image, 0, size, QRect(), shrinking, threads);
        page.scale_ms = Milliseconds(timer);
        if (!scaled.isNull()) {
            page.scaled = std::move(scaled);
            page.scaled_size = size;
            page.scaled_part = QRect(QPoint(0, 0), size);
            page.interpolation = shrinking;
        }
    }
    page.image = std::move(image);
    KeepOnlyWhatIsDrawn(page);  // scaled whole: its image goes
}

void ReadingLoader::LoadPages(const QList<PageRequest>& requests)
{
    QSet<int> asked;
    for (const PageRequest& request : requests) {
        asked.insert(request.page);
        const auto it = pages_.find(request.page);
        if (it != pages_.end()) {
            const bool same = it->path == request.path && it->width == request.width &&
                              it->interpolation == interpolation_;
            const bool started = it->started->load();
            // Going on: as asked for, or started already.
            if (same && (started || it->in_view || !request.in_view)) {
                continue;
            }
            // At another width or with another interpolation (what it
            // started as never arrives), or sooner now that it is in view.
            it->token->Cancel();
            pages_.erase(it);
        }
        SubmitPage(request);
    }
    // No longer asked for: dropped, unless being read or decoded already.
    for (auto it = pages_.begin(); it != pages_.end();) {
        if (!asked.contains(it.key()) && !it->started->load()) {
            it->token->Cancel();
            it = pages_.erase(it);
        } else {
            ++it;
        }
    }
}

void ReadingLoader::ScaleBands(const QList<BandRequest>& requests)
{
    QSet<BandKey> asked;
    for (const BandRequest& request : requests) {
        const BandKey key{request.page, request.band};
        asked.insert(key);
        const auto it = bands_.find(key);
        if (it != bands_.end()) {
            // Of the same image: another page may be at the same place, the
            // pages listed again (M23).
            const bool same = it->size == request.size && it->interpolation == interpolation_ &&
                              it->image_key == request.image.cacheKey();
            if (same && (it->started->load() || it->in_view || !request.in_view)) {
                continue;
            }
            it->token->Cancel();
            bands_.erase(it);
        }
        SubmitBand(request);
    }
    for (auto it = bands_.begin(); it != bands_.end();) {
        if (!asked.contains(it.key()) && !it->started->load()) {
            it->token->Cancel();
            it = bands_.erase(it);
        } else {
            ++it;
        }
    }
}

void ReadingLoader::Cancel()
{
    for (const Work& work : std::as_const(pages_)) {
        work.token->Cancel();
    }
    for (const Work& work : std::as_const(bands_)) {
        work.token->Cancel();
    }
    pages_.clear();
    bands_.clear();
}

void ReadingLoader::SubmitPage(const PageRequest& request)
{
    Work work;
    work.id = ++last_id_;
    work.token = std::make_shared<TaskToken>();
    work.started = std::make_shared<std::atomic<bool>>(false);
    work.path = request.path;
    work.width = request.width;
    work.interpolation = interpolation_;
    work.in_view = request.in_view;
    const auto priority =
        request.in_view ? TaskScheduler::Priority::Current : TaskScheduler::Priority::Preload;
    // The page in view with as many decoder threads as a page shown has; one
    // each for those preloaded, which decode several at once.
    const int threads = request.in_view ? PageLoader::GetDecoderThreads() : 1;
    Done done = [receiver = receiver_, page = request.page, id = work.id](LoadedPage loaded) {
        Post(receiver, [page, id, loaded = std::move(loaded)](ReadingLoader* loader) {
            loader->OnPageLoaded(page, id, loaded);
        });
    };
    // The tasks hold what they use, not the loader, which may go first. Any
    // exception ends the loading as a failure, so that the page does not stay
    // loading.
    scheduler_.Submit(
        TaskScheduler::Lane::Read, priority,
        [&loader = loader_, &scheduler = scheduler_, priority, token = work.token,
         started = work.started, path = request.path, width = request.width, threads,
         interpolation = interpolation_, done = std::move(done)](const TaskToken& reading) {
            if (reading.IsCancelled()) {
                return;
            }
            started->store(true);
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
                // Decoding on a decoding thread: this one reads the next
                // file. It waits there until the decoding memory budget has
                // room for it (docs/milestones/M18.5-memory.md).
                const TaskScheduler::Memory memory{
                    loader.EstimateMemory(*data, DecodeOptionsFor(width, threads)), data->size()};
                scheduler.Submit(
                    TaskScheduler::Lane::Decode, priority,
                    [&loader, path, width, threads, interpolation, done, data = std::move(*data),
                     page = std::move(page)](const TaskToken& decoding) mutable {
                        if (decoding.IsCancelled()) {
                            return;
                        }
                        try {
                            DecodePage(loader, width, std::move(data), page, threads,
                                       interpolation);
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
        work.token);
    pages_.insert(request.page, std::move(work));
}

void ReadingLoader::SubmitBand(const BandRequest& request)
{
    Work work;
    work.id = ++last_id_;
    work.token = std::make_shared<TaskToken>();
    work.started = std::make_shared<std::atomic<bool>>(false);
    work.size = request.size;
    work.image_key = request.image.cacheKey();
    work.interpolation = interpolation_;
    work.in_view = request.in_view;
    const auto priority =
        request.in_view ? TaskScheduler::Priority::Current : TaskScheduler::Priority::Preload;
    const int threads = request.in_view ? PageLoader::GetDecoderThreads() : 1;
    scheduler_.Submit(
        TaskScheduler::Lane::Decode, priority,
        [receiver = receiver_, started = work.started, page = request.page, band = request.band,
         id = work.id, image = request.image, size = request.size, threads,
         interpolation = interpolation_](const TaskToken& scaling) {
            if (scaling.IsCancelled()) {
                return;
            }
            started->store(true);
            QImage scaled = ScaleBand(image, size, band, interpolation, threads);
            if (scaling.IsCancelled()) {
                return;
            }
            Post(receiver,
                 [page, band, id, size, scaled = std::move(scaled)](ReadingLoader* loader) {
                     loader->OnBandScaled(page, band, id, size, scaled);
                 });
        },
        work.token);
    bands_.insert({request.page, request.band}, std::move(work));
}

template <typename Call>
void ReadingLoader::Post(const std::shared_ptr<Receiver>& receiver, Call call) noexcept
{
    try {
        // Locked while queuing: the loader cannot be destroyed in between, and
        // a call queued to it is dropped if it is destroyed before it runs.
        const QMutexLocker lock(&receiver->mutex);
        ReadingLoader* loader = receiver->loader;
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

void ReadingLoader::Fail(const Done& done, const VfsPath& path, LoadError::Stage stage,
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

void ReadingLoader::OnPageLoaded(int page, int id, const LoadedPage& loaded)
{
    const auto it = pages_.find(page);
    if (it == pages_.end() || it->id != id) {
        return;  // dropped, or asked for again since
    }
    pages_.erase(it);
    emit PageLoaded(page, loaded);
}

void ReadingLoader::OnBandScaled(int page, int band, int id, QSize size, const QImage& image)
{
    const auto it = bands_.find({page, band});
    if (it == bands_.end() || it->id != id) {
        return;
    }
    const bool current = it->interpolation == interpolation_;
    bands_.erase(it);
    if (current) {
        emit BandScaled(page, band, size, image);
    }  // else scaled with an interpolation no longer used: of no use
}

}  // namespace tsuzuku
