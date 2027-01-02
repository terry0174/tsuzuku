#include "image/ThumbnailService.h"

#include <QMutex>
#include <QSet>

#include <algorithm>
#include <atomic>
#include <exception>
#include <tuple>
#include <utility>
#include <vector>

#include "diagnostics/LogCategories.h"
#include "image/ImageLoader.h"
#include "image/Orientation.h"
#include "utils/TaskScheduler.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

// What a cache entry costs besides its image: the key, warnings, an error.
constexpr qint64 kEntryBytes = 256;

double Milliseconds(const QElapsedTimer& timer)
{
    return static_cast<double>(timer.nsecsElapsed()) / 1e6;
}

}  // namespace

// One thumbnail being made. Its tasks move it through the stages; a new
// request reads the stage to decide whether to drop it.
struct ThumbnailService::Job {
    TaskTokenPtr token = std::make_shared<TaskToken>();
    std::atomic<JobStage> stage{JobStage::Queued};
    bool checking = false;  // Check()'s, not taken over by Request(); main thread only
};

struct ThumbnailService::Result {
    Thumbnail thumbnail;
    // Not made: held off for a file operation (VfsError::Kind::Busy; docs/
    // milestones/M25-fixes-and-release.md, M24-R5). Nothing is kept: asked
    // for again once it is done.
    bool held_off = false;
    double read_ms = 0.0;  // listing a folder for its cover, and reading the file
    double decode_ms = 0.0;
    double scale_ms = 0.0;
};

// Where the tasks hand their results: the service, until it is destroyed.
struct ThumbnailService::Receiver {
    QMutex mutex;
    ThumbnailService* service = nullptr;
};

ThumbnailService::ThumbnailService(Vfs& vfs, const ImageLoader& loader, TaskScheduler& scheduler,
                                   qint64 max_cache_bytes, QObject* parent)
    : QObject(parent),
      vfs_(vfs),
      loader_(loader),
      scheduler_(scheduler),
      max_cache_bytes_(max_cache_bytes),
      receiver_(std::make_shared<Receiver>())
{
    receiver_->service = this;
}

ThumbnailService::~ThumbnailService()
{
    {
        const QMutexLocker lock(&receiver_->mutex);
        receiver_->service = nullptr;
    }
    for (const std::shared_ptr<Job>& job : std::as_const(jobs_)) {
        job->token->Cancel();
    }
}

void ThumbnailService::Request(const QList<VfsNode>& nodes, QSize box, int in_view)
{
    QList<ThumbnailRequest> requests;
    requests.reserve(nodes.size());
    for (const VfsNode& node : nodes) {
        requests.append({node, box});
    }
    Request(requests, in_view);
}

