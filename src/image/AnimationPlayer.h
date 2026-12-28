#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSet>
#include <QSize>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>

#include "diagnostics/LoadError.h"
#include "image/AnimationFrames.h"
#include "utils/TaskScheduler.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

class AnimationDecoder;
class ImageLoader;

// Plays the animation of the page shown (docs/milestones/M12-animation.md):
// reads its file, decodes and prepares its frames for their target in the
// background, one at a time and in order (several at once when each can be
// decoded on its own: 同時解碼), and shows each for its time, as
// fast as the speed says. Waits (buffers) before playing, and when the frames
// are late, until enough are ready. Keeps every frame when they fit in the
// memory it may use, then decodes nothing more; else only the next ones,
// decoded again each time round. From the main thread.
class AnimationPlayer : public QObject {
    Q_OBJECT

public:
    enum class State {
        Closed,     // no animation
        Paused,     // a frame shows and stays (also before playing)
        Buffering,  // to play once enough frames are ready
        Playing,
        Ended,  // played once without looping: the last frame stays
    };

    // Before playing, frames to show for this long are ready first; while
    // playing without keeping every frame, frames are decoded this far ahead,
    // and after a wait, it plays on once they are (docs/milestones/
    // M12-animation.md, 緩衝).
    static constexpr int kStartBufferMs = 1000;
    static constexpr int kStreamBufferMs = 2000;
    // The loading indicator shows after waiting this long.
    static constexpr int kIndicatorDelayMs = 200;

    // How long a frame of delay_ms is shown at speed, in milliseconds: delays
    // of 10 ms or less are shown 100 ms, as browsers do; at least 1.
    static int DisplayMs(int delay_ms, double speed);

    // loader reads the files and gives the pixel limit; scheduler runs the
    // reading and decoding. Both outlive the player's tasks.
    AnimationPlayer(const ImageLoader& loader, TaskScheduler& scheduler, QObject* parent = nullptr);
    ~AnimationPlayer() override;

    // Whether opening plays at once (viewer.preview_mode.animation_autoplay).
    void SetAutoplay(bool autoplay) { autoplay_ = autoplay; }
    bool GetAutoplay() const { return autoplay_; }
    // Whether it plays on from the first frame after the last, whatever the
    // file says; else it ends on the last (animation_loop).
    void SetLoop(bool loop);
    bool GetLoop() const { return loop_; }
    // How fast it plays (animation_speed): from the next frame on.
    void SetSpeed(double speed);
    double GetSpeed() const { return speed_; }
    // The memory the frames may take: all of them are kept when they fit,
    // else only the next few (the page cache's limit less what it keeps).
    void SetMemoryLimit(qint64 bytes);
    qint64 GetMemoryLimit() const { return memory_limit_; }
    // How many frames are decoded at once when each can be decoded on its own
    // (WebP of whole frames, docs/milestones/M12-animation.md, 同時解碼); the
    // others are decoded one at a time, in order. At least 1.
    void SetFramesAtOnce(int count);
    int GetFramesAtOnce() const { return frames_at_once_; }
    // The frames decoded at once for animation_frames_at_once (setting): 0
    // for a third of the processors, 1 to 4; never more than the decoding
    // threads.
    static int FramesAtOnceFor(int setting, int processors, int decode_threads);
    // Whether an animation opened with autoplay, decoded while it plays (its
    // frames do not all fit), stays on its first frame when they decode
    // slower than they play: TooSlowToPlay() then (docs/milestones/
    // M12-animation.md, 解碼跟不上時; animation_too_slow). Off unless set.
    void SetStopWhenTooSlow(bool stop) { stop_when_too_slow_ = stop; }
    bool GetStopWhenTooSlow() const { return stop_when_too_slow_; }
    // Too slow when its frames decode at less than this share of their pace:
    // as it starts, the pages around are often being read and decoded too,
    // and it measures slower than it plays (an animation decoding 72 frames a
    // second measured 56.5).
    static constexpr double kTooSlowShare = 0.8;
    // Each frame decoded at once has its whole canvas while it decodes, which
    // the frames' memory does not count: together at most this much.
    static constexpr qint64 kAtOnceBytes = qint64(256) << 20;
    // Of count frames at once, as many as canvases of size fit in
    // kAtOnceBytes; at least 1.
    static int FramesAtOnceWithin(int count, QSize canvas);

