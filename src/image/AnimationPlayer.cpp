#include "image/AnimationPlayer.h"

#include <QDateTime>
#include <QElapsedTimer>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <utility>

#include "diagnostics/LogCategories.h"
#include "image/AnimationDecoder.h"
#include "image/FormatSniffer.h"
#include "image/ImageLoader.h"
#include "image/PageLoader.h"

namespace tsuzuku {

// Where tasks hand their results: the player, until it is destroyed.
struct AnimationPlayer::Receiver {
    QMutex mutex;
    AnimationPlayer* player = nullptr;
};

int AnimationPlayer::DisplayMs(int delay_ms, double speed)
{
    const int shown = delay_ms <= 10 ? 100 : delay_ms;
    // As long as an int holds at most, however long the delay and slow the
    // speed (code review: an overflow gave 1 ms).
    const double ms = std::round(shown / std::max(speed, 0.01));
    return static_cast<int>(
        std::clamp(ms, 1.0, static_cast<double>(std::numeric_limits<int>::max())));
}

AnimationPlayer::AnimationPlayer(const ImageLoader& loader, TaskScheduler& scheduler,
                                 QObject* parent)
    : QObject(parent),
      loader_(loader),
      scheduler_(scheduler),
      receiver_(std::make_shared<Receiver>()),
      token_(std::make_shared<TaskToken>())
{
    receiver_->player = this;
    clock_.start();
    frame_timer_.setSingleShot(true);
    frame_timer_.setTimerType(Qt::PreciseTimer);
    connect(&frame_timer_, &QTimer::timeout, this, &AnimationPlayer::Advance);
    indicator_timer_.setSingleShot(true);
    connect(&indicator_timer_, &QTimer::timeout, this, &AnimationPlayer::OnIndicatorTimer);
}

AnimationPlayer::~AnimationPlayer()
{
    {
        const QMutexLocker lock(&receiver_->mutex);
        receiver_->player = nullptr;
    }
    token_->Cancel();
}

void AnimationPlayer::SetLoop(bool loop)
{
    loop_ = loop;
    DropUnwanted();
    DecodeMore();
}

void AnimationPlayer::SetSpeed(double speed)
{
    speed_ = std::max(speed, 0.01);
    DropUnwanted();  // the frames for kStreamBufferMs are fewer or more
    DecodeMore();
}

void AnimationPlayer::SetMemoryLimit(qint64 bytes)
{
    memory_limit_ = std::max<qint64>(bytes, 0);
    UpdateKeepAll();
    DropUnwanted();
    DecodeMore();
}

void AnimationPlayer::SetFramesAtOnce(int count)
{
    frames_at_once_ = std::max(count, 1);
    DecodeMore();
}

int AnimationPlayer::FramesAtOnceFor(int setting, int processors, int decode_threads)
{
    // docs/milestones/M12-animation.md, 同時解碼: a third of the processors
    // keeps up with the large animations measured and leaves the others to
    // the pages.
    const int count = setting > 0 ? setting : std::clamp(processors / 3, 1, 4);
    return std::max(std::min(count, decode_threads), 1);
}

int AnimationPlayer::FramesAtOnceWithin(int count, QSize canvas)
{
    const qint64 bytes = std::max<qint64>(qint64(canvas.width()) * canvas.height() * 4, 1);
    return static_cast<int>(std::clamp<qint64>(kAtOnceBytes / bytes, 1, std::max(count, 1)));
}

void AnimationPlayer::Open(const VfsPath& path, int frame_count, QSize size,
                           const FrameTarget& target, std::optional<KeptFrames> kept,
                           QByteArray file)
{
    Reset();
    path_ = path;
    file_ = std::move(file);
    frame_count_ = std::max(frame_count, 1);
    open_failed_ = false;
    size_ = size;
    target_ = target;
    delays_ = QList<int>(frame_count_, -1);
    if (kept && kept->target == target && !kept->frames.isEmpty()) {
        // Its frames from the page cache: decoded no more when all are there.
        from_cache_ = true;
        plays_ = kept->plays;
        if (kept->complete) {
            frame_count_ = std::max(kept->frame_count, 1);
            delays_ = QList<int>(frame_count_, -1);
        }
        if (kept->damage) {
            // Its frames end before the damaged one (M24-01).
            frame_damage_ = kept->damage;
            frame_count_ = std::min(frame_count_, std::max(kept->frame_count, 1));
            delays_.resize(frame_count_);
        }
        for (qsizetype i = 0; i < kept->frames.size() && i < frame_count_; ++i) {
            frames_.insert(static_cast<int>(i), kept->frames.at(i));
            delays_[i] = kept->frames.at(i).delay_ms;
        }
    }
    UpdateKeepAll();
    DropUnwanted();  // the frames kept that no longer fit: the next ones only
    UpdateBytes();
    SetState(State::Paused);
    // How its frames are kept (docs/milestones/M12-animation.md, 記憶體與快取).
    const QString kept_as =
        keep_all_
            ? QStringLiteral("all kept (%1 MB)")
                  .arg(static_cast<double>(FrameBytes() * frame_count_) / (1 << 20), 0, 'f', 1)
            : QStringLiteral("decoded while playing (%1 frames kept)").arg(StreamWindow());
    qCDebug(lcImage).noquote() << QStringLiteral("Animation of %1 frames, %2%3: %4")
                                      .arg(frame_count_)
                                      .arg(kept_as,
                                           from_cache_ ? QStringLiteral(", from the cache")
                                                       : QString(),
                                           path.ToDisplayString());
    if (frame_damage_) {
        emit Damaged(*frame_damage_, frame_count_);  // found before, told again (M24-01)
    }
    if (autoplay_) {
        PlayJudged();
    }
}

void AnimationPlayer::PlayJudged()
{
    Play();
    // Whether its frames keep up, judged once the first are ready
    // (docs/milestones/M12-animation.md, 解碼跟不上時): once to the end while
    // it is open (M31.5, IMP-03: played judged again, it was timed from its
    // first start). One cut short by a pause goes on, timed from now (code
    // review); not opened yet, from when its file is read (OnOpened()).
    judging_ = stop_when_too_slow_ && state_ == State::Buffering && !judged_;
    if (judging_ && decoder_) {
        judged_from_ms_ = Now();
    }
}

qint64 AnimationPlayer::GetPlannedBytes() const
{
    if (state_ == State::Closed) {
        return 0;
    }
    return FrameBytes() * (keep_all_ ? frame_count_ : StreamWindow());
}

std::optional<KeptFrames> AnimationPlayer::Close()
{
    if (state_ != State::Closed) {
        StopWaiting();  // a wait under way counts
        // What playing it took (docs/milestones/M12-animation.md, 效能).
        const QString decoded =
            decoded_count_ == 0
                ? QStringLiteral("no frame decoded")
                : QStringLiteral(
                      "%1 frames decoded in %2 ms on average (at most %3 ms), scaled in %4 ms on "
                      "average")
                      .arg(decoded_count_)
                      .arg(decode_total_ms_ / decoded_count_, 0, 'f', 1)
                      .arg(decode_max_ms_, 0, 'f', 1)
                      .arg(scale_total_ms_ / decoded_count_, 0, 'f', 1);
        qCDebug(lcImage).noquote()
            << QStringLiteral("Animation closed, %1: %2; waited %3 times (%4 ms): %5")
                   .arg(keep_all_ ? QStringLiteral("all kept")
                                  : QStringLiteral("decoded while playing"),
                        decoded)
                   .arg(waits_)
                   .arg(waited_ms_, 0, 'f', 0)
                   .arg(path_.ToDisplayString());
    }
    std::optional<KeptFrames> kept;
    if (state_ != State::Closed && keep_all_ && frames_.contains(0)) {
        KeptFrames frames;
        frames.target = target_;
        frames.frame_count = frame_count_;
        frames.plays = plays_;
        for (int i = 0; i < frame_count_ && frames_.contains(i); ++i) {
            frames.frames.append(frames_.value(i));
        }
        frames.complete = frames.frames.size() == frame_count_;
        frames.damage = frame_damage_;
        kept = std::move(frames);
    }
    Reset();
    path_ = VfsPath();
    file_.clear();
    SetState(State::Closed);
    return kept;
}

void AnimationPlayer::SetTarget(const FrameTarget& target)
{
    if (state_ == State::Closed || target == target_) {
        return;
    }
    target_ = target;
    ++generation_;  // the frames under way are for the target before
    frames_.clear();
    from_cache_ = false;
    UpdateBytes();
    UpdateKeepAll();
    DecodeMore();
}

void AnimationPlayer::Play()
{
    if (state_ == State::Closed || IsPlaying() || frame_count_ < 2) {
        return;
    }
    if (state_ == State::Ended) {
        shown_index_ = -1;  // from the first frame again; the last shows meanwhile
    }
    active_ = true;
    step_to_ = -1;
    stalled_ = false;
    judging_ = false;  // asked to: it plays, whatever (Open() judges autoplay)
    SetState(State::Buffering);
    StartWaiting();
    Start();
    DecodeMore();
    TryResume();
}

void AnimationPlayer::Pause()
{
    if (!IsPlaying()) {
        return;
    }
    frame_timer_.stop();
    due_ms_ = -1;
    stalled_ = false;
    judging_ = false;
    StopWaiting();
    SetState(State::Paused);
}

void AnimationPlayer::TogglePlay()
{
    if (IsPlaying()) {
        Pause();
    } else {
        Play();
    }
}

void AnimationPlayer::NextFrame()
{
    if (state_ == State::Closed || frame_count_ < 2) {
        return;
    }
    Pause();
    // From the frame drawn; none yet: the page's image, which is the first.
    const int from = step_to_ >= 0 ? step_to_ : GetFrameIndex();
    step_one_way_ = step_to_ < 0 || (step_one_way_ && !step_back_);
    step_back_ = false;
    Step(from + 1 < frame_count_ ? from + 1 : 0);  // round, whatever the looping
}

void AnimationPlayer::PreviousFrame()
{
    if (state_ == State::Closed || frame_count_ < 2) {
        return;
    }
    Pause();
    const int from = step_to_ >= 0 ? step_to_ : GetFrameIndex();
    step_one_way_ = step_to_ < 0 || (step_one_way_ && step_back_);
    step_back_ = true;
    Step(from > 0 ? from - 1 : frame_count_ - 1);
}

void AnimationPlayer::Step(int index)
{
    active_ = true;
    judging_ = false;
    if (state_ == State::Ended) {
        SetState(State::Paused);
    }
    if (frames_.contains(index)) {
        step_to_ = -1;
        StopWaiting();
        Show(index);
        return;
    }
    step_to_ = index;  // shown once decoded
    StartWaiting();
    Start();
    DecodeMore();
}

void AnimationPlayer::SetManualClockForTesting(std::function<qint64()> now)
{
    manual_now_ = std::move(now);
    frame_timer_.stop();
    indicator_timer_.stop();
}

qint64 AnimationPlayer::Now() const
{
    if (manual_now_) {
        return manual_now_();
    }
    return clock_for_testing_ ? clock_for_testing_() : clock_.elapsed();
}

void AnimationPlayer::Advance()
{
    UpdateIndicator();
    if (state_ != State::Playing || due_ms_ < 0) {
        return;
    }
    if (Now() < due_ms_) {
        ScheduleNext();  // the timer came early
        return;
    }
    const int next = NextIndex(shown_index_);
    if (next < 0) {
        due_ms_ = -1;
        SetState(State::Ended);
        return;
    }
    if (!frames_.contains(next)) {
        // Late: it waits until more frames are ready than at the start.
        due_ms_ = -1;
        stalled_ = true;
        ++waits_;
        SetState(State::Buffering);
        StartWaiting();
        waiting_late_ = true;
        DecodeMore();
        return;
    }
    const qint64 due = due_ms_;  // when this frame was due
    Show(next);
    // From when it was due, so that the timer's small delays do not add up
    // (30 frames a second stay 30); from now when it came later than its own
    // time, without rushing through frames to catch up.
    const int shown_ms = DisplayMs(shown_.delay_ms, speed_);
    const qint64 now = Now();
    due_ms_ = (now - due < shown_ms ? due : now) + shown_ms;
    ScheduleNext();
}

void AnimationPlayer::Start()
{
    if (state_ == State::Closed || decoder_ || opening_) {
        return;
    }
    // Complete from the page cache: nothing to decode, unless the target
    // changes (DecodeMore() calls this then).
    if (static_cast<int>(frames_.size()) == frame_count_ && keep_all_) {
        return;
    }
    opening_ = true;
    scheduler_.Submit(
        TaskScheduler::Lane::Read, TaskScheduler::Priority::Current,
        [receiver = receiver_, &loader = loader_, path = path_, file = file_,
         session = session_](const TaskToken& token) {
            if (token.IsCancelled()) {
                return;
            }
            std::shared_ptr<AnimationDecoder> decoder;
            // Why it was not opened (M24-01: told, and listed with the
            // errors).
            LoadError error;
            error.path = path;
            error.stage = LoadError::Stage::Read;
            QString format;
            try {
                LoadError load_error;
                // The file as read for its page; read again only without it.
                std::optional<QByteArray> data =
                    !file.isEmpty() ? std::optional(file) : loader.Read(path, &load_error);
                if (!data) {
                    error = load_error;
                } else {
                    format = FormatName(SniffFormat(*data));
                    error.stage = LoadError::Stage::Decode;
                    error.detected_format = format;
                    DecodeError decode_error;
                    decoder =
                        AnimationDecoder::Open(std::move(*data), loader.GetMaxPixels(),
                                               PageLoader::GetDecoderThreads(), &decode_error);
                    if (!decoder) {
                        error.reason = decode_error.reason;
                        error.message = decode_error.message;
                    }
                }
            } catch (const std::exception& exception) {
                // As the pages' (M22-R1): told as not opened, not waited for.
                decoder.reset();
                error = ImageLoader::Unexpected(path, error.stage, &exception);
            } catch (...) {
                decoder.reset();
                error = ImageLoader::Unexpected(path, error.stage, nullptr);
            }
            error.time = QDateTime::currentDateTime();
            Post(receiver,
                 [session, decoder = std::move(decoder), error, format](AnimationPlayer* player) {
                     player->OnOpened(session, decoder, error, format);
                 });
        },
        token_);
}

void AnimationPlayer::OnOpened(int session, std::shared_ptr<AnimationDecoder> decoder,
                               const LoadError& error, const QString& format)
{
    if (session != session_) {
        return;  // another animation since
    }
    opening_ = false;
    if (!decoder) {
        qCWarning(lcImage).noquote() << QStringLiteral("Animation cannot be played (%1): %2")
                                            .arg(error.message, path_.ToDisplayString());
        open_failed_ = true;  // first: told with the state below (CanPlay())
        active_ = false;
        step_to_ = -1;
        judging_ = false;
        StopWaiting();
        if (IsPlaying()) {
            SetState(State::Paused);
        }
        emit Damaged(error, -1);
        return;
    }
    decoder_ = std::move(decoder);
    format_ = format;
    open_failed_ = false;  // opened when played again (code review)
    if (judging_) {
        judged_from_ms_ = Now();  // its file read: from here the frames decode
    }
    independent_ = decoder_->HasIndependentFrames();
    if (independent_) {
        qCDebug(lcImage).noquote()
            << QStringLiteral("Animation frames decoded on their own, %1 at once: %2")
                   .arg(GetFramesDecodedAtOnce())
                   .arg(path_.ToDisplayString());
    }
    // Found damaged before (its frames from the cache): they end before that
    // frame still, not at its file's count again (M31.5, IMP-04).
    const int file_frames = std::max(decoder_->GetFrameCount(), 1);
    frame_count_ = frame_damage_ ? std::min(frame_count_, file_frames) : file_frames;
    delays_.resize(frame_count_, -1);
    plays_ = decoder_->GetPlays();
    for (auto it = frames_.begin(); it != frames_.end();) {
        it = it.key() < frame_count_ ? std::next(it) : frames_.erase(it);
    }
    UpdateKeepAll();
    DropUnwanted();
    DecodeMore();
    TryResume();
}

void AnimationPlayer::DecodeMore()
{
    if (state_ == State::Closed || !active_ || opening_) {
        return;
    }
    // Every frame ready (all kept): none to look for, each frame shown (code
    // review).
    if (static_cast<int>(frames_.size()) >= frame_count_) {
        return;
    }
    if (decoder_ && independent_) {
        DecodeAlone();
    } else if (!decoding_) {
        DecodeInOrder();
    }
}

void AnimationPlayer::DecodeInOrder()
{
    // The first frame wanted and not ready, in the order they show.
    int wanted = -1;
    if (step_to_ >= 0 && !frames_.contains(step_to_)) {
        wanted = step_to_;
    } else if (IsShownStale() && !frames_.contains(shown_index_)) {
        wanted = shown_index_;
    } else {
        for (const int index : Ahead(keep_all_ ? frame_count_ : StreamWindow())) {
            if (!frames_.contains(index)) {
                wanted = index;
                break;
            }
        }
    }
    if (wanted < 0) {
        return;  // all ready
    }
    if (!decoder_) {
        Start();
        return;
    }
    // The decoder gives the frames in order: back to the first for one
    // before it.
    const bool rewind = wanted < next_decode_;
    const int index = rewind ? 0 : next_decode_;
    decoding_ = true;
    SubmitDecode(index, rewind, IsWanted(index) && !frames_.contains(index), false);
}

void AnimationPlayer::DecodeAlone()
{
    // The frames wanted and not ready, in the order they show, each decoded
    // on its own, as many at once as it may (docs/milestones/
    // M12-animation.md, 同時解碼).
    QList<int> wanted;
    if (step_to_ >= 0) {
        wanted.append(step_to_);
    }
    if (IsShownStale()) {
        wanted.append(shown_index_);
    }
    wanted.append(Ahead(keep_all_ ? frame_count_ : StreamWindow()));
    const int at_once = GetFramesDecodedAtOnce();
    for (const int index : std::as_const(wanted)) {
        if (static_cast<int>(decoding_at_.size()) >= at_once) {
            return;
        }
        if (!frames_.contains(index) && !decoding_at_.contains(index)) {
            decoding_at_.insert(index);
            SubmitDecode(index, false, true, true);
        }
    }
}

void AnimationPlayer::SubmitDecode(int index, bool rewind, bool prepare, bool alone)
{
    // The frame on its whole canvas and, prepared, as shown: within the
    // decoding memory budget (docs/milestones/M18.5-memory.md).
    const TaskScheduler::Memory memory{ImageBytes(size_) + (prepare ? ImageBytes(target_.size) : 0),
                                       0};
    scheduler_.Submit(
        TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
        [receiver = receiver_, decoder = decoder_, target = target_, index, rewind, prepare, alone,
         session = session_, generation = generation_, path = path_](const TaskToken& token) {
            if (token.IsCancelled()) {
                return;
            }
            Decoded decoded;
            decoded.index = index;
            decoded.alone = alone;
            DecodeError error;
            QElapsedTimer timer;
            timer.start();
            try {
                std::optional<AnimationFrame> frame;
                if (alone) {
                    frame = decoder->DecodeAt(index, &error);
                } else if (!rewind || decoder->Rewind(&error)) {
                    frame = decoder->Next(&error);
                } else {
                    decoded.stop = true;
                }
                // Not the end: it may do once memory is free again (also in
                // order, M31.5: IMP-01, not damage).
                if (!frame && error.reason == LoadError::Reason::OutOfMemory) {
                    decoded.stop = true;
                }
                decoded.decode_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
                if (!frame) {
                    decoded.error = error.message;  // empty: the end
                } else {
                    PreparedFrame prepared;
                    prepared.delay_ms = frame->delay_ms;
                    if (prepare) {
                        timer.restart();
                        if (target.size.isEmpty()) {
                            prepared.image = frame->image;
                        } else {
                            prepared.image = PageLoader::ScaleSafely(
                                frame->image, target.quarter_turns, target.size, QRect(),
                                target.interpolation, PageLoader::GetDecoderThreads());
                            prepared.image.setDevicePixelRatio(target.device_pixel_ratio);
                        }
                        decoded.scale_ms = static_cast<double>(timer.nsecsElapsed()) / 1e6;
                        if (prepared.image.isNull()) {
                            decoded.error =
                                QStringLiteral("cannot scale the frame (out of memory)");
                            decoded.stop = true;
                            frame.reset();
                        }
                    }
                    if (frame) {
                        decoded.frame = std::move(prepared);
                    }
                }
            } catch (const std::exception& exception) {
                // Stopped as when memory runs out (M22-R1): played again once
                // asked, not waited for.
                decoded.frame.reset();
                decoded.error =
                    ImageLoader::Unexpected(path, LoadError::Stage::Decode, &exception).message;
                decoded.stop = true;
            } catch (...) {
                decoded.frame.reset();
                decoded.error =
                    ImageLoader::Unexpected(path, LoadError::Stage::Decode, nullptr).message;
                decoded.stop = true;
            }
            Post(receiver,
                 [session, generation, decoded = std::move(decoded)](AnimationPlayer* player) {
                     player->OnDecoded(session, generation, decoded);
                 });
        },
        token_, memory);
}

void AnimationPlayer::OnDecoded(int session, int generation, const Decoded& decoded)
{
    if (session != session_) {
        return;  // of the decoder of another animation
    }
    if (decoded.alone) {
        decoding_at_.remove(decoded.index);
    } else {
        decoding_ = false;
    }
    decode_ms_ = decoded.decode_ms;
    scale_ms_ = decoded.scale_ms;
    if (decoded.frame) {
        ++decoded_count_;
        decode_total_ms_ += decoded.decode_ms;
        decode_max_ms_ = std::max(decode_max_ms_, decoded.decode_ms);
        scale_total_ms_ += decoded.scale_ms;
    }
    if (!decoded.frame && decoded.stop) {
        // Not the end (code review): it stops, its frames as they are, and
        // plays again once asked; the decoder goes back to the first then.
        qCWarning(lcImage).noquote()
            << QStringLiteral("Animation frame %1 cannot be prepared (%2): %3")
                   .arg(decoded.index + 1)
                   .arg(decoded.error, path_.ToDisplayString());
        next_decode_ = std::numeric_limits<int>::max();
        active_ = false;
        step_to_ = -1;
        Pause();
        StopWaiting();
        return;
    }
    if (!decoded.frame) {
        // The end, or a frame that cannot be decoded: the frames before it
        // are all it has.
        if (!decoded.error.isEmpty()) {
            qCWarning(lcImage).noquote()
                << QStringLiteral("Animation frame %1 cannot be decoded (%2): %3")
                       .arg(decoded.index + 1)
                       .arg(decoded.error, path_.ToDisplayString());
        }
        // Frames decoded at once can fail after later ones, or after one
        // before them: the first that failed counts.
        const int frames_before = frame_count_;
        frame_count_ = std::min(frame_count_, decoded.index);
        next_decode_ = decoded.index;  // the decoder is past them: back first
        delays_.resize(std::max(frame_count_, 0));
        for (auto it = frames_.begin(); it != frames_.end();) {
            it = it.key() < frame_count_ ? std::next(it) : frames_.erase(it);
        }
        UpdateBytes();
        if (frame_count_ < frames_before) {
            // Fewer than its file has (M24-01): told, and listed with the
            // errors; kept with its frames, to be told again.
            LoadError damage;
            damage.path = path_;
            damage.stage = LoadError::Stage::Decode;
            damage.reason = LoadError::Reason::Corrupt;
            damage.detected_format = format_;
            damage.message = decoded.error.isEmpty()
                                 ? QStringLiteral("frame %1 is missing: the file ends before it")
                                       .arg(decoded.index + 1)
                                 : QStringLiteral("frame %1 cannot be decoded: %2")
                                       .arg(QString::number(decoded.index + 1), decoded.error);
            damage.time = QDateTime::currentDateTime();
            frame_damage_ = damage;
            emit Damaged(damage, frame_count_);
        }
        if (frame_count_ < 2) {
            // Nothing to play: the page's image stays.
            active_ = false;
            step_to_ = -1;
            StopWaiting();
            if (IsPlaying()) {
                SetState(State::Paused);
            }
            return;
        }
        if (step_to_ >= frame_count_) {
            step_to_ = 0;
        }
        UpdateKeepAll();
        TryResume();
        DecodeMore();
        return;
    }
    if (!decoded.alone) {
        next_decode_ = decoded.index + 1;
    }
    if (decoded.index < delays_.size()) {
        delays_[decoded.index] = decoded.frame->delay_ms;
    }
    // A frame decoded at once may come after the animation was found to end
    // before it.
    const bool on_the_way = IsOnTheWay(decoded.index);
    if (generation == generation_ && decoded.index < frame_count_ &&
        !decoded.frame->image.isNull() && (IsWanted(decoded.index) || on_the_way) &&
        !frames_.contains(decoded.index)) {
        frames_.insert(decoded.index, *decoded.frame);
        UpdateBytes();
    }
    if (step_to_ >= 0 && frames_.contains(step_to_)) {
        const int index = step_to_;
        step_to_ = -1;
        StopWaiting();
        Show(index);
        return;  // Show() decodes on
    }
    if (on_the_way && frames_.contains(decoded.index)) {
        // On the way to the frame stepped to, as when a key is held down
        // (M12-03): shown meanwhile; the wait for that one counts from now.
        StopWaiting();
        StartWaiting();
        Show(decoded.index);
        return;
    }
    if (decoded.index == shown_index_ && !(shown_target_ == target_) &&
        frames_.contains(shown_index_)) {
        // The frame shown, now for the target: in place of the stretched one.
        shown_ = frames_.value(shown_index_);
        shown_target_ = target_;
        emit FrameChanged();
    }
    if (state_ == State::Buffering && !EnoughReady()) {
        StopIfTooSlow(false);  // over the second buffered first already
    }
    TryResume();
    DecodeMore();
}

bool AnimationPlayer::IsWanted(int index) const
{
    if (keep_all_ || index == step_to_ || (index == shown_index_ && IsShownStale())) {
        return true;
    }
    return Ahead(StreamWindow()).contains(index);
}

bool AnimationPlayer::IsOnTheWay(int index) const
{
    // Stepped one way only (code review): stepped back and then on, the
    // frame stepped to can be behind the one drawn, and those ahead are not
    // on the way.
    if (step_to_ < 0 || !step_one_way_ || frame_count_ < 2) {
        return false;
    }
    // How many steps from the frame drawn, in the direction stepped.
    const int from = GetFrameIndex();
    const auto steps = [this, from](int to) {
        return step_back_ ? (from - to + frame_count_) % frame_count_
                          : (to - from + frame_count_) % frame_count_;
    };
    const int to_index = steps(index);
    return to_index > 0 && to_index < steps(step_to_);
}

bool AnimationPlayer::IsShownStale() const
{
    return !IsPlaying() && has_shown_ && shown_index_ >= 0 && !(shown_target_ == target_);
}

QList<int> AnimationPlayer::Ahead(int count) const
{
    // Kept frames are wanted all round; without looping, the others up to
    // the end.
    const bool round = loop_ || keep_all_;
    QList<int> indices;
    int index = shown_index_;
    for (int i = 0; i < std::min(count, frame_count_); ++i) {
        index = index + 1 < frame_count_ ? index + 1 : round ? 0 : -1;
        if (index < 0) {
            break;
        }
        indices.append(index);
    }
    return indices;
}

int AnimationPlayer::StreamWindow() const
{
    const qint64 by_memory = memory_limit_ / std::max<qint64>(FrameBytes(), 1);
    // The frames for kStreamBufferMs: their delays as far as known, else
    // 100 ms each.
    int count = 0;
    qint64 ms = 0;
    int index = shown_index_;
    while (count < frame_count_ && ms < kStreamBufferMs) {
        index = index + 1 < frame_count_ ? index + 1 : 0;
        const int delay = delays_.value(index, -1);
        ms += DisplayMs(delay < 0 ? 100 : delay, speed_);
        ++count;
    }
    return static_cast<int>(
        std::clamp<qint64>(std::min<qint64>(count, by_memory), 2, std::max(frame_count_, 2)));
}

void AnimationPlayer::DropUnwanted()
{
    if (keep_all_ || frames_.isEmpty()) {
        return;
    }
    const QList<int> wanted = Ahead(StreamWindow());
    for (auto it = frames_.begin(); it != frames_.end();) {
        it = wanted.contains(it.key()) || it.key() == step_to_ ? std::next(it) : frames_.erase(it);
    }
    UpdateBytes();
}

void AnimationPlayer::UpdateKeepAll()
{
    keep_all_ = FrameBytes() * frame_count_ <= memory_limit_;
}

qint64 AnimationPlayer::FrameBytes() const
{
    const QSize size = target_.size.isEmpty() ? size_ : target_.size;
    return qint64(size.width()) * size.height() * 4;
}

int AnimationPlayer::NextIndex(int index) const
{
    if (index + 1 < frame_count_) {
        return index + 1;
    }
    return loop_ ? 0 : -1;
}

bool AnimationPlayer::EnoughReady() const
{
    const qint64 threshold = !stalled_   ? kStartBufferMs
                             : keep_all_ ? std::numeric_limits<qint64>::max()
                                         : kStreamBufferMs;
    const int window = keep_all_ ? frame_count_ : StreamWindow();
    qint64 ms = 0;
    int index = shown_index_;
    for (int ready = 0; ready < frame_count_;) {
        index = NextIndex(index);
        if (index < 0) {
            return true;  // ready up to the end, without looping
        }
        if (!frames_.contains(index)) {
            return false;
        }
        ms += DisplayMs(frames_.value(index).delay_ms, speed_);
        ++ready;
        if (ms >= threshold || ready >= window) {
            return true;
        }
    }
    return true;  // a whole round is ready
}

void AnimationPlayer::TryResume()
{
    if (state_ != State::Buffering || !EnoughReady()) {
        return;
    }
    if (StopIfTooSlow(true)) {
        return;
    }
    StopWaiting();
    // After a wait the frame shown has had its time: the next one; after a
    // pause it shows for its time again; at the start, the first.
    const bool show_next = stalled_ || shown_index_ < 0;
    stalled_ = false;
    if (show_next) {
        const int next = NextIndex(shown_index_);
        if (next < 0) {
            due_ms_ = -1;
            SetState(State::Ended);
            return;
        }
        SetState(State::Playing);
        Show(next);
    } else {
        SetState(State::Playing);
    }
    due_ms_ = Now() + DisplayMs(shown_.delay_ms, speed_);
    ScheduleNext();
}

bool AnimationPlayer::StopIfTooSlow(bool ready)
{
    if (!judging_ || judged_from_ms_ < 0) {
        return false;
    }
    if (keep_all_) {
        // All kept: from the second round on it only draws (the owner: only
        // those decoded again and again are judged).
        judging_ = !ready;
        judged_ = ready;
        return false;
    }
    // The frames ready to play from the first, and how long they play.
    int count = 0;
    qint64 play_ms = 0;
    for (int index = NextIndex(shown_index_);
         index >= 0 && frames_.contains(index) && count < frame_count_; index = NextIndex(index)) {
        play_ms += DisplayMs(frames_.value(index).delay_ms, speed_);
        ++count;
    }
    const qint64 taken_ms = Now() - judged_from_ms_;
    // Buffered: they took longer than they play, with a margin
    // (kTooSlowShare). On their way: longer than the most it buffers first,
    // before playing (kStartBufferMs).
    const double taken_at_pace = static_cast<double>(taken_ms) * kTooSlowShare;
    const bool too_slow = taken_at_pace > static_cast<double>(ready ? play_ms : kStartBufferMs);
    if (!too_slow) {
        judging_ = !ready;
        judged_ = ready;
        return false;
    }
    judging_ = false;
    judged_ = true;
    const double needed = play_ms > 0 ? count * 1000.0 / static_cast<double>(play_ms) : 0.0;
    const double decoded = taken_ms > 0 ? count * 1000.0 / static_cast<double>(taken_ms) : 0.0;
    qCInfo(lcImage).noquote()
        << QStringLiteral(
               "Animation not played by itself: %1 frames a second needed, %2 decoded: %3")
               .arg(needed, 0, 'f', 1)
               .arg(decoded, 0, 'f', 1)
               .arg(path_.ToDisplayString());
    // The page's image, the first frame, stays; the frames decoded too.
    Pause();
    emit TooSlowToPlay(needed, decoded);
    return true;
}

void AnimationPlayer::Show(int index)
{
    shown_index_ = index;
    drawn_index_ = index;
    shown_ = frames_.value(index);
    shown_target_ = target_;
    has_shown_ = true;
    DropUnwanted();
    emit FrameChanged();
    DecodeMore();
}

void AnimationPlayer::ScheduleNext()
{
    if (manual_now_ || due_ms_ < 0) {
        return;
    }
    frame_timer_.start(static_cast<int>(std::max<qint64>(due_ms_ - Now(), 0)));
}

void AnimationPlayer::SetState(State state)
{
    if (state_ != state) {
        state_ = state;
        emit StateChanged();
    }
}

void AnimationPlayer::StartWaiting()
{
    if (waiting_since_ >= 0) {
        return;
    }
    waiting_since_ = Now();
    if (!manual_now_) {
        indicator_timer_.start(kIndicatorDelayMs);
    }
}

void AnimationPlayer::StopWaiting()
{
    if (waiting_since_ >= 0) {
        if (waiting_late_) {
            waited_ms_ += static_cast<double>(Now() - waiting_since_);
        }
        waiting_since_ = -1;
        waiting_late_ = false;
    }
    indicator_timer_.stop();
    if (indicator_) {
        indicator_ = false;
        emit IndicatorChanged();
    }
}

void AnimationPlayer::UpdateIndicator()
{
    // Once shown, until the wait is over (StopWaiting()).
    const bool waiting = waiting_since_ >= 0;
    const bool shown = waiting && (indicator_ || Now() - waiting_since_ >= kIndicatorDelayMs);
    if (shown != indicator_) {
        indicator_ = shown;
        emit IndicatorChanged();
    }
}

void AnimationPlayer::OnIndicatorTimer()
{
    // Waited kIndicatorDelayMs by the timer: shown, whatever the clock says.
    // Windows' coarse timers come up to about 15 ms before the steady clock
    // has the time pass; it was then hidden all that wait (M12-09).
    if (waiting_since_ >= 0 && !indicator_) {
        indicator_ = true;
        emit IndicatorChanged();
    }
}

void AnimationPlayer::UpdateBytes()
{
    qint64 bytes = 0;
    for (const PreparedFrame& frame : std::as_const(frames_)) {
        bytes += frame.image.sizeInBytes();
    }
    if (bytes != bytes_) {
        bytes_ = bytes;
        emit BytesChanged();
    }
}

void AnimationPlayer::Reset()
{
    // The tasks under way go on with the decoder they have; what they hand
    // back is stale.
    token_->Cancel();
    token_ = std::make_shared<TaskToken>();
    ++session_;
    ++generation_;
    frame_timer_.stop();
    StopWaiting();
    decoder_.reset();
    frame_damage_.reset();
    format_.clear();
    independent_ = false;
    opening_ = false;
    decoding_ = false;
    decoding_at_.clear();
    next_decode_ = 0;
    active_ = false;
    frames_.clear();
    delays_.clear();
    UpdateBytes();
    from_cache_ = false;
    frame_count_ = 0;
    plays_ = 0;
    shown_index_ = -1;
    has_shown_ = false;
    drawn_index_ = 0;
    shown_ = PreparedFrame();
    shown_target_ = FrameTarget();
    stalled_ = false;
    step_to_ = -1;
    step_back_ = false;
    step_one_way_ = true;
    judging_ = false;
    judged_from_ms_ = -1;
    judged_ = false;
    due_ms_ = -1;
    decode_ms_ = 0.0;
    scale_ms_ = 0.0;
    waits_ = 0;
    waited_ms_ = 0.0;
    decoded_count_ = 0;
    decode_total_ms_ = 0.0;
    decode_max_ms_ = 0.0;
    scale_total_ms_ = 0.0;
}

void AnimationPlayer::Post(const std::shared_ptr<Receiver>& receiver,
                           std::function<void(AnimationPlayer*)> call) noexcept
{
    try {
        // Locked while queuing: the player cannot be destroyed in between,
        // and a call queued to it is dropped if it is destroyed before it runs.
        const QMutexLocker lock(&receiver->mutex);
        AnimationPlayer* player = receiver->player;
        if (player == nullptr) {
            return;
        }
        QMetaObject::invokeMethod(
            player, [player, call = std::move(call)]() mutable { call(player); },
            Qt::QueuedConnection);
    } catch (...) {
        // Nothing more can be done: the result is lost.
    }
}

}  // namespace tsuzuku