void ThumbnailService::Request(const QList<ThumbnailRequest>& requests, int in_view)
{
    QHash<Key, int> wanted;
    for (qsizetype i = 0; i < requests.size(); ++i) {
        const Key key = KeyFor(requests.at(i).node, requests.at(i).box);
        if (!wanted.contains(key)) {
            wanted.insert(key, static_cast<int>(i));
        }
    }
    wanted_ = wanted;
    const int count = static_cast<int>(requests.size());
    in_view_ = in_view < 0 ? count : std::min(in_view, count);
    if (low_memory_) {
        DropOutOfView();  // scrolled away
    }
    // A failure for memory running out shows while in view, not tried again
    // at each request; out of view, it is forgotten, to be made again once
    // in view again, the memory maybe free by then (M18.5, 工作項目 6).
    for (auto it = out_of_memory_.begin(); it != out_of_memory_.end();) {
        if (wanted.contains(*it)) {
            ++it;
            continue;
        }
        Drop(*it);
        failed_.remove(*it);
        it = out_of_memory_.erase(it);
    }
    QList<Key> dropped;
    for (auto it = jobs_.begin(); it != jobs_.end();) {
        Job& job = *it.value();
        const JobStage stage = job.stage;
        const bool wanted_now = wanted.contains(it.key());
        if (wanted_now && stage != JobStage::Queued) {
            // Started: it keeps its place. A check's is taken over, so that
            // what it makes is kept and shown, also after the check.
            job.checking = false;
            ++it;
        } else if (stage == JobStage::Decoding || (job.checking && !wanted_now)) {
            ++it;  // a check's stays, unless it is queued again below
        } else {
            job.token->Cancel();
            dropped << it.key();
            it = jobs_.erase(it);
        }
    }
    // Those on the screen whatever they take; those ahead, in the order
    // asked for, while they fit with those before them: one that would not
    // would only push out what is nearer, and be made again at each scroll
    // (docs/milestones/M32-performance-settings.md, IMP 的觀察 1).
    qint64 room = max_cache_bytes_;
    for (qsizetype i = 0; i < requests.size(); ++i) {
        const ThumbnailRequest& request = requests.at(i);
        if (!HasThumbnail(request.node)) {
            continue;
        }
        const Key key = KeyFor(request.node, request.box);
        const auto kept = cache_.constFind(key);
        room -= kept != cache_.cend() ? kept->cost : EstimateCost(request.box);
        if (i >= in_view_ && room < 0) {
            break;  // and those after it, farther
        }
        if (kept == cache_.cend() && !jobs_.contains(key)) {
            Start(request.node, key);
        }
    }
    // Dropped from the view but checked still: back to the check, first.
    for (const Key& key : std::as_const(dropped)) {
        if (checking_.contains(key) && !jobs_.contains(key)) {
            check_queue_.push_front(key);
        }
    }
    StartChecks();
    FinishBatchIfIdle();
}

void ThumbnailService::Check(const QList<VfsNode>& nodes, QSize box)
{
    CancelCheck();
    failed_.removeIf([this](const Key& key) { return !cache_.contains(key); });
    QList<VfsPath> failed;
    for (const VfsNode& node : nodes) {
        if (!HasThumbnail(node)) {
            continue;
        }
        ++check_total_;
        const Key key = KeyFor(node, box);
        if (cache_.contains(key) || checked_.contains(key)) {
            ++check_done_;
            if (failed_.contains(key)) {
                failed << key.path;
            }
            continue;
        }
        checking_.insert(key, node);
        check_queue_.push_back(key);
    }
    StartChecks();
    emit CheckProgress(check_done_, check_total_);
    // The failures kept, again: their errors may have gone with another
    // location. Known from failed_: looking in the cache would make these
    // items the most recently used, ahead of those in view.
    for (const VfsPath& path : std::as_const(failed)) {
        emit ThumbnailChanged(path);
    }
    FinishBatchIfIdle();
}

void ThumbnailService::CancelCheck()
{
    for (auto it = jobs_.begin(); it != jobs_.end();) {
        if (it.value()->checking) {
            it.value()->token->Cancel();
            it = jobs_.erase(it);
        } else {
            ++it;
        }
    }
    checking_.clear();
    check_queue_.clear();
    check_done_ = 0;
    check_total_ = 0;
    FinishBatchIfIdle();
}

const Thumbnail* ThumbnailService::Find(const VfsNode& node, QSize box)
{
    const auto it = cache_.find(KeyFor(node, box));
    if (it == cache_.end()) {
        return nullptr;
    }
    it->used = ++uses_;
    return it->thumbnail.get();
}

void ThumbnailService::SetMaxCacheBytes(qint64 bytes)
{
    max_cache_bytes_ = bytes;
    Trim();
}

const Thumbnail* ThumbnailService::Peek(const Key& key) const
{
    const auto it = cache_.constFind(key);
    return it != cache_.cend() ? it->thumbnail.get() : nullptr;
}