    // Starts the animation of the page at path: frame_count frames (its
    // decoder may find fewer) on a canvas of size (upright), for target.
    // kept: its frames kept from before, used when they are for target.
    // file: the file as read for the page (LoadedImage::file), played from
    // instead of reading it again (docs/milestones/M17-rar-7z.md, M12-R5);
    // empty, read when it starts. Shows the first frame; plays at once with
    // autoplay (buffering first), else decodes nothing until asked to play or
    // step.
    void Open(const VfsPath& path, int frame_count, QSize size, const FrameTarget& target,
              std::optional<KeptFrames> kept = std::nullopt, QByteArray file = {});
    // Stops: decoding ends and the frames go; those to keep (when they all
    // fit), from the first, are given back for the page cache.
    std::optional<KeptFrames> Close();
    bool IsOpen() const { return state_ != State::Closed; }
    VfsPath GetPath() const { return path_; }

    // The view changed: the frames from now on are prepared for target; the
    // frame shown is stretched until then.
    void SetTarget(const FrameTarget& target);
    FrameTarget GetTarget() const { return target_; }

    void Play();
    // As Play(), judged as one opened with autoplay is (SetStopWhenTooSlow()):
    // the double page's second animation at its first turn, playing by
    // itself (docs/milestones/M13-double-page.md, 雙頁時的動畫).
    void PlayJudged();
    void Pause();
    void TogglePlay();
    // A frame on or back, paused; shown once it is ready.
    void NextFrame();
    void PreviousFrame();

    State GetState() const { return state_; }
    // Whether it plays or waits to: the button then shows "pause".
    bool IsPlaying() const { return state_ == State::Playing || state_ == State::Buffering; }
    // Whether the loading indicator shows: frames awaited for longer than
    // kIndicatorDelayMs.
    bool IsIndicatorShown() const { return indicator_; }
    int GetFrameIndex() const { return has_shown_ ? drawn_index_ : 0; }
    // A frame stepped to (NextFrame(), PreviousFrame()) not shown yet, the
    // frames on the way shown meanwhile.
    bool IsStepping() const { return step_to_ >= 0; }
    // The frames as far as known: fewer when the decoder finds fewer, or
    // fails on one.
    int GetFrameCount() const { return frame_count_; }
    // Whether it has something to play: two frames or more as far as known,
    // and its file opened (docs/milestones/M24-core-fixes.md: taking turns,
    // one that cannot play hands over).
    bool CanPlay() const { return !open_failed_ && frame_count_ >= 2; }
    int GetPlays() const { return plays_; }
    // The frame shown and its target: none before the first is ready (the
    // page's image is drawn).
    const PreparedFrame* GetShownFrame() const { return has_shown_ ? &shown_ : nullptr; }
    FrameTarget GetShownTarget() const { return shown_target_; }

    // What the frames take, and how: for the page cache and the debug
    // overlay.
    qint64 GetBytes() const { return bytes_; }
    // The most they take as they are kept: all of them, or those decoded
    // ahead while it plays; none when closed. The double page's second
    // animation has the room the first leaves (M13).
    qint64 GetPlannedBytes() const;
    bool IsStreaming() const { return !keep_all_; }
    int GetReadyCount() const { return static_cast<int>(frames_.size()); }
    bool IsFromCache() const { return from_cache_; }
    double GetDecodeMs() const { return decode_ms_; }  // the last frame's
    double GetScaleMs() const { return scale_ms_; }
    // While it played, the times frames were late and how long it waited for
    // them (not the buffering before it starts).
    int GetWaitCount() const { return waits_; }
    double GetWaitedMs() const { return waited_ms_; }
    // Frames decoded since it was opened: none when all came from the cache.
    int GetDecodedCount() const { return decoded_count_; }
    // How many of its frames are decoded at once: when each can be decoded on
    // its own, as known once its file is open; else 1.
    int GetFramesDecodedAtOnce() const
    {
        return independent_ ? FramesAtOnceWithin(frames_at_once_, size_) : 1;
    }
    bool IsDecodingAtOnce() const { return GetFramesDecodedAtOnce() > 1; }
    // The frames being decoded now.
    int GetDecodingCount() const
    {
        return static_cast<int>(decoding_at_.size()) + (decoding_ ? 1 : 0);
    }

