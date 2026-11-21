#pragma once

#include <QElapsedTimer>
#include <QImage>
#include <QList>
#include <QMap>
#include <QObject>
#include <QSize>
#include <QTimer>

#include <algorithm>
#include <functional>
#include <memory>
#include <optional>

#include "core/Interpolation.h"
#include "utils/TaskScheduler.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

class AnimationDecoder;
class ImageLoader;

// How the frames of an animation are drawn (docs/milestones/M12-animation.md,
// 播放): scaled beforehand to size (the page as shown, turned) with
// interpolation (resolved for the direction), turned by quarter_turns
// quarters clockwise, for a screen of device_pixel_ratio, and drawn 1:1; or,
// with size empty, as decoded (upright), turned and scaled as they are
// painted.
struct FrameTarget {
    QSize size;
    int quarter_turns = 0;
    Interpolation interpolation = Interpolation::Bilinear;
    qreal device_pixel_ratio = 1.0;

    friend bool operator==(const FrameTarget&, const FrameTarget&) = default;
};

// A frame ready to draw for its target, and how long it is shown as the file
// says.
struct PreparedFrame {
    QImage image;
    int delay_ms = 0;
};

// The frames of an animation kept while its page is not shown (docs/
// milestones/M12-animation.md, 記憶體與快取): those prepared for target, from
// the first; all of them when complete.
struct KeptFrames {
    FrameTarget target;
    QList<PreparedFrame> frames;
    int frame_count = 0;  // of the animation
    int plays = 0;        // as the file says
    bool complete = false;

    qint64 GetBytes() const;
};

// Plays the animation of the page shown (docs/milestones/M12-animation.md):
// reads its file, decodes and prepares its frames for their target in the
// background, one at a time and in order, and shows each for its time, as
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
    AnimationPlayer(ImageLoader& loader, TaskScheduler& scheduler, QObject* parent = nullptr);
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

    // Starts the animation of the page at path: frame_count frames (its
    // decoder may find fewer) on a canvas of size (upright), for target.
    // kept: its frames kept from before, used when they are for target.
    // Shows the first frame; plays at once with autoplay (buffering first),
    // else decodes nothing until asked to play or step.
    void Open(const VfsPath& path, int frame_count, QSize size, const FrameTarget& target,
              std::optional<KeptFrames> kept = std::nullopt);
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
    int GetFrameIndex() const { return std::max(shown_index_, 0); }
    // The frames as far as known: fewer when the decoder finds fewer, or
    // fails on one.
    int GetFrameCount() const { return frame_count_; }
    int GetPlays() const { return plays_; }
    // The frame shown and its target: none before the first is ready (the
    // page's image is drawn).
    const PreparedFrame* GetShownFrame() const { return has_shown_ ? &shown_ : nullptr; }
    FrameTarget GetShownTarget() const { return shown_target_; }

    // What the frames take, and how: for the page cache and the debug
    // overlay.
    qint64 GetBytes() const { return bytes_; }
    bool IsStreaming() const { return !keep_all_; }
    int GetReadyCount() const { return static_cast<int>(frames_.size()); }
    bool IsFromCache() const { return from_cache_; }
    double GetDecodeMs() const { return decode_ms_; }  // the last frame's
    double GetScaleMs() const { return scale_ms_; }
    int GetWaitCount() const { return waits_; }  // times frames were late
    double GetWaitedMs() const { return waited_ms_; }

    // For tests: the time from now(), in milliseconds, in place of the
    // steady clock; frames then advance by Advance() only, and the indicator
    // as Advance() finds it.
    void SetManualClockForTesting(std::function<qint64()> now);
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

private:
    struct Receiver;
    // The result of a task: the frame at index (its image null when it was
    // only decoded past), or why it failed, or the end.
    struct Decoded {
        int index = 0;
        std::optional<PreparedFrame> frame;
        QString error;  // empty with nothing: the decoder found no more frames
        double decode_ms = 0.0;
        double scale_ms = 0.0;
    };

    qint64 Now() const;
    // Reads the file and opens its decoder, unless done or under way.
    void Start();
    void OnOpened(int session, std::shared_ptr<AnimationDecoder> decoder, const QString& error);
    // Asks for the next frame to decode, if one is wanted and none is under way.
    void DecodeMore();
    void OnDecoded(int session, int generation, const Decoded& decoded);
    // Whether frames are wanted: all when they fit, else the next few after
    // the one shown.
    bool IsWanted(int index) const;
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
    // Shows frame index, paused, once it is ready.
    void Step(int index);
    void Show(int index);
    void ScheduleNext();
    void SetState(State state);
    void StartWaiting();
    void StopWaiting();
    void UpdateIndicator();
    void UpdateBytes();
    void Reset();
    // Queues call to the player on its thread, unless it is gone by then.
    static void Post(const std::shared_ptr<Receiver>& receiver,
                     std::function<void(AnimationPlayer*)> call) noexcept;

    ImageLoader& loader_;
    TaskScheduler& scheduler_;
    std::shared_ptr<Receiver> receiver_;

    bool autoplay_ = true;
    bool loop_ = true;
    double speed_ = 1.0;
    qint64 memory_limit_ = qint64(256) << 20;

    // The animation, and how far it is decoded. session_ changes with every
    // animation, generation_ with every target: results of others are stale.
    VfsPath path_;
    int session_ = 0;
    int generation_ = 0;
    TaskTokenPtr token_;
    int frame_count_ = 0;
    int plays_ = 0;
    QSize size_;
    FrameTarget target_;
    bool keep_all_ = true;
    bool active_ = false;                        // asked to play or step: frames are decoded
    std::shared_ptr<AnimationDecoder> decoder_;  // used by one task at a time
    bool opening_ = false;
    bool decoding_ = false;
    int next_decode_ = 0;              // the frame the decoder gives next
    bool failed_ = false;              // no more frames to come
    QMap<int, PreparedFrame> frames_;  // ready for target_, by index
    QList<int> delays_;                // known delays, by index; -1 unknown
    qint64 bytes_ = 0;
    bool from_cache_ = false;

    // What shows, and when the next comes.
    State state_ = State::Closed;
    int shown_index_ = -1;  // -1: the page's image (the first frame) so far
    bool has_shown_ = false;
    PreparedFrame shown_;
    FrameTarget shown_target_;
    bool stalled_ = false;  // frames were late: waits for more than at the start
    int step_to_ = -1;      // stepped to, until it is ready
    qint64 due_ms_ = -1;
    qint64 waiting_since_ = -1;
    bool indicator_ = false;
    QTimer frame_timer_;
    QTimer indicator_timer_;
    QElapsedTimer clock_;
    std::function<qint64()> manual_now_;

    double decode_ms_ = 0.0;
    double scale_ms_ = 0.0;
    int waits_ = 0;
    double waited_ms_ = 0.0;
};

}  // namespace tsuzuku