void ThumbnailService::Keep(const Key& key, Thumbnail thumbnail, qint64 cost)
{
    Drop(key);
    if (!thumbnail.image.isNull()) {
        image_bytes_ += thumbnail.image.sizeInBytes();
        box_bytes_ += qint64(key.box.width()) * key.box.height() * 4;
    }
    cache_.insert(key,
                  Entry{std::make_shared<const Thumbnail>(std::move(thumbnail)), cost, ++uses_});
    cache_bytes_ += cost;
    Trim();
}

bool ThumbnailService::Drop(const Key& key)
{
    const auto it = cache_.constFind(key);
    if (it == cache_.cend()) {
        return false;
    }
    if (!it->thumbnail->image.isNull()) {
        image_bytes_ -= it->thumbnail->image.sizeInBytes();
        box_bytes_ -= qint64(key.box.width()) * key.box.height() * 4;
    }
    cache_bytes_ -= it->cost;
    cache_.erase(it);
    return true;
}

void ThumbnailService::Trim()
{
    if (cache_bytes_ <= max_cache_bytes_) {
        return;
    }
    // Those not asked for, the least recently used first; then those ahead
    // of the screen, the farthest first. Those on the screen stay, past the
    // limit when they must: at most a screen of thumbnails, as the page
    // shown stays past the page cache's.
    struct Candidate {
        bool asked = false;
        qint64 order = 0;
        Key key;
    };
    std::vector<Candidate> candidates;
    candidates.reserve(static_cast<size_t>(cache_.size()));
    for (auto it = cache_.cbegin(); it != cache_.cend(); ++it) {
        const int index = wanted_.value(it.key(), -1);
        if (index < 0) {
            candidates.push_back({false, static_cast<qint64>(it->used), it.key()});
        } else if (index >= in_view_) {
            candidates.push_back({true, -qint64(index), it.key()});
        }
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return std::tie(a.asked, a.order) < std::tie(b.asked, b.order);
    });
    for (const Candidate& candidate : candidates) {
        if (cache_bytes_ <= max_cache_bytes_) {
            break;
        }
        Drop(candidate.key);
    }
}

qint64 ThumbnailService::EstimateCost(QSize box) const
{
    const qint64 whole = qint64(box.width()) * box.height() * 4;
    const qint64 image = box_bytes_ > 0 ? whole * image_bytes_ / box_bytes_ : whole;
    return image + kEntryBytes;
}

void ThumbnailService::ForgetOnlyInTheCloud()
{
    // Through the keys kept, as ForgetFailures(): looking items up in the
    // cache would change their order. A key kept here has a thumbnail only in
    // the cloud while it is in the cache (OnJobDone()).
    const QList<Key> keys(in_the_cloud_.cbegin(), in_the_cloud_.cend());
    in_the_cloud_.clear();
    QList<VfsPath> paths;
    for (const Key& key : keys) {
        if (Drop(key) && !paths.contains(key.path)) {
            paths.append(key.path);
        }
    }
    for (const VfsPath& path : std::as_const(paths)) {
        emit ThumbnailChanged(path);
    }
}

void ThumbnailService::ForgetFailures(LoadError::Reason reason)
{
    QList<VfsPath> paths;
    // Through the failures kept: looking an item up in the cache makes it the
    // most recently used, and the thumbnails keep their order (code review).
    const QList<Key> failures(failed_.cbegin(), failed_.cend());
    for (const Key& key : failures) {
        if (!cache_.contains(key)) {
            continue;
        }
        const Thumbnail* thumbnail = Peek(key);
        if (thumbnail == nullptr || !thumbnail->error || thumbnail->error->reason != reason) {
            continue;
        }
        Drop(key);
        failed_.remove(key);
        out_of_memory_.remove(key);
        if (!paths.contains(key.path)) {
            paths.append(key.path);
        }
    }
    for (const VfsPath& path : std::as_const(paths)) {
        emit ThumbnailChanged(path);
    }
}