    // For tests: the time from now(), in milliseconds, in place of the
    // steady clock; frames then advance by Advance() only, and the indicator
    // as Advance() finds it.
    void SetManualClockForTesting(std::function<qint64()> now);
    // For tests: the time from now(), in milliseconds, in place of the
    // steady clock, the timers running as they do.
    void SetClockForTesting(std::function<qint64()> now) { clock_for_testing_ = std::move(now); }
    // Shows the next frame when the shown one's time is up (its timer calls
    // it); updates the indicator.
    void Advance();
    // When the shown frame's time is up, on the clock; -1 when not playing.
    qint64 GetDueMs() const { return due_ms_; }

signals:
    void FrameChanged();      // another frame shows
    void StateChanged();      // opened, playing, paused, ended, closed...
    void IndicatorChanged();  // the loading indicator shows or goes
    void BytesChanged();      // the frames took or let go of memory
    // Not played by itself (SetStopWhenTooSlow()): the frames a second it
    // needs at its speed, and those decoded while it buffered.
    void TooSlowToPlay(double needed_per_second, double decoded_per_second);
    // Its file cannot be played whole (docs/milestones/M24-core-fixes.md,
    // M24-01): it could not be opened (frames_played -1, error says why), or
    // a frame cannot be decoded, and only the frames_played before it play
    // (none under two). Each time it is found: opened, or played to that
    // frame; and when it is opened again with its frames from the cache.
    // Not for memory running out while playing, nor for being too slow.
    void Damaged(const tsuzuku::LoadError& error, int frames_played);

private:
    struct Receiver;
    // The result of a task: the frame at index (its image null when it was
    // only decoded past), or why it failed, or the end; decoded on its own
    // (alone) or by the decoder in order.
    struct Decoded {
        int index = 0;
        bool alone = false;
        std::optional<PreparedFrame> frame;
        QString error;  // empty with nothing: the decoder found no more frames
        // Nothing, though not the end: the frame could not be prepared
        // (memory), or the decoder could not go back to the first.
        bool stop = false;
        double decode_ms = 0.0;
        double scale_ms = 0.0;
    };

    qint64 Now() const;
    // Reads the file and opens its decoder, unless done or under way.
    void Start();
    // error: why it was not opened, without a decoder; format: its file's
    // (FormatName()), for its errors.
    void OnOpened(int session, std::shared_ptr<AnimationDecoder> decoder, const LoadError& error,
                  const QString& format);
    // Asks for the frames wanted to be decoded: with the decoder in order,
    // the next, if none is under way; each on its own, as many at once as it
    // may.
    void DecodeMore();
    void DecodeInOrder();
    void DecodeAlone();
    // Decodes frame index in a task: on its own (alone), or the decoder's
    // next, back to the first before (rewind); scaled for the target unless
    // it is only decoded past (prepare).
    void SubmitDecode(int index, bool rewind, bool prepare, bool alone);
    void OnDecoded(int session, int generation, const Decoded& decoded);
    // Stepped to a frame not ready yet: whether frame index is between the
    // one drawn and it, in the direction stepped (shown as it comes).
    bool IsOnTheWay(int index) const;
    // Whether frames are wanted: all when they fit, else the next few after
    // the one shown.
    bool IsWanted(int index) const;
    // Not playing, the frame shown is for a target before: it is prepared
    // again first, to show in place of the stretched one.
    bool IsShownStale() const;
    // The frames after the one shown, in the order they will be shown
    // (looping), up to count.
    QList<int> Ahead(int count) const;
    int StreamWindow() const;
    // Drops the frames not wanted any more (playing without keeping all).
    void DropUnwanted();
    // Decides whether all frames fit: from the frame size for the target.
    void UpdateKeepAll();
    qint64 FrameBytes() const;
    int NextIndex(int index) const;  // -1 at the end, without looping
    // Whether enough frames after the one shown are ready to play: for
    // kStartBufferMs at first; after frames were late, all of them when they
    // fit, else kStreamBufferMs; or the window, or up to the end.
    bool EnoughReady() const;
    // Plays on, waiting, once enough frames are ready.
    void TryResume();
    // Opened with autoplay, decoded while it plays: whether its frames,
    // buffered first (ready) or still on their way, decode slower than they
    // play; if so it stays paused on its first frame and says so. Judged
    // once.
    bool StopIfTooSlow(bool ready);
    // Shows frame index, paused, once it is ready.
    void Step(int index);
    void Show(int index);
    void ScheduleNext();
    void SetState(State state);
    void StartWaiting();
    void StopWaiting();
    void UpdateIndicator();
    void OnIndicatorTimer();
    void UpdateBytes();
    void Reset();
    // Queues call to the player on its thread, unless it is gone by then.
    static void Post(const std::shared_ptr<Receiver>& receiver,
                     std::function<void(AnimationPlayer*)> call) noexcept;

