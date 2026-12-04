#include "image/PageSizeScanner.h"

#include <QMetaObject>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <exception>
#include <optional>
#include <utility>

#include "diagnostics/LogCategories.h"
#include "image/ImageLoader.h"

namespace tsuzuku {

namespace {

// The files known: forgotten all at once beyond this, which a run of the
// program hardly reaches.
constexpr qsizetype kMaxKnown = 200'000;

}  // namespace

// How the tasks reach the scanner: cleared when it is destroyed, so that the
// results of tasks still running are dropped.
struct PageSizeScanner::Receiver {
    QMutex mutex;
    PageSizeScanner* scanner = nullptr;
};

PageSizeScanner::PageSizeScanner(const ImageLoader& loader, TaskScheduler& scheduler,
                                 QObject* parent)
    : QObject(parent),
      loader_(loader),
      scheduler_(scheduler),
      receiver_(std::make_shared<Receiver>())
{
    receiver_->scanner = this;
}

PageSizeScanner::~PageSizeScanner()
{
    {
        const QMutexLocker lock(&receiver_->mutex);
        receiver_->scanner = nullptr;
    }
    if (token_) {
        token_->Cancel();
    }
}

void PageSizeScanner::Scan(const QList<VfsNode>& pages, int near, bool animated_too)
{
    Stop();
    pages_ = pages;
    animated_too_ = animated_too;
    const int count = static_cast<int>(pages.size());
    shapes_ = QList<PageShape>(count);
    read_count_ = 0;
    for (const int index : ReadOrder(count, near)) {
        const auto found = known_.constFind(KeyOf(pages[index]));
        if (found != known_.cend() && (found->animated_known || !animated_too)) {
            shapes_[index] = found->shape;
            ++read_count_;
        } else {
            // Read again for whether it is an animation: its size meanwhile
            // (code review: a wide page was paired as one of unknown size).
            if (found != known_.cend()) {
                shapes_[index] = PageShape{found->shape.size, false};
            }
            unread_.append(index);
        }
    }
    if (!unread_.isEmpty()) {
        timer_.start();
        ReadNext();
    }
}

void PageSizeScanner::Stop()
{
    ++generation_;
    if (token_) {
        token_->Cancel();
        token_.reset();
    }
    unread_.clear();
    next_ = 0;
}

void PageSizeScanner::Forget()
{
    Stop();
    pages_.clear();
    shapes_.clear();
    read_count_ = 0;
}

bool PageSizeScanner::IsScanning() const
{
    return token_ != nullptr;
}

void PageSizeScanner::Learn(const VfsNode& page, const PageShape& shape)
{
    const Key key = KeyOf(page);
    if (!known_.contains(key) && known_.size() >= kMaxKnown) {
        known_.clear();
    }
    known_.insert(key, Known{shape, true, true});
    // Also while its header is being read (OnBatchRead() keeps this).
    for (qsizetype i = 0; i < pages_.size(); ++i) {
        if (pages_.at(i).path == page.path && KeyOf(pages_.at(i)) == key) {
            shapes_[i] = shape;
        }
    }
}

PageSizeScanner::Key PageSizeScanner::KeyOf(const VfsNode& page)
{
    return Key{page.path, page.size, page.modified};
}

QList<int> PageSizeScanner::ReadOrder(int count, int near)
{
    QList<int> order;
    if (count <= 0) {
        return order;
    }
    near = std::clamp(near, 0, count - 1);
    QList<bool> placed(count, false);
    const auto place = [&](int index) {
        if (index >= 0 && index < count && !placed[index]) {
            placed[index] = true;
            order.append(index);
        }
    };
    for (int i = 0; i <= kPagesAfter; ++i) {
        place(near + i);
    }
    for (int i = 1; i <= kPagesBefore; ++i) {
        place(near - i);
    }
    for (int i = 0; i < count; ++i) {
        place(i);
    }
    return order;
}

void PageSizeScanner::ReadNext()
{
    QList<std::pair<int, VfsPath>> batch;
    for (qsizetype i = next_; i < unread_.size() && batch.size() < kBatchPages; ++i) {
        batch.append({unread_[i], pages_[unread_[i]].path});
    }
    const quint64 generation = generation_;
    const bool animated_too = animated_too_;
    const ImageLoader* loader = &loader_;
    token_ = scheduler_.Submit(
        TaskScheduler::Lane::Read, TaskScheduler::Priority::Background,
        [receiver = receiver_, loader, generation, animated_too,
         batch = std::move(batch)](const TaskToken& token) {
            QElapsedTimer timer;
            timer.start();
            QList<Result> results;
            for (const auto& [index, path] : batch) {
                if (token.IsCancelled()) {
                    return;
                }
                PageShape shape;  // upright when it cannot be read
                bool keep = false;
                try {
                    LoadError error;
                    std::optional<ImageHeader> header;
                    // Only in the cloud: reading the header would download
                    // all of it (docs/milestones/M25-fixes-and-release.md).
                    // Not read, as a file that could not be: tried again at
                    // the next Scan(), once it may be on the computer.
                    const bool in_the_cloud = loader->IsOnlyInTheCloud(path);
                    if (!in_the_cloud) {
                        header = loader->ReadHeader(path, animated_too, &error);
                    }
                    if (header) {
                        shape = PageShape{header->size, header->animated};
                        keep = true;
                    } else if (!in_the_cloud) {
                        // Damaged stays so; not read, it may be read next time.
                        keep = error.reason != LoadError::Reason::ReadFailed &&
                               error.reason != LoadError::Reason::OutOfMemory;
                    }
                } catch (const std::exception& exception) {
                    ImageLoader::Unexpected(path, LoadError::Stage::Read, &exception);
                } catch (...) {
                    ImageLoader::Unexpected(path, LoadError::Stage::Read, nullptr);
                }
                results.append(Result{index, shape, keep});
                if (timer.elapsed() >= kBatchMs) {
                    break;  // the rest in the next batch
                }
            }
            if (token.IsCancelled()) {
                return;
            }
            const QMutexLocker lock(&receiver->mutex);
            if (PageSizeScanner* scanner = receiver->scanner) {
                QMetaObject::invokeMethod(
                    scanner,
                    [scanner, generation, results = std::move(results)] {
                        scanner->OnBatchRead(generation, results);
                    },
                    Qt::QueuedConnection);
            }
        });
}

void PageSizeScanner::OnBatchRead(quint64 generation, const QList<Result>& results)
{
    if (generation != generation_) {
        return;  // of a Scan() before, or stopped
    }
    token_.reset();
    if (known_.size() + results.size() > kMaxKnown) {
        known_.clear();
    }
    for (const Result& result : results) {
        const Key key = KeyOf(pages_[result.index]);
        if (const auto found = known_.constFind(key); found != known_.cend() && found->loaded) {
            continue;  // loaded meanwhile (Learn()): as it was
        }
        if (result.keep) {
            shapes_[result.index] = result.shape;
            known_.insert(key, Known{result.shape, animated_too_});
        }
        // Not read: as it was known before, if it was, and read again at the
        // next Scan().
    }
    read_count_ += static_cast<int>(results.size());
    next_ += results.size();
    const bool done = next_ >= unread_.size();
    if (done) {
        qCDebug(lcImage).noquote() << QStringLiteral("Read the headers of %1 pages in %2 ms")
                                          .arg(unread_.size())
                                          .arg(timer_.elapsed());
        unread_.clear();
        next_ = 0;
    } else {
        ReadNext();
    }
    emit ShapesRead();
    if (done && generation == generation_) {  // not scanning anew from ShapesRead
        emit Finished();
    }
}

}  // namespace tsuzuku