void ThumbnailService::ForgetUnreadable()
{
    ForgetFailuresIf([](const LoadError& error) {
        return error.stage == LoadError::Stage::Read && error.read_error &&
               (error.read_error->kind == VfsError::Kind::NotFound ||
                error.read_error->kind == VfsError::Kind::AccessDenied ||
                error.read_error->kind == VfsError::Kind::Other);
    });
}

void ThumbnailService::ForgetFailure(const VfsPath& path)
{
    ForgetFailuresIf([&path](const LoadError& error) { return error.path == path; }, &path);
}

void ThumbnailService::ForgetFailuresIf(const std::function<bool(const LoadError&)>& which,
                                        const VfsPath* path)
{
    QList<VfsPath> paths;
    // Through the failures kept, as ForgetFailures(): the thumbnails keep
    // their order in the cache.
    const QList<Key> failures(failed_.cbegin(), failed_.cend());
    for (const Key& key : failures) {
        if ((path != nullptr && key.path != *path) || !cache_.contains(key)) {
            continue;
        }
        const Thumbnail* thumbnail = Peek(key);
        if (thumbnail == nullptr || !thumbnail->error || !which(*thumbnail->error)) {
            continue;
        }
        Drop(key);
        failed_.remove(key);
        out_of_memory_.remove(key);
        if (!paths.contains(key.path)) {
            paths.append(key.path);
        }
    }
    for (const VfsPath& changed : std::as_const(paths)) {
        emit ThumbnailChanged(changed);
    }
}

void ThumbnailService::SetNumbersByValue(bool numbers_by_value)
{
    if (numbers_by_value == numbers_by_value_) {
        return;
    }
    numbers_by_value_ = numbers_by_value;
    // docs/milestones/M29-search-covers-sort.md, 設計重點 5.3.
    for (const Key& key : cache_.keys()) {
        if (const Thumbnail* thumbnail = Peek(key);
            thumbnail != nullptr && !thumbnail->cover.host.isEmpty()) {
            Drop(key);
        }
    }
    failed_.removeIf([this](const Key& key) { return !cache_.contains(key); });
}

void ThumbnailService::Forget(const QList<VfsNode>& nodes)
{
    QSet<VfsPath> paths;
    for (const VfsNode& node : nodes) {
        paths.insert(node.path);
    }
    for (const Key& key : cache_.keys()) {
        if (paths.contains(key.path)) {
            Drop(key);
        }
    }
    checked_.removeIf([&paths](const Key& key) { return paths.contains(key.path); });
    failed_.removeIf([&paths](const Key& key) { return paths.contains(key.path); });
    out_of_memory_.removeIf([&paths](const Key& key) { return paths.contains(key.path); });
    for (auto it = jobs_.begin(); it != jobs_.end();) {
        if (paths.contains(it.key().path)) {
            it.value()->token->Cancel();
            it = jobs_.erase(it);
        } else {
            ++it;
        }
    }
    const qsizetype forgotten = checking_.removeIf(
        [&paths](const QHash<Key, VfsNode>::iterator it) { return paths.contains(it.key().path); });
    if (forgotten > 0) {
        check_total_ -= static_cast<int>(forgotten);
        emit CheckProgress(check_done_, check_total_);
    }
    StartChecks();
    FinishBatchIfIdle();
}

ThumbnailService::JobStage ThumbnailService::GetJobStage(const VfsNode& node, QSize box) const
{
    const std::shared_ptr<Job> job = jobs_.value(KeyFor(node, box));
    return job ? job->stage.load() : JobStage::None;
}

ThumbnailService::Key ThumbnailService::KeyFor(const VfsNode& node, QSize box)
{
    return Key{node.path, node.size, node.modified, box};
}