    const ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::shared_ptr<Receiver> receiver_;

    bool autoplay_ = true;
    bool loop_ = true;
    double speed_ = 1.0;
    qint64 memory_limit_ = qint64(256) << 20;
    int frames_at_once_ = 1;
    bool stop_when_too_slow_ = false;
    // Opened with autoplay and stop_when_too_slow_: judged once its first
    // frames are ready, from when its decoder opened (-1 before).
    bool judging_ = false;
    qint64 judged_from_ms_ = -1;
    // Judged to the end (StopIfTooSlow()): not again while it is open
    // (M31.5, IMP-03); one cut short (paused) goes on when played judged
    // again (code review).
    bool judged_ = false;

    // The animation, and how far it is decoded. session_ changes with every
    // animation, generation_ with every target: results of others are stale.
    VfsPath path_;
    QByteArray file_;  // Open()'s: decoded from, instead of reading path_
    int session_ = 0;
    int generation_ = 0;
    TaskTokenPtr token_;
    int frame_count_ = 0;
    bool open_failed_ = false;  // its file could not be read or opened
    // The frame found damaged (Damaged()), kept with its frames.
    std::optional<LoadError> frame_damage_;
    QString format_;  // its file's, once opened (FormatName())
    int plays_ = 0;
    QSize size_;
    FrameTarget target_;
    bool keep_all_ = true;
    bool active_ = false;  // asked to play or step: frames are decoded
    // In order, used by one task at a time; or each frame on its own
    // (independent_), by as many as decode at once.
    std::shared_ptr<AnimationDecoder> decoder_;
    bool independent_ = false;
    bool opening_ = false;
    bool decoding_ = false;            // in order
    QSet<int> decoding_at_;            // each on its own
    int next_decode_ = 0;              // the frame the decoder gives next
    bool failed_ = false;              // no more frames to come
    QMap<int, PreparedFrame> frames_;  // ready for target_, by index
    QList<int> delays_;                // known delays, by index; -1 unknown
    qint64 bytes_ = 0;
    bool from_cache_ = false;

    // What shows, and when the next comes.
    State state_ = State::Closed;
    int shown_index_ = -1;  // -1: the page's image (the first frame) so far
    // The frame drawn (shown_): shown_index_, unless played again from the
    // end, while the last frame shows until the first is ready.
    int drawn_index_ = 0;
    bool has_shown_ = false;
    PreparedFrame shown_;
    FrameTarget shown_target_;
    bool stalled_ = false;  // frames were late: waits for more than at the start
    int step_to_ = -1;      // stepped to, until it is ready
    bool step_back_ = false;
    bool step_one_way_ = true;  // the steps waiting all went the way of step_back_
    qint64 due_ms_ = -1;
    qint64 waiting_since_ = -1;
    bool waiting_late_ = false;  // the wait is for frames that were late
    bool indicator_ = false;
    QTimer frame_timer_;
    QTimer indicator_timer_;
    QElapsedTimer clock_;
    std::function<qint64()> manual_now_;
    std::function<qint64()> clock_for_testing_;

    double decode_ms_ = 0.0;
    double scale_ms_ = 0.0;
    int waits_ = 0;
    double waited_ms_ = 0.0;
    // For the log once it closes.
    int decoded_count_ = 0;
    double decode_total_ms_ = 0.0;
    double decode_max_ms_ = 0.0;
    double scale_total_ms_ = 0.0;
};

}  // namespace tsuzuku
