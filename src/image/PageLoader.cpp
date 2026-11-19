#include "image/PageLoader.h"

#include <QColorSpace>
#include <QElapsedTimer>
#include <QMutex>
#include <QTransform>

#include <utility>

#include "diagnostics/LogCategories.h"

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

}  // namespace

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
    DropLoad();
    DropScale();
}

void PageLoader::Load(const VfsPath& path, const PageGeometry& geometry)
{
    DropLoad();
    DropScale();
    loading_ = true;
    const int generation = load_generation_;
    auto token = std::make_shared<TaskToken>();
    load_token_ = token;
    // The tasks hold what they use, not the loader, which may go first. Any
    // exception ends the loading as a failure, so that the page does not stay
    // loading.
    scheduler_.Submit(
        TaskScheduler::Lane::Read, TaskScheduler::Priority::Current,
        [&loader = loader_, &scheduler = scheduler_, receiver = receiver_, token, generation, path,
         geometry](const TaskToken& reading) {
            if (reading.IsCancelled()) {
                return;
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
                    PostLoaded(receiver, generation, std::move(page));
                    return;
                }
                if (reading.IsCancelled()) {
                    return;
                }
                // Decoding on a decoding thread: this one reads the next file.
                scheduler.Submit(
                    TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
                    [&loader, receiver, generation, path, geometry, data = std::move(*data),
                     page = std::move(page)](const TaskToken& decoding) mutable {
                        if (decoding.IsCancelled()) {
                            return;
                        }
                        try {
                            DecodeAndScale(loader, geometry, std::move(data), page);
                            if (!decoding.IsCancelled()) {
                                PostLoaded(receiver, generation, std::move(page));
                            }
                        } catch (const std::exception& exception) {
                            PostLoadFailure(receiver, generation, path, LoadError::Stage::Decode,
                                            &exception);
                        } catch (...) {
                            PostLoadFailure(receiver, generation, path, LoadError::Stage::Decode,
                                            nullptr);
                        }
                    },
                    token);
            } catch (const std::exception& exception) {
                PostLoadFailure(receiver, generation, path, LoadError::Stage::Read, &exception);
            } catch (...) {
                PostLoadFailure(receiver, generation, path, LoadError::Stage::Read, nullptr);
            }
        },
        token);
}

void PageLoader::Scale(const QImage& image, int quarter_turns, QSize size)
{
    DropScale();
    const int generation = scale_generation_;
    auto token = std::make_shared<TaskToken>();
    scale_token_ = token;
    scheduler_.Submit(
        TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
        [receiver = receiver_, generation, image, quarter_turns, size](const TaskToken& scaling) {
            if (scaling.IsCancelled()) {
                return;
            }
            QElapsedTimer timer;
            timer.start();
            QImage scaled;
            try {
                scaled = TurnAndScale(image, quarter_turns, size);
            } catch (...) {
                scaled = QImage();  // memory ran out: the page stays drawn from the image
            }
            PostScaled(receiver, generation, std::move(scaled), quarter_turns, size,
                       Milliseconds(timer));
        },
        token);
}

void PageLoader::Cancel()
{
    DropLoad();
    DropScale();
}

void PageLoader::CancelScale()
{
    DropScale();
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

void PageLoader::DecodeAndScale(const ImageLoader& loader, const PageGeometry& geometry,
                                QByteArray data, LoadedPage& page)
{
    LoadError error;
    std::optional<LoadedImage> image = loader.Decode(page.path, data, &error);
    data.clear();  // no longer needed while scaling
    if (!image) {
        page.error = std::move(error);
        return;
    }
    page.decode_ms = image->decode_ms;
    page.size = image->image.size();
    PageGeometry shown = geometry;
    shown.SetPage(image->image.size());
    if (shown.GetScale() < 1.0) {
        QElapsedTimer timer;
        timer.start();
        page.scaled = TurnAndScale(image->image, 0, shown.GetScaledSize());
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

void PageLoader::PostLoaded(const std::shared_ptr<Receiver>& receiver, int generation,
                            LoadedPage page)
{
    // Locked while queuing: the loader cannot be destroyed in between, and a
    // call queued to it is dropped if it is destroyed before it runs.
    const QMutexLocker lock(&receiver->mutex);
    PageLoader* loader = receiver->loader;
    if (loader == nullptr) {
        return;
    }
    QMetaObject::invokeMethod(
        loader,
        [loader, generation, page = std::move(page)]() mutable {
            loader->OnLoaded(generation, std::move(page));
        },
        Qt::QueuedConnection);
}

void PageLoader::PostLoadFailure(const std::shared_ptr<Receiver>& receiver, int generation,
                                 const VfsPath& path, LoadError::Stage stage,
                                 const std::exception* exception) noexcept
{
    try {
        LoadedPage page;
        page.path = path;
        page.error = ImageLoader::Unexpected(path, stage, exception);
        PostLoaded(receiver, generation, std::move(page));
    } catch (...) {
        // Nothing more can be done: the page stays loading.
    }
}

void PageLoader::PostScaled(const std::shared_ptr<Receiver>& receiver, int generation, QImage image,
                            int quarter_turns, QSize size, double ms) noexcept
{
    try {
        const QMutexLocker lock(&receiver->mutex);
        PageLoader* loader = receiver->loader;
        if (loader == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(
            loader,
            [loader, generation, image = std::move(image), quarter_turns, size, ms] {
                loader->OnScaled(generation, image, quarter_turns, size, ms);
            },
            Qt::QueuedConnection);
    } catch (...) {
        // Nothing more can be done: the page stays drawn from the image.
    }
}

void PageLoader::OnLoaded(int generation, LoadedPage page)
{
    if (generation != load_generation_) {
        return;  // dropped after it had passed its last check
    }
    load_token_.reset();
    loading_ = false;
    if (page.image) {
        const QString shown =
            page.scaled.isNull() ? QStringLiteral("not scaled")
                                 : QStringLiteral("scaled to %1").arg(SizeText(page.scaled.size()));
        const QString times = QStringLiteral("read %1 ms, decode %2 ms, scale %3 ms")
                                  .arg(page.read_ms, 0, 'f', 1)
                                  .arg(page.decode_ms, 0, 'f', 1)
                                  .arg(page.scale_ms, 0, 'f', 1);
        qCDebug(lcImage).noquote() << QStringLiteral("Page loaded: %1 (%2, %3); %4")
                                          .arg(page.path.ToDisplayString(),
                                               SizeText(page.image->image.size()), shown, times);
    }
    emit PageLoaded(page);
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
}

void PageLoader::DropScale()
{
    if (scale_token_) {
        scale_token_->Cancel();
        scale_token_.reset();
    }
    ++scale_generation_;
}

}  // namespace tsuzuku