void ThumbnailService::Start(const VfsNode& node, const Key& key, TaskScheduler::Priority priority)
{
    if (!statistics_.timer.isValid()) {
        statistics_.timer.start();
    }
    auto job = std::make_shared<Job>();
    job->checking = priority == TaskScheduler::Priority::Background;
    jobs_.insert(key, job);
    // The tasks hold what they use, not the service, which may go first. Any
    // exception ends the job as a failure, so that it does not stay unfinished.
    scheduler_.Submit(
        TaskScheduler::Lane::Read, priority,
        [&vfs = vfs_, &loader = loader_, &scheduler = scheduler_, receiver = receiver_, job, key,
         node, priority, numbers_by_value = numbers_by_value_](const TaskToken& token) {
            job->stage = JobStage::Reading;
            if (token.IsCancelled()) {
                return;
            }
            VfsPath image = node.path;
            try {
                QElapsedTimer timer;
                timer.start();
                Result result;
                // Only in the cloud: not read, which would download it
                // (docs/milestones/M25-fixes-and-release.md).
                const auto in_the_cloud = [&] {
                    result.thumbnail.only_in_the_cloud = true;
                    result.read_ms = Milliseconds(timer);
                    Post(receiver, key, job, std::move(result));
                };
                const auto held_off = [&] {
                    result.held_off = true;
                    Post(receiver, key, job, std::move(result));
                };
                if (node.IsContainer()) {
                    if (node.kind == NodeKind::Archive && vfs.IsOnlyInTheCloud(node.path)) {
                        in_the_cloud();
                        return;
                    }
                    std::optional<VfsError> cannot_list;
                    bool cover_in_the_cloud = false;
                    // Stopped when the folder is left (M20-R3): a long
                    // listing would keep a reading thread from the pages.
                    const std::optional<VfsPath> cover = vfs.FindCover(
                        node.path, &cannot_list, [&token] { return token.IsCancelled(); },
                        &cover_in_the_cloud, numbers_by_value);
                    if (token.IsCancelled()) {
                        return;
                    }
                    if (cover_in_the_cloud) {
                        in_the_cloud();
                        return;
                    }
                    if (!cover && cannot_list && cannot_list->kind == VfsError::Kind::Busy) {
                        held_off();
                        return;
                    }
                    if (!cover) {
                        // No cover; for an archive that cannot be opened
                        // or a folder that cannot be listed, why (the
                        // error list, M10).
                        if (cannot_list) {
                            // As an image's: memory running out is not
                            // kept (M18.5's review).
                            LoadError error = ImageLoader::ReadFailure(node.path, *cannot_list);
                            error.time = QDateTime::currentDateTime();
                            if (node.kind == NodeKind::Archive) {
                                qCInfo(lcArchive).noquote()
                                    << "Cannot open:" << cannot_list->ToLogString();
                            } else {
                                qCInfo(lcVfs).noquote()
                                    << "Cannot list:" << cannot_list->ToLogString();
                            }
                            result.thumbnail.error = error;
                        }
                        result.read_ms = Milliseconds(timer);
                        Post(receiver, key, job, std::move(result));
                        return;
                    }
                    image = *cover;
                    result.thumbnail.cover = image;
                }
                if (vfs.IsOnlyInTheCloud(image)) {
                    in_the_cloud();
                    return;
                }
                LoadError error;
                std::optional<QByteArray> data = loader.Read(image, &error);
                result.read_ms = Milliseconds(timer);
                if (!data && error.read_error && error.read_error->kind == VfsError::Kind::Busy) {
                    held_off();
                    return;
                }
                if (!data) {
                    result.thumbnail.error = error;
                    Post(receiver, key, job, std::move(result));
                    return;
                }
                if (token.IsCancelled()) {
                    return;
                }
                // Decoding on the decoding threads: this thread reads the next
                // file. It waits there until the decoding memory budget has
                // room for it (docs/milestones/M18.5-memory.md).
                job->stage = JobStage::Read;
                LoadOptions options;
                options.fit_within = key.box;
                const TaskScheduler::Memory memory{loader.EstimateMemory(*data, options),
                                                   data->size()};
                scheduler.Submit(
                    TaskScheduler::Lane::Decode, priority,
                    [&loader, receiver, job, key, image, options, data = std::move(*data),
                     result = std::move(result)](const TaskToken& decoding) mutable {
                        if (decoding.IsCancelled()) {
                            return;
                        }
                        job->stage = JobStage::Decoding;
                        try {
                            LoadError error;
                            std::optional<LoadedImage> loaded =
                                loader.Decode(image, data, options, &error);
                            data.clear();
                            if (loaded) {
                                result.thumbnail.image = std::move(loaded->image);
                                result.thumbnail.warnings = loaded->warnings;
                                result.thumbnail.image_size =
                                    OrientedSize(loaded->stored_size, loaded->orientation);
                                result.decode_ms = loaded->decode_ms;
                                result.scale_ms = loaded->scale_ms;
                            } else {
                                result.thumbnail.error = error;
                            }
                            Post(receiver, key, job, std::move(result));
                        } catch (const std::exception& exception) {
                            PostFailure(receiver, key, job, image, LoadError::Stage::Decode,
                                        &exception);
                        } catch (...) {
                            PostFailure(receiver, key, job, image, LoadError::Stage::Decode,
                                        nullptr);
                        }
                    },
                    job->token, memory);
            } catch (const std::exception& exception) {
                PostFailure(receiver, key, job, image, LoadError::Stage::Read, &exception);
            } catch (...) {
                PostFailure(receiver, key, job, image, LoadError::Stage::Read, nullptr);
            }
        },
        job->token);
}

void ThumbnailService::Post(const std::shared_ptr<Receiver>& receiver, const Key& key,
                            const std::shared_ptr<Job>& job, Result result)
{
    // Locked while queuing: the service cannot be destroyed in between, and
    // a call queued to it is dropped if it is destroyed before it runs.
    const QMutexLocker lock(&receiver->mutex);
    ThumbnailService* service = receiver->service;
    if (service == nullptr) {
        return;
    }
    QMetaObject::invokeMethod(
        service,
        [service, key, job, result = std::move(result)]() mutable {
            service->OnJobDone(key, job, std::move(result));
        },
        Qt::QueuedConnection);
}

void ThumbnailService::OnJobDone(const Key& key, const std::shared_ptr<Job>& job, Result result)
{
    const auto it = jobs_.constFind(key);
    if (it == jobs_.cend() || it.value() != job) {
        // Dropped after it had passed its last check (Forget(), or a request
        // that no longer wanted it): what it made may be from before.
        return;
    }
    jobs_.erase(it);

    if (result.held_off) {
        emit ThumbnailHeldOff(key.path);
        if (checking_.remove(key)) {
            ++check_done_;
            emit CheckProgress(check_done_, check_total_);
        }
        StartChecks();
        FinishBatchIfIdle();
        return;
    }

    const Thumbnail& thumbnail = result.thumbnail;
    if (!thumbnail.image.isNull()) {
        ++statistics_.made;
    } else if (thumbnail.error) {
        ++statistics_.failed;
    } else if (thumbnail.only_in_the_cloud) {
        ++statistics_.only_in_the_cloud;
    } else {
        ++statistics_.without_cover;
    }
    statistics_.read_ms += result.read_ms;
    statistics_.decode_ms += result.decode_ms;
    statistics_.scale_ms += result.scale_ms;

    const qint64 cost = thumbnail.image.sizeInBytes() + kEntryBytes;
    // Made only to be checked, not kept where it would push out what is in
    // view; out of view while memory is low, not kept (MemoryWatch).
    const bool room = !(job->checking && cache_bytes_ + cost > max_cache_bytes_) &&
                      !(low_memory_ && !wanted_.contains(key));
    if (!thumbnail.image.isNull() && !room) {
        if (job->checking) {
            checked_.insert(key);
        }
    } else {
        if (thumbnail.error) {
            failed_.insert(key);
            if (thumbnail.error->reason == LoadError::Reason::OutOfMemory) {
                out_of_memory_.insert(key);
            }
        }
        // Each thumbnail kept for key replaces the one before.
        if (thumbnail.only_in_the_cloud) {
            in_the_cloud_.insert(key);
        } else {
            in_the_cloud_.remove(key);
        }
        Keep(key, std::move(result.thumbnail), cost);
        emit ThumbnailChanged(key.path);
    }
    if (checking_.remove(key)) {
        ++check_done_;
        emit CheckProgress(check_done_, check_total_);
    }

    StartChecks();
    FinishBatchIfIdle();
}

void ThumbnailService::SetLowMemory(bool low)
{
    low_memory_ = low;
    if (low) {
        DropOutOfView();
    }
}

void ThumbnailService::DropOutOfView()
{
    const QList<Key> keys = cache_.keys();
    for (const Key& key : keys) {
        if (const Thumbnail* thumbnail = Peek(key);
            thumbnail != nullptr && !thumbnail->image.isNull() && !wanted_.contains(key)) {
            Drop(key);
        }
    }
}

void ThumbnailService::StartChecks()
{
    const int limit =
        kCheckJobsPerThread * (scheduler_.GetThreadCount(TaskScheduler::Lane::Read) +
                               scheduler_.GetThreadCount(TaskScheduler::Lane::Decode));
    int running = 0;
    for (const std::shared_ptr<Job>& job : std::as_const(jobs_)) {
        running += job->checking ? 1 : 0;
    }
    while (running < limit && !check_queue_.empty()) {
        const Key key = check_queue_.front();
        check_queue_.pop_front();
        const auto node = checking_.constFind(key);
        if (node == checking_.cend() || jobs_.contains(key)) {
            continue;  // done or forgotten, or being made for the view
        }
        Start(*node, key, TaskScheduler::Priority::Background);
        ++running;
    }
}

void ThumbnailService::PostFailure(const std::shared_ptr<Receiver>& receiver, const Key& key,
                                   const std::shared_ptr<Job>& job, const VfsPath& path,
                                   LoadError::Stage stage, const std::exception* exception) noexcept
{
    try {
        Result result;
        result.thumbnail.error = ImageLoader::Unexpected(path, stage, exception);
        Post(receiver, key, job, std::move(result));
    } catch (...) {
        // Nothing more can be done: the job stays unfinished.
    }
}

void ThumbnailService::FinishBatchIfIdle()
{
    if (!jobs_.isEmpty() || !statistics_.timer.isValid()) {
        return;
    }
    const int count = statistics_.made + statistics_.failed + statistics_.without_cover +
                      statistics_.only_in_the_cloud;
    if (count > 0) {
        qCDebug(lcImage).noquote()
            << QStringLiteral(
                   "Thumbnails: %1 made, %2 failed, %3 without a cover, %4 only in the cloud in "
                   "%5 ms; on average read %6 ms, decode %7 ms, scale %8 ms")
                   .arg(statistics_.made)
                   .arg(statistics_.failed)
                   .arg(statistics_.without_cover)
                   .arg(statistics_.only_in_the_cloud)
                   .arg(statistics_.timer.elapsed())
                   .arg(statistics_.read_ms / count, 0, 'f', 1)
                   .arg(statistics_.decode_ms / count, 0, 'f', 1)
                   .arg(statistics_.scale_ms / count, 0, 'f', 1);
    }
    // A new batch starts with the next job, also after the jobs were dropped.
    statistics_ = Statistics{};
    // The failures pushed out of the cache meanwhile: forgotten, once a
    // batch, so that they do not pile up while nothing is checked.
    failed_.removeIf([this](const Key& key) { return !cache_.contains(key); });
    out_of_memory_.removeIf([this](const Key& key) { return !cache_.contains(key); });
    in_the_cloud_.removeIf([this](const Key& key) { return !cache_.contains(key); });
}

}  // namespace tsuzuku
