#include <QCoreApplication>
#include <QElapsedTimer>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QSignalSpy>
#include <QTest>
#include <QtEndian>

#include <algorithm>
#include <atomic>
#include <limits>
#include <memory>
#include <new>
#include <optional>

#include "../vfs/FakeBackend.h"
#include "TestImages.h"
#include "WholeFrames.h"
#include "image/AnimationDecoder.h"
#include "image/AnimationPlayer.h"
#include "image/ImageLoader.h"
#include "image/PageLoader.h"
#include "utils/TaskScheduler.h"
#include "vfs/Vfs.h"

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 10000;
const QString kFolder = QStringLiteral("D:/manga");
const QSize kCanvas(64, 48);
// One frame of the test animations as decoded: 64 x 48, 4 bytes a pixel.
constexpr qint64 kFrameBytes = 64 * 48 * 4;

VfsPath PathOf(const QString& name)
{
    return VfsPath{JoinPath(kFolder, name), QString()};
}

// Frames drawn as decoded, upright.
// A scaler that runs out of memory (PageLoader::SetScaler()).
QImage OutOfMemory(const QImage&, int, QSize, const QRect&, Interpolation, int)
{
    throw std::bad_alloc();
}

// The third frame of the animations opened runs out of memory, the first
// out_of_memory_left times it is read in order (AnimationDecoder::
// SetReaderWrapper()).
std::atomic<int> out_of_memory_left{0};

class OutOfMemoryAtTheThird : public FrameReader {
public:
    explicit OutOfMemoryAtTheThird(std::unique_ptr<FrameReader> reader) : reader_(std::move(reader))
    {
    }

    int GetFrameCount() const override { return reader_->GetFrameCount(); }
    int GetPlays() const override { return reader_->GetPlays(); }

    std::optional<DecodedFrame> Next(DecodeError* error) override
    {
        if (index_ == 2 && out_of_memory_left.fetch_sub(1) > 0) {
            SetDecodeError(error, LoadError::Reason::OutOfMemory,
                           QStringLiteral("frame 3: out of memory"));
            return std::nullopt;
        }
        std::optional<DecodedFrame> frame = reader_->Next(error);
        if (frame) {
            ++index_;
        }
        return frame;
    }

    bool Rewind(DecodeError* error) override
    {
        index_ = 0;
        return reader_->Rewind(error);
    }

private:
    std::unique_ptr<FrameReader> reader_;
    int index_ = 0;
};

std::unique_ptr<FrameReader> RunOutOfMemoryAtTheThird(std::unique_ptr<FrameReader> reader)
{
    return std::make_unique<OutOfMemoryAtTheThird>(std::move(reader));
}

FrameTarget AsDecoded()
{
    return FrameTarget{};
}

FrameTarget ScaledTo(QSize size, int quarter_turns = 0)
{
    FrameTarget target;
    target.size = size;
    target.quarter_turns = quarter_turns;
    return target;
}

using test::WholeFrames;

// Holds every decoding thread of scheduler until released: the frames wait.
class DecodeGate {
public:
    explicit DecodeGate(TaskScheduler& scheduler)
        : count_(scheduler.GetThreadCount(TaskScheduler::Lane::Decode)),
          state_(std::make_shared<State>())
    {
        for (int i = 0; i < count_; ++i) {
            scheduler.Submit(TaskScheduler::Lane::Decode, TaskScheduler::Priority::Current,
                             [state = state_](const TaskToken&) {
                                 state->started.release();
                                 state->gate.tryAcquire(1, kTimeoutMs);
                             });
        }
        state_->started.tryAcquire(count_, kTimeoutMs);
    }
    ~DecodeGate() { Release(); }
    void Release()
    {
        if (!released_) {
            released_ = true;
            state_->gate.release(count_);
        }
    }

private:
    // Shared with the tasks held: released, they may still be leaving the
    // semaphore when the gate is gone (M12-08: a gate gone at once, its
    // storage used again, made the tests fail now and then).
    struct State {
        QSemaphore started;
        QSemaphore gate;
    };
    const int count_;
    bool released_ = false;
    std::shared_ptr<State> state_;
};

}  // namespace

class TestAnimationPlayer : public QObject {
    Q_OBJECT

private slots:
    void init();
    void cleanup();

    void displayMs_shortDelays_areShownLonger();
    void open_autoplay_buffersThenPlaysTheFirstFrame();
    void advance_eachFrame_isShownForItsTime();
    void advance_beforeTheTimeIsUp_staysOnTheFrame();
    void advance_timerALittleLate_keepsThePaceOfTheFile();
    void advance_withoutLooping_endsOnTheLastFrame();
    void play_afterTheEnd_startsAgainFromTheFirstFrame();
    void setSpeed_twice_showsTheFramesHalfAsLong();
    void pause_thenPlay_showsTheFrameForItsTimeAgain();
    void nextFrame_whilePlaying_pausesOnTheNext();
    void previousFrame_atTheFirst_goesToTheLast();
    void nextFrame_noFrameShownYet_goesToTheSecond();
    void open_withoutAutoplay_readsNothingUntilPlayed();
    void open_withTheFileAsRead_playsWithoutReadingItAgain();
    void open_framesLate_waitsWithTheIndicatorAfterAWhile();
    void advance_frameLate_waitsForAllFramesWhenTheyFit();
    void open_framesFit_keepsThemAll();
    void open_framesDoNotFit_keepsOnlyTheNextOnes();
    void close_framesFit_givesThemBack();
    void close_framesDoNotFit_givesNothing();
    void open_keptFramesForTheTarget_playsWithoutReading();
    void open_keptFramesForAnotherTarget_decodesAgain();
    void getDecodedCount_countsTheFramesDecodedSinceOpened();
    void getWaitedMs_countsTheStallsOnly();
    void setTarget_paused_preparesTheFrameShownAgain();
    void setTarget_pausedWhileDecodingAsItPlays_preparesTheFrameShownAgain();
    void scaling_outOfMemory_stopsWithoutShorteningTheAnimation();
    void decodingInOrder_outOfMemory_stopsWithoutShorteningTheAnimation();
    void play_afterTheEndWhileDecoding_saysTheFrameShown();
    void displayMs_hugeDelayAtLowSpeed_isAsLongAsCanBe();
    void open_keptFramesThatNoLongerFit_keepsOnlyTheNextOnes();
    void setTarget_framesFromThenOn_arePreparedForIt();
    void open_turnedTarget_framesAreTurned();
    void open_truncatedGif_playsTheWholeFrames();
    void open_unreadableFile_staysOnThePage();
    void open_readThrows_staysOnThePage();
    void open_failedThenOpenedOnPlay_canPlay();
    void play_damagedFrame_toldWithTheFramesThatPlay_data();
    void play_damagedFrame_toldWithTheFramesThatPlay();
    void open_cannotBeOpened_toldWhy_data();
    void open_cannotBeOpened_toldWhy();
    void open_framesFromTheCacheOfADamagedOne_toldAgain();
    void open_framesFromTheCacheOfADamagedOne_decodedAgainEndWhereTheyDid();
    void framesAtOnceFor_setting_isAutomaticOrAsSetWithinTheThreads();
    void open_independentFrames_decodesSeveralAtOnce();
    void open_framesDecodedInOrderOnly_decodesOneAtATime();
    void advance_independentFrames_showsThemInOrder();
    void previousFrame_independentFrames_decodesOnlyThatFrame();
    void previousFrame_heldWhileFramesDecode_showsThoseOnTheWay();
    void open_independentFrameCannotBeDecoded_playsTheFramesBeforeIt();
    void nextFrame_afterStepsBackNotReady_showsNoFrameTheOtherWay();
    void framesAtOnceWithin_largeCanvases_areFewer();
    void indicator_timerBeforeTheClockSaysSo_showsItAnyway();
    void open_decodedSlowerThanItPlays_staysOnTheFirstFrameAndSaysSo();
    void open_firstFramesTakeOverASecond_saysSoBeforeTheyAreAllReady();
    void open_decodedFastEnough_playsAsBefore();
    void open_allFramesFitButDecodeSlowly_playsAsBefore();
    void open_tooSlowButAskedToPlay_playsAsBefore();
    void open_decodedALittleSlowerThanItPlays_playsAsBefore();
    void playJudged_decodedSlowerThanItPlays_staysOnTheFirstFrameAndSaysSo();
    void playJudged_againWhileOpen_notJudgedAgain();
    void playJudged_judgingCutShortByAPause_judgedWhenPlayedJudgedAgain();
    void getPlannedBytes_allKeptOrDecodedWhilePlaying_isWhatTheyWillTake();

private:
    // Opens animation.gif, autoplay, decoded while it plays (room for two
    // frames, 100 ms each), its frames taking ms to decode by the clock, with
    // the rule for those too slow on (解碼跟不上時) unless stop is false.
    std::unique_ptr<AnimationPlayer> OpenDecodedTaking(qint64 ms, bool stop = true,
                                                       qint64 memory = 2 * kFrameBytes);
    // A player of the test files with the manual clock now_.
    std::unique_ptr<AnimationPlayer> MakePlayer(bool autoplay = true);
    // Waits until the player plays (enough frames ready).
    bool WaitPlaying(AnimationPlayer& player);
    // Waits until the decoding is idle and its results are in.
    bool WaitIdle();

    std::unique_ptr<FakeBackend> backend_;
    std::unique_ptr<Vfs> vfs_;
    std::unique_ptr<ImageLoader> loader_;
    std::unique_ptr<TaskScheduler> scheduler_;
    qint64 now_ = 0;
};

void TestAnimationPlayer::init()
{
    backend_ = std::make_unique<FakeBackend>();
    vfs_ = std::make_unique<Vfs>(*backend_);
    loader_ = std::make_unique<ImageLoader>(*vfs_);
    scheduler_ = std::make_unique<TaskScheduler>(2);
    now_ = 0;
    const auto add = [this](const QString& name, const QString& test_image) {
        backend_->AddFile(JoinPath(kFolder, name), ReadTestImage(test_image));
    };
    // Five frames of 100, 0, 20, 50 and 1000 ms: 100, 100, 20, 50, 1000 shown.
    add(QStringLiteral("animation.gif"), QStringLiteral("qt/animation.gif"));
    add(QStringLiteral("animation.webp"), QStringLiteral("webp/animation.webp"));
    add(QStringLiteral("truncated.gif"), QStringLiteral("broken/gif-animation-truncated.gif"));
    add(QStringLiteral("corrupt.gif"), QStringLiteral("broken/gif-corrupt.gif"));
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("whole.webp")), WholeFrames(6));
    backend_->AddFile(JoinPath(kFolder, QStringLiteral("whole-broken.webp")), WholeFrames(6, 3));
}

void TestAnimationPlayer::cleanup()
{
    scheduler_.reset();  // the tasks use the loader
    loader_.reset();
    vfs_.reset();
    backend_.reset();
}

std::unique_ptr<AnimationPlayer> TestAnimationPlayer::MakePlayer(bool autoplay)
{
    auto player = std::make_unique<AnimationPlayer>(*loader_, *scheduler_);
    player->SetManualClockForTesting([this] { return now_; });
    player->SetAutoplay(autoplay);
    return player;
}

std::unique_ptr<AnimationPlayer> TestAnimationPlayer::OpenDecodedTaking(qint64 ms, bool stop,
                                                                        qint64 memory)
{
    auto player = MakePlayer();
    player->SetStopWhenTooSlow(stop);
    player->SetMemoryLimit(memory);
    const DecodeGate gate(*scheduler_);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    // Its file read and its decoder open, the frames wait: then the time
    // they take.
    if (!QTest::qWaitFor([&player] { return player->GetDecodingCount() > 0; }, kTimeoutMs)) {
        return nullptr;
    }
    now_ += ms;
    return player;
}

bool TestAnimationPlayer::WaitPlaying(AnimationPlayer& player)
{
    return QTest::qWaitFor(
        [&player] { return player.GetState() == AnimationPlayer::State::Playing; }, kTimeoutMs);
}

bool TestAnimationPlayer::WaitIdle()
{
    // Each frame decoded asks for the next: until none is asked for.
    for (int i = 0; i < 100; ++i) {
        if (!scheduler_->WaitForIdle(kTimeoutMs)) {
            return false;
        }
        QCoreApplication::sendPostedEvents();
        if (scheduler_->WaitForIdle(0)) {
            QCoreApplication::sendPostedEvents();
            return true;
        }
    }
    return false;
}

void TestAnimationPlayer::displayMs_shortDelays_areShownLonger()
{
    // 10 ms or less: 100 ms, as browsers show them; then the speed.
    QCOMPARE(AnimationPlayer::DisplayMs(0, 1.0), 100);
    QCOMPARE(AnimationPlayer::DisplayMs(10, 1.0), 100);
    QCOMPARE(AnimationPlayer::DisplayMs(11, 1.0), 11);
    QCOMPARE(AnimationPlayer::DisplayMs(1000, 1.0), 1000);
    QCOMPARE(AnimationPlayer::DisplayMs(100, 2.0), 50);
    QCOMPARE(AnimationPlayer::DisplayMs(100, 0.25), 400);
    QCOMPARE(AnimationPlayer::DisplayMs(0, 4.0), 25);
    QCOMPARE(AnimationPlayer::DisplayMs(1, 4.0), 25);
}

void TestAnimationPlayer::open_autoplay_buffersThenPlaysTheFirstFrame()
{
    // It waits for frames to show for a second first: here all five
    // (1270 ms); then the first frame shows for its 100 ms.
    const auto player = MakePlayer();
    QSignalSpy frames(player.get(), &AnimationPlayer::FrameChanged);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Buffering);
    QVERIFY(player->GetShownFrame() == nullptr);  // the page's image meanwhile
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetReadyCount(), 5);
    QCOMPARE(player->GetFrameIndex(), 0);
    QVERIFY(player->GetShownFrame() != nullptr);
    QCOMPARE(player->GetShownFrame()->image.size(), kCanvas);
    QCOMPARE(player->GetDueMs(), now_ + 100);
    QCOMPARE(frames.count(), 1);
}

void TestAnimationPlayer::advance_eachFrame_isShownForItsTime()
{
    // 100, 0 (shown 100), 20, 50 and 1000 ms, then the first again (looping).
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    const QList<std::pair<int, int>> expected{{1, 100}, {2, 20}, {3, 50}, {4, 1000}, {0, 100}};
    for (const auto& [index, shown_ms] : expected) {
        now_ = player->GetDueMs();
        player->Advance();
        QCOMPARE(player->GetFrameIndex(), index);
        QCOMPARE(player->GetDueMs(), now_ + shown_ms);
    }
    QCOMPARE(player->GetState(), AnimationPlayer::State::Playing);
}

void TestAnimationPlayer::advance_timerALittleLate_keepsThePaceOfTheFile()
{
    // The timer comes a little late: the next frame is due when the file
    // says from when this one was due, so that the delays do not add up (30
    // frames a second stay 30). Later than a frame: from then, without
    // rushing through frames to catch up.
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    qint64 due = player->GetDueMs();
    now_ = due + 7;
    player->Advance();
    QCOMPARE(player->GetFrameIndex(), 1);
    QCOMPARE(player->GetDueMs(), due + 100);
    due = player->GetDueMs();
    now_ = due + 150;  // later than the 20 ms of the next frame shown
    player->Advance();
    QCOMPARE(player->GetFrameIndex(), 2);
    QCOMPARE(player->GetDueMs(), now_ + 20);
}

void TestAnimationPlayer::advance_beforeTheTimeIsUp_staysOnTheFrame()
{
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    now_ = player->GetDueMs() - 1;
    player->Advance();
    QCOMPARE(player->GetFrameIndex(), 0);
}

void TestAnimationPlayer::advance_withoutLooping_endsOnTheLastFrame()
{
    // Whatever the file says (it loops forever): played once, the last frame
    // stays.
    const auto player = MakePlayer();
    player->SetLoop(false);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    for (int i = 0; i < 4; ++i) {
        now_ = player->GetDueMs();
        player->Advance();
    }
    QCOMPARE(player->GetFrameIndex(), 4);
    now_ = player->GetDueMs();
    player->Advance();
    QCOMPARE(player->GetState(), AnimationPlayer::State::Ended);
    QCOMPARE(player->GetFrameIndex(), 4);
    QCOMPARE(player->GetDueMs(), -1);
    QVERIFY(!player->IsPlaying());
}

void TestAnimationPlayer::play_afterTheEnd_startsAgainFromTheFirstFrame()
{
    const auto player = MakePlayer();
    player->SetLoop(false);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    while (player->GetState() == AnimationPlayer::State::Playing) {
        now_ = player->GetDueMs();
        player->Advance();
    }
    player->Play();
    QCOMPARE(player->GetState(), AnimationPlayer::State::Playing);
    QCOMPARE(player->GetFrameIndex(), 0);
    QCOMPARE(player->GetDueMs(), now_ + 100);
}

void TestAnimationPlayer::setSpeed_twice_showsTheFramesHalfAsLong()
{
    const auto player = MakePlayer();
    player->SetSpeed(2.0);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetDueMs(), now_ + 50);
    // From the next frame on, at another speed.
    player->SetSpeed(0.5);
    now_ = player->GetDueMs();
    player->Advance();
    QCOMPARE(player->GetDueMs(), now_ + 200);
}

void TestAnimationPlayer::pause_thenPlay_showsTheFrameForItsTimeAgain()
{
    // Played on from the frame it stopped at (acceptance item 3).
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    now_ = player->GetDueMs();
    player->Advance();  // the second frame
    now_ += 30;
    player->Pause();
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(player->GetDueMs(), -1);
    now_ += 5000;
    player->Play();
    QCOMPARE(player->GetState(), AnimationPlayer::State::Playing);
    QCOMPARE(player->GetFrameIndex(), 1);
    QCOMPARE(player->GetDueMs(), now_ + 100);
}

void TestAnimationPlayer::nextFrame_whilePlaying_pausesOnTheNext()
{
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    player->NextFrame();
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(player->GetFrameIndex(), 1);
    player->NextFrame();
    player->NextFrame();
    player->NextFrame();
    QCOMPARE(player->GetFrameIndex(), 4);
    player->NextFrame();  // round to the first, whatever the looping
    QCOMPARE(player->GetFrameIndex(), 0);
}

void TestAnimationPlayer::previousFrame_atTheFirst_goesToTheLast()
{
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetFrameIndex(), 0);
    player->PreviousFrame();
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(player->GetFrameIndex(), 4);
    player->PreviousFrame();
    QCOMPARE(player->GetFrameIndex(), 3);
}

void TestAnimationPlayer::nextFrame_noFrameShownYet_goesToTheSecond()
{
    // Not played yet, the page's image shows: the first frame, so the next
    // one is the second.
    const auto player = MakePlayer(false);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(player->GetShownFrame() == nullptr);
    player->NextFrame();
    QVERIFY(WaitIdle());
    QVERIFY(player->GetShownFrame() != nullptr);
    QCOMPARE(player->GetFrameIndex(), 1);
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
}

void TestAnimationPlayer::open_withoutAutoplay_readsNothingUntilPlayed()
{
    // The first frame stays (the page's image), and nothing is read until
    // asked (docs/milestones/M12-animation.md, 記憶體與快取).
    const auto player = MakePlayer(false);
    const QString file = PathOf(QStringLiteral("animation.gif")).host;
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QVERIFY(WaitIdle());
    QCOMPARE(backend_->GetReadCount(file), 0);
    QVERIFY(player->GetShownFrame() == nullptr);
    player->Play();
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(backend_->GetReadCount(file), 1);
    QCOMPARE(player->GetFrameIndex(), 0);
}

void TestAnimationPlayer::open_withTheFileAsRead_playsWithoutReadingItAgain()
{
    // The file as read for the page: decoded from, not read again, which
    // from an archive would decompress it again (docs/milestones/
    // M17-rar-7z.md, M12-R5).
    const auto player = MakePlayer(false);
    const VfsPath path = PathOf(QStringLiteral("animation.gif"));
    player->Open(path, 5, kCanvas, AsDecoded(), std::nullopt,
                 ReadTestImage(QStringLiteral("qt/animation.gif")));
    player->Play();
    QVERIFY(WaitPlaying(*player));
    QTRY_VERIFY_WITH_TIMEOUT(player->GetReadyCount() == 5, kTimeoutMs);
    QCOMPARE(backend_->GetReadCount(path.host), 0);
    QCOMPARE(player->GetFrameIndex(), 0);
}

void TestAnimationPlayer::open_framesLate_waitsWithTheIndicatorAfterAWhile()
{
    // Waiting: the indicator shows after 0.2 s only, so that a short wait
    // does not flash it; it goes once playing.
    const auto player = MakePlayer();
    QSignalSpy indicator(player.get(), &AnimationPlayer::IndicatorChanged);
    {
        const DecodeGate gate(*scheduler_);
        player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
        now_ = 199;
        player->Advance();
        QVERIFY(!player->IsIndicatorShown());
        now_ = 200;
        player->Advance();
        QVERIFY(player->IsIndicatorShown());
        QCOMPARE(player->GetState(), AnimationPlayer::State::Buffering);
    }
    QVERIFY(WaitPlaying(*player));
    QVERIFY(!player->IsIndicatorShown());
    QCOMPARE(indicator.count(), 2);
}

void TestAnimationPlayer::advance_frameLate_waitsForAllFramesWhenTheyFit()
{
    // Its frames prepared again for another size, the next is late: it waits,
    // and plays on once all are ready (they fit), not one at a time.
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    {
        const DecodeGate gate(*scheduler_);
        player->SetTarget(ScaledTo(QSize(32, 24)));
        now_ = player->GetDueMs();
        player->Advance();
        QCOMPARE(player->GetState(), AnimationPlayer::State::Buffering);
        QCOMPARE(player->GetFrameIndex(), 0);
        QCOMPARE(player->GetWaitCount(), 1);
    }
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetReadyCount(), 5);
    QCOMPARE(player->GetFrameIndex(), 1);
    QCOMPARE(player->GetShownFrame()->image.size(), QSize(32, 24));
}

void TestAnimationPlayer::open_framesFit_keepsThemAll()
{
    const auto player = MakePlayer();
    QSignalSpy bytes(player.get(), &AnimationPlayer::BytesChanged);
    player->Open(PathOf(QStringLiteral("animation.webp")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    QVERIFY(WaitIdle());
    QVERIFY(!player->IsStreaming());
    QCOMPARE(player->GetReadyCount(), 5);
    QCOMPARE(player->GetBytes(), 5 * kFrameBytes);
    QVERIFY(bytes.count() > 0);
    // Round again: nothing more is decoded.
    for (int i = 0; i < 6; ++i) {
        now_ = player->GetDueMs();
        player->Advance();
    }
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetReadyCount(), 5);
}

void TestAnimationPlayer::open_framesDoNotFit_keepsOnlyTheNextOnes()
{
    // Room for two frames: the next two only, decoded again each round.
    const auto player = MakePlayer();
    player->SetMemoryLimit(2 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("animation.webp")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    QVERIFY(player->IsStreaming());
    for (int i = 0; i < 12; ++i) {
        QVERIFY(WaitIdle());
        QVERIFY2(player->GetReadyCount() <= 2,
                 qPrintable(QString::number(player->GetReadyCount())));
        QVERIFY(player->GetBytes() <= 2 * kFrameBytes);
        now_ = player->GetDueMs();
        player->Advance();
        QTRY_VERIFY_WITH_TIMEOUT(player->GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    }
    QCOMPARE(player->GetFrameIndex(), 12 % 5);
}

void TestAnimationPlayer::close_framesFit_givesThemBack()
{
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, ScaledTo(QSize(32, 24)));
    QVERIFY(WaitPlaying(*player));
    QVERIFY(WaitIdle());
    const std::optional<KeptFrames> kept = player->Close();
    QVERIFY(kept);
    QVERIFY(kept->complete);
    QCOMPARE(kept->frames.size(), 5);
    QCOMPARE(kept->frame_count, 5);
    QCOMPARE(kept->target, ScaledTo(QSize(32, 24)));
    QCOMPARE(kept->frames.at(2).delay_ms, 20);
    QCOMPARE(kept->GetBytes(), 5 * qint64(32 * 24 * 4));
    QCOMPARE(player->GetState(), AnimationPlayer::State::Closed);
    QCOMPARE(player->GetBytes(), 0);
}

void TestAnimationPlayer::close_framesDoNotFit_givesNothing()
{
    const auto player = MakePlayer();
    player->SetMemoryLimit(2 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    QVERIFY(!player->Close());
}

void TestAnimationPlayer::open_keptFramesForTheTarget_playsWithoutReading()
{
    // Turned back to: its frames from the page cache, nothing decoded.
    std::optional<KeptFrames> kept;
    {
        const auto first = MakePlayer();
        first->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
        QVERIFY(WaitPlaying(*first));
        QVERIFY(WaitIdle());
        kept = first->Close();
    }
    QVERIFY(kept && kept->complete);
    const QString file = PathOf(QStringLiteral("animation.gif")).host;
    const int reads = backend_->GetReadCount(file);
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded(), kept);
    QCOMPARE(player->GetState(), AnimationPlayer::State::Playing);
    QVERIFY(player->IsFromCache());
    QCOMPARE(player->GetBytes(), 5 * kFrameBytes);
    QVERIFY(WaitIdle());
    QCOMPARE(backend_->GetReadCount(file), reads);
}

void TestAnimationPlayer::open_keptFramesForAnotherTarget_decodesAgain()
{
    std::optional<KeptFrames> kept;
    {
        const auto first = MakePlayer();
        first->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
        QVERIFY(WaitPlaying(*first));
        QVERIFY(WaitIdle());
        kept = first->Close();
    }
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, ScaledTo(QSize(32, 24)),
                 kept);
    QVERIFY(!player->IsFromCache());
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetShownFrame()->image.size(), QSize(32, 24));
}

void TestAnimationPlayer::getDecodedCount_countsTheFramesDecodedSinceOpened()
{
    // For the debug overlay: none when they came from the cache.
    std::optional<KeptFrames> kept;
    {
        const auto first = MakePlayer();
        first->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
        QCOMPARE(first->GetDecodedCount(), 0);
        QVERIFY(WaitPlaying(*first));
        QVERIFY(WaitIdle());
        QCOMPARE(first->GetDecodedCount(), 5);
        kept = first->Close();
        QCOMPARE(first->GetDecodedCount(), 0);
    }
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded(), kept);
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetDecodedCount(), 0);
}

void TestAnimationPlayer::getWaitedMs_countsTheStallsOnly()
{
    // For the debug overlay, the waits are those while it plays, frames late,
    // as their count is: not the buffering before it starts.
    const auto player = MakePlayer();
    {
        const DecodeGate gate(*scheduler_);
        player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
        now_ = 300;
        player->Advance();
    }
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetWaitCount(), 0);
    QCOMPARE(player->GetWaitedMs(), 0.0);
    {
        const DecodeGate gate(*scheduler_);
        player->SetTarget(ScaledTo(QSize(32, 24)));
        now_ = player->GetDueMs();
        player->Advance();
        QCOMPARE(player->GetWaitCount(), 1);
        now_ += 250;
        player->Advance();
    }
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetWaitedMs(), 250.0);
}

void TestAnimationPlayer::setTarget_paused_preparesTheFrameShownAgain()
{
    // Zoomed while paused: the frame shown is prepared for the new size and
    // shown in place of the stretched one (code review).
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, ScaledTo(QSize(32, 24)));
    QVERIFY(WaitPlaying(*player));
    now_ = player->GetDueMs();
    player->Advance();
    player->Pause();
    QSignalSpy shown(player.get(), &AnimationPlayer::FrameChanged);
    player->SetTarget(ScaledTo(QSize(16, 12)));
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetFrameIndex(), 1);
    QCOMPARE(player->GetShownTarget(), ScaledTo(QSize(16, 12)));
    QCOMPARE(player->GetShownFrame()->image.size(), QSize(16, 12));
    QVERIFY(!shown.isEmpty());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
}

void TestAnimationPlayer::setTarget_pausedWhileDecodingAsItPlays_preparesTheFrameShownAgain()
{
    // The same when the frames do not all fit: the frame shown is decoded
    // again first, though it is behind the next ones.
    const auto player = MakePlayer();
    player->SetMemoryLimit(2 * kFrameBytes / 4);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, ScaledTo(QSize(32, 24)));
    QVERIFY(player->IsStreaming());
    QVERIFY(WaitPlaying(*player));
    for (int i = 0; i < 2; ++i) {
        QVERIFY(WaitIdle());
        now_ = player->GetDueMs();
        player->Advance();
    }
    QCOMPARE(player->GetFrameIndex(), 2);
    player->Pause();
    QVERIFY(WaitIdle());
    player->SetTarget(ScaledTo(QSize(16, 12)));
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetFrameIndex(), 2);
    QCOMPARE(player->GetShownTarget(), ScaledTo(QSize(16, 12)));
    QCOMPARE(player->GetShownFrame()->image.size(), QSize(16, 12));
}

void TestAnimationPlayer::scaling_outOfMemory_stopsWithoutShorteningTheAnimation()
{
    // A frame that cannot be prepared (memory) is not the end of the
    // animation: it pauses, its frames as they are, and plays again once
    // asked (code review).
    PageLoader::SetScaler(&OutOfMemory);
    auto restore = qScopeGuard([] { PageLoader::SetScaler(nullptr); });
    const auto player = MakePlayer();
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot be prepared")));
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, ScaledTo(QSize(32, 24)));
    QVERIFY(WaitIdle());
    QTRY_COMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(player->GetFrameCount(), 5);
    QVERIFY(player->IsOpen());
    restore.dismiss();
    PageLoader::SetScaler(nullptr);
    player->Play();
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetFrameCount(), 5);
}

void TestAnimationPlayer::decodingInOrder_outOfMemory_stopsWithoutShorteningTheAnimation()
{
    // A frame decoded in order that runs out of memory (M31.5, IMP-01) is not
    // damage, as one that cannot be prepared is not: it pauses, its frames as
    // they are, nothing told, and plays again once asked.
    out_of_memory_left = 1;
    AnimationDecoder::SetReaderWrapper(&RunOutOfMemoryAtTheThird);
    const auto restore = qScopeGuard([] { AnimationDecoder::SetReaderWrapper(nullptr); });
    const auto player = MakePlayer();
    QSignalSpy damaged(player.get(), &AnimationPlayer::Damaged);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot be prepared")));
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitIdle());
    QTRY_COMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(player->GetFrameCount(), 5);
    QVERIFY(damaged.isEmpty());
    player->Play();
    QVERIFY(WaitPlaying(*player));
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetFrameCount(), 5);
    QVERIFY(damaged.isEmpty());
}

void TestAnimationPlayer::play_afterTheEndWhileDecoding_saysTheFrameShown()
{
    // Played again after the end, its first frame not kept: until it is
    // ready, the last frame shows and is the one said (status bar, copying).
    const auto player = MakePlayer();
    player->SetLoop(false);
    player->SetMemoryLimit(2 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(player->IsStreaming());
    QVERIFY(WaitPlaying(*player));
    while (player->GetState() != AnimationPlayer::State::Ended) {
        QVERIFY(WaitIdle());
        now_ = std::max(now_, player->GetDueMs());
        player->Advance();
    }
    QCOMPARE(player->GetFrameIndex(), 4);
    {
        const DecodeGate gate(*scheduler_);
        player->Play();
        QCOMPARE(player->GetState(), AnimationPlayer::State::Buffering);
        QCOMPARE(player->GetFrameIndex(), 4);
    }
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetFrameIndex(), 0);
}

void TestAnimationPlayer::displayMs_hugeDelayAtLowSpeed_isAsLongAsCanBe()
{
    // Not a millisecond after an overflow (code review).
    QCOMPARE(AnimationPlayer::DisplayMs(2'000'000'000, 0.25), std::numeric_limits<int>::max());
    QCOMPARE(AnimationPlayer::DisplayMs(std::numeric_limits<int>::max(), 1.0),
             std::numeric_limits<int>::max());
}

void TestAnimationPlayer::open_keptFramesThatNoLongerFit_keepsOnlyTheNextOnes()
{
    // Kept in the page cache, then less room when turned back to: only the
    // next frames stay, within the room, from the start (code review).
    std::optional<KeptFrames> kept;
    {
        const auto first = MakePlayer();
        first->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
        QVERIFY(WaitPlaying(*first));
        QVERIFY(WaitIdle());
        kept = first->Close();
    }
    QVERIFY(kept && kept->complete);
    const auto player = MakePlayer(false);
    player->SetMemoryLimit(2 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded(), kept);
    QVERIFY(player->IsStreaming());
    QVERIFY(player->GetBytes() <= 2 * kFrameBytes);
}

void TestAnimationPlayer::setTarget_framesFromThenOn_arePreparedForIt()
{
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, ScaledTo(QSize(32, 24)));
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetShownFrame()->image.size(), QSize(32, 24));
    player->SetTarget(ScaledTo(QSize(16, 12)));
    // The frame shown stays, for its target, until the next is ready.
    QCOMPARE(player->GetShownTarget(), ScaledTo(QSize(32, 24)));
    QVERIFY(WaitIdle());
    now_ = player->GetDueMs();
    player->Advance();
    QTRY_VERIFY_WITH_TIMEOUT(player->GetState() == AnimationPlayer::State::Playing, kTimeoutMs);
    QCOMPARE(player->GetShownFrame()->image.size(), QSize(16, 12));
    QCOMPARE(player->GetShownTarget(), ScaledTo(QSize(16, 12)));
}

void TestAnimationPlayer::open_turnedTarget_framesAreTurned()
{
    // A quarter turn: the frames turned, scaled to the size turned.
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, ScaledTo(QSize(24, 32), 1));
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetShownFrame()->image.size(), QSize(24, 32));
}

void TestAnimationPlayer::open_truncatedGif_playsTheWholeFrames()
{
    // The page counted five frames; the decoder has the three before the cut,
    // which play round.
    const auto player = MakePlayer();
    player->Open(PathOf(QStringLiteral("truncated.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(player->GetFrameCount(), 3);
    for (const int index : {1, 2, 0}) {
        now_ = player->GetDueMs();
        player->Advance();
        QCOMPARE(player->GetFrameIndex(), index);
    }
}

void TestAnimationPlayer::open_unreadableFile_staysOnThePage()
{
    // A damaged file: logged, and the page's image (the first frame) stays.
    const auto player = MakePlayer();
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Animation cannot be played")));
    player->Open(PathOf(QStringLiteral("corrupt.gif")), 2, kCanvas, AsDecoded());
    QTRY_VERIFY_WITH_TIMEOUT(player->GetState() == AnimationPlayer::State::Paused, kTimeoutMs);
    QVERIFY(WaitIdle());
    QVERIFY(player->GetShownFrame() == nullptr);
    QVERIFY(!player->IsIndicatorShown());
}

void TestAnimationPlayer::open_readThrows_staysOnThePage()
{
    // Reading it throws (M22-R1: an archive opened again, running out of
    // memory): logged, and the page's image stays, as for a damaged file,
    // nothing waited for (docs/milestones/M24-core-fixes.md).
    backend_->ThrowOnRead(JoinPath(kFolder, QStringLiteral("animation.gif")));
    const auto player = MakePlayer();
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("unknown exception")));
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Animation cannot be played")));
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QTRY_VERIFY_WITH_TIMEOUT(player->GetState() == AnimationPlayer::State::Paused, kTimeoutMs);
    QVERIFY(WaitIdle());
    QVERIFY(player->GetShownFrame() == nullptr);
    QVERIFY(!player->IsIndicatorShown());
}

void TestAnimationPlayer::open_failedThenOpenedOnPlay_canPlay()
{
    // Its file could not be read for a moment (a network drive), then could
    // when played: it can play (code review: CanPlay() stayed false, and in
    // reading order the turns passed it by).
    const QString name = QStringLiteral("later.gif");
    const auto player = MakePlayer();
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Animation cannot be played")));
    player->Open(PathOf(name), 5, kCanvas, AsDecoded());
    QTRY_VERIFY_WITH_TIMEOUT(player->GetState() == AnimationPlayer::State::Paused, kTimeoutMs);
    QVERIFY(WaitIdle());
    QVERIFY(!player->CanPlay());

    backend_->AddFile(JoinPath(kFolder, name), ReadTestImage(QStringLiteral("qt/animation.gif")));
    player->Play();
    QVERIFY(WaitIdle());
    QTRY_VERIFY_WITH_TIMEOUT(player->CanPlay(), kTimeoutMs);
    QVERIFY(player->GetState() != AnimationPlayer::State::Paused);
}

void TestAnimationPlayer::play_damagedFrame_toldWithTheFramesThatPlay_data()
{
    QTest::addColumn<int>("broken");
    QTest::newRow("the second: none plays") << 1;
    QTest::newRow("the fourth: the three before it play") << 3;
}

void TestAnimationPlayer::play_damagedFrame_toldWithTheFramesThatPlay()
{
    // A frame that cannot be decoded (M24-01): told once found, with the
    // frames before it, which are all that play, for the toast and the error
    // list.
    QFETCH(int, broken);
    const QString name = QStringLiteral("damaged.webp");
    backend_->AddFile(JoinPath(kFolder, name), WholeFrames(6, broken));
    const auto player = MakePlayer();
    QSignalSpy damaged(player.get(), &AnimationPlayer::Damaged);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot be decoded")));
    player->Open(PathOf(name), 6, kCanvas, AsDecoded());
    QTRY_COMPARE_WITH_TIMEOUT(damaged.count(), 1, kTimeoutMs);
    QVERIFY(WaitIdle());
    QCOMPARE(damaged.count(), 1);
    QCOMPARE(damaged.at(0).at(1).toInt(), broken);
    const auto error = damaged.at(0).at(0).value<LoadError>();
    QCOMPARE(error.path, PathOf(name));
    QCOMPARE(error.stage, LoadError::Stage::Decode);
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
    QCOMPARE(error.detected_format, QStringLiteral("WebP"));
    QVERIFY2(error.message.startsWith(QStringLiteral("frame %1 ").arg(broken + 1)),
             qPrintable(error.message));
    QCOMPARE(player->CanPlay(), broken >= 2);
}

void TestAnimationPlayer::open_cannotBeOpened_toldWhy_data()
{
    QTest::addColumn<QString>("name");
    QTest::addColumn<int>("stage");
    QTest::newRow("damaged") << QStringLiteral("corrupt.gif") << int(LoadError::Stage::Decode);
    QTest::newRow("not there") << QStringLiteral("missing.gif") << int(LoadError::Stage::Read);
}

void TestAnimationPlayer::open_cannotBeOpened_toldWhy()
{
    // Not opened (M24-01): told with why, none of it playing (-1).
    QFETCH(QString, name);
    QFETCH(int, stage);
    const auto player = MakePlayer();
    QSignalSpy damaged(player.get(), &AnimationPlayer::Damaged);
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Animation cannot be played")));
    player->Open(PathOf(name), 2, kCanvas, AsDecoded());
    QTRY_COMPARE_WITH_TIMEOUT(damaged.count(), 1, kTimeoutMs);
    QCOMPARE(damaged.at(0).at(1).toInt(), -1);
    const auto error = damaged.at(0).at(0).value<LoadError>();
    QCOMPARE(error.path, PathOf(name));
    QCOMPARE(int(error.stage), stage);
    QVERIFY(!player->CanPlay());
}

void TestAnimationPlayer::open_framesFromTheCacheOfADamagedOne_toldAgain()
{
    // Shown again with its frames from the cache (M24-01: each time it is
    // found): told again at once, without decoding them again.
    const QString name = QStringLiteral("damaged.webp");
    backend_->AddFile(JoinPath(kFolder, name), WholeFrames(6, 3));
    const auto player = MakePlayer();
    QSignalSpy damaged(player.get(), &AnimationPlayer::Damaged);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot be decoded")));
    player->Open(PathOf(name), 6, kCanvas, AsDecoded());
    QTRY_COMPARE_WITH_TIMEOUT(damaged.count(), 1, kTimeoutMs);
    QVERIFY(WaitIdle());
    std::optional<KeptFrames> kept = player->Close();
    QVERIFY(kept.has_value());

    player->Open(PathOf(name), 6, kCanvas, AsDecoded(), std::move(kept));
    QCOMPARE(damaged.count(), 2);
    QCOMPARE(damaged.at(1).at(1).toInt(), 3);
    QCOMPARE(damaged.at(1).at(0).value<LoadError>().path, PathOf(name));
    QVERIFY(WaitIdle());
    QCOMPARE(damaged.count(), 2);
}

void TestAnimationPlayer::open_framesFromTheCacheOfADamagedOne_decodedAgainEndWhereTheyDid()
{
    // Its frames from the cache, then decoded again (another size): they
    // end before the damaged one still, and it is not told again while shown
    // (M31.5, IMP-04: its file's count again, and told twice).
    const QString name = QStringLiteral("damaged.webp");
    backend_->AddFile(JoinPath(kFolder, name), WholeFrames(6, 3));
    const auto player = MakePlayer();
    QSignalSpy damaged(player.get(), &AnimationPlayer::Damaged);
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("cannot be decoded")));
    player->Open(PathOf(name), 6, kCanvas, AsDecoded());
    QTRY_COMPARE_WITH_TIMEOUT(damaged.count(), 1, kTimeoutMs);
    QVERIFY(WaitIdle());
    std::optional<KeptFrames> kept = player->Close();
    QVERIFY(kept.has_value());

    player->Open(PathOf(name), 6, kCanvas, AsDecoded(), std::move(kept));
    QCOMPARE(damaged.count(), 2);  // shown again: told again (M24-01)
    player->SetTarget(ScaledTo(QSize(32, 24)));
    QVERIFY(WaitPlaying(*player));
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetFrameCount(), 3);
    QCOMPARE(damaged.count(), 2);
}

void TestAnimationPlayer::framesAtOnceFor_setting_isAutomaticOrAsSetWithinTheThreads()
{
    // animation_frames_at_once (docs/milestones/M12-animation.md, 同時解碼):
    // automatic (0) is a third of the processors, 1 to 4; never more than the
    // decoding threads.
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(0, 12, 12), 4);
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(0, 32, 32), 4);
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(0, 8, 8), 2);
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(0, 4, 4), 1);
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(0, 1, 1), 1);
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(0, 12, 2), 2);
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(1, 12, 12), 1);
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(6, 12, 12), 6);
    QCOMPARE(AnimationPlayer::FramesAtOnceFor(8, 12, 3), 3);
}

void TestAnimationPlayer::open_independentFrames_decodesSeveralAtOnce()
{
    // Frames each decoded on their own: as many at once as it may, in the
    // order they show. The decoding threads held, they wait in line.
    const auto player = MakePlayer();
    player->SetFramesAtOnce(3);
    {
        const DecodeGate gate(*scheduler_);
        player->Open(PathOf(QStringLiteral("whole.webp")), 6, kCanvas, AsDecoded());
        QTRY_COMPARE_WITH_TIMEOUT(player->GetDecodingCount(), 3, kTimeoutMs);
        QVERIFY(player->IsDecodingAtOnce());
        QTest::qWait(20);
        QCOMPARE(player->GetDecodingCount(), 3);  // no more meanwhile
    }
    QVERIFY(WaitPlaying(*player));
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetReadyCount(), 6);  // all kept
    QCOMPARE(player->GetDecodingCount(), 0);
}

void TestAnimationPlayer::open_framesDecodedInOrderOnly_decodesOneAtATime()
{
    // Frames drawn over the one before: one at a time, in order, as before.
    const auto player = MakePlayer();
    player->SetFramesAtOnce(3);
    {
        const DecodeGate gate(*scheduler_);
        player->Open(PathOf(QStringLiteral("animation.webp")), 5, kCanvas, AsDecoded());
        QTRY_COMPARE_WITH_TIMEOUT(player->GetDecodingCount(), 1, kTimeoutMs);
        QTest::qWait(20);
        QCOMPARE(player->GetDecodingCount(), 1);
        QVERIFY(!player->IsDecodingAtOnce());
    }
    QVERIFY(WaitPlaying(*player));
}

void TestAnimationPlayer::advance_independentFrames_showsThemInOrder()
{
    // However the frames decoded at once come back, they show in order.
    const auto player = MakePlayer();
    player->SetFramesAtOnce(3);
    player->Open(PathOf(QStringLiteral("whole.webp")), 6, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    QVERIFY(WaitIdle());
    const QImage first = player->GetShownFrame()->image;  // the pattern; then turned round
    for (const int index : {1, 2, 3, 4, 5, 0, 1}) {
        now_ = player->GetDueMs();
        player->Advance();
        QCOMPARE(player->GetFrameIndex(), index);
        QCOMPARE(player->GetShownFrame()->image == first, index % 2 == 0);
        QCOMPARE(player->GetDueMs(), now_ + 500);
    }
}

void TestAnimationPlayer::previousFrame_independentFrames_decodesOnlyThatFrame()
{
    // Room for two frames: back one, that frame is decoded, not those from
    // the first (M12-03), and the one after it, to play on from there.
    const auto player = MakePlayer(false);
    player->SetFramesAtOnce(3);
    player->SetMemoryLimit(2 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("whole.webp")), 6, kCanvas, AsDecoded());
    for (int i = 0; i < 3; ++i) {
        player->NextFrame();
        QVERIFY(WaitIdle());
    }
    QCOMPARE(player->GetFrameIndex(), 3);
    QVERIFY(player->IsStreaming());
    const int decoded = player->GetDecodedCount();
    player->PreviousFrame();
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetFrameIndex(), 2);
    QCOMPARE(player->GetDecodedCount() - decoded, 2);
}

void TestAnimationPlayer::previousFrame_heldWhileFramesDecode_showsThoseOnTheWay()
{
    // The key held down steps back faster than the frames decode: those on
    // the way show as they come, each further back, and the last asked for
    // at the end (M12-03); none the other way.
    const auto player = MakePlayer(false);
    player->SetFramesAtOnce(3);
    player->SetMemoryLimit(2 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("whole.webp")), 6, kCanvas, AsDecoded());
    for (int i = 0; i < 4; ++i) {
        player->NextFrame();
        QVERIFY(WaitIdle());
    }
    QCOMPARE(player->GetFrameIndex(), 4);
    QList<int> shown;
    connect(player.get(), &AnimationPlayer::FrameChanged, player.get(),
            [&shown, &player] { shown.append(player->GetFrameIndex()); });
    {
        const DecodeGate gate(*scheduler_);
        player->PreviousFrame();
        player->PreviousFrame();
        player->PreviousFrame();
        QCOMPARE(player->GetDecodingCount(), 3);  // 3, 2 and 1 wait in line
        QCOMPARE(player->GetFrameIndex(), 4);
    }
    QVERIFY(WaitIdle());
    QVERIFY2(shown.size() >= 2, qPrintable(QString::number(shown.size())));
    QCOMPARE(shown.last(), 1);
    QVERIFY(shown.first() < 4);
    for (qsizetype i = 1; i < shown.size(); ++i) {
        QVERIFY(shown.at(i) < shown.at(i - 1));
    }
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QVERIFY(!player->IsIndicatorShown());
}

void TestAnimationPlayer::open_independentFrameCannotBeDecoded_playsTheFramesBeforeIt()
{
    // Frame 4 of 6 is damaged: the three before it play round, as when
    // decoding in order fails, even when frames after it came first.
    const auto player = MakePlayer();
    player->SetFramesAtOnce(3);
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Animation frame 4 cannot be decoded")));
    player->Open(PathOf(QStringLiteral("whole-broken.webp")), 6, kCanvas, AsDecoded());
    QVERIFY(WaitPlaying(*player));
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetFrameCount(), 3);
    QCOMPARE(player->GetReadyCount(), 3);
    for (const int index : {1, 2, 0}) {
        now_ = player->GetDueMs();
        player->Advance();
        QCOMPARE(player->GetFrameIndex(), index);
    }
}

void TestAnimationPlayer::nextFrame_afterStepsBackNotReady_showsNoFrameTheOtherWay()
{
    // Code review: back twice, then on once, while frames decode for a new
    // size: the frame stepped to is behind the one shown, the frames being
    // decoded ahead of it are not on the way there; it waits for that one.
    const auto player = MakePlayer(false);
    player->SetFramesAtOnce(3);
    player->Open(PathOf(QStringLiteral("whole.webp")), 6, kCanvas, AsDecoded());
    for (int i = 0; i < 4; ++i) {
        player->NextFrame();
        QVERIFY(WaitIdle());
    }
    QCOMPARE(player->GetFrameIndex(), 4);
    QCOMPARE(player->GetReadyCount(), 6);  // all kept
    QList<int> shown;
    connect(player.get(), &AnimationPlayer::FrameChanged, player.get(),
            [&shown, &player] { shown.append(player->GetFrameIndex()); });
    {
        const DecodeGate gate(*scheduler_);
        player->SetTarget(ScaledTo(QSize(32, 24)));  // all to prepare again: 4, 5 and 0 first
        player->PreviousFrame();
        player->PreviousFrame();
        player->NextFrame();
    }
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetFrameIndex(), 3);
    for (const int index : std::as_const(shown)) {
        QVERIFY2(index == 4 || index == 3, qPrintable(QString::number(index)));
    }
}

void TestAnimationPlayer::framesAtOnceWithin_largeCanvases_areFewer()
{
    // Code review: each frame decoded at once has its whole canvas while it
    // decodes, which the page cache does not count: together at most
    // 256 MB, and at least one frame.
    QCOMPARE(AnimationPlayer::FramesAtOnceWithin(4, QSize(1552, 1040)), 4);
    QCOMPARE(AnimationPlayer::FramesAtOnceWithin(8, QSize(4000, 4000)), 4);
    QCOMPARE(AnimationPlayer::FramesAtOnceWithin(8, QSize(10000, 10000)), 1);
    QCOMPARE(AnimationPlayer::FramesAtOnceWithin(1, QSize(64, 48)), 1);
}

void TestAnimationPlayer::indicator_timerBeforeTheClockSaysSo_showsItAnyway()
{
    // M12-09: Windows' coarse timers come up to about 15 ms before the
    // steady clock has the time pass; the indicator showed only when the
    // clock agreed, and that wait never again. Here a clock at half speed:
    // its timer comes when the clock says 100 ms.
    QElapsedTimer real;
    real.start();
    const auto player = std::make_unique<AnimationPlayer>(*loader_, *scheduler_);
    player->SetClockForTesting([&real] { return 1000 + real.elapsed() / 2; });
    const DecodeGate gate(*scheduler_);  // the frames wait
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Buffering);
    QTRY_VERIFY_WITH_TIMEOUT(player->IsIndicatorShown(), 3000);
    QVERIFY(real.elapsed() >= AnimationPlayer::kIndicatorDelayMs - 20);
}

void TestAnimationPlayer::open_decodedSlowerThanItPlays_staysOnTheFirstFrameAndSaysSo()
{
    // M12-08 (docs/milestones/M12-animation.md, 解碼跟不上時): the two frames
    // buffered play 200 ms and took 500 ms to decode: it does not play by
    // itself, the page's image (the first frame) stays; and says how fast.
    // Asked to play, it does, waiting as frames are late.
    const auto player = OpenDecodedTaking(500);
    QVERIFY(player);
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(said.count(), 1);
    QCOMPARE(said.at(0).at(0).toDouble(), 10.0);  // 2 frames in 200 ms
    QCOMPARE(said.at(0).at(1).toDouble(), 4.0);   // 2 frames in 500 ms
    QVERIFY(player->GetShownFrame() == nullptr);
    QVERIFY(!player->IsIndicatorShown());
    player->Play();
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(said.count(), 1);
}

void TestAnimationPlayer::open_firstFramesTakeOverASecond_saysSoBeforeTheyAreAllReady()
{
    // Over a second for less than the second of frames buffered first: too
    // slow, as soon as a frame says so.
    const auto player = OpenDecodedTaking(1500);
    QVERIFY(player);
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(said.count(), 1);
    QCOMPARE(said.at(0).at(0).toDouble(), 10.0);             // 1 frame in 100 ms
    QCOMPARE(said.at(0).at(1).toDouble(), 1000.0 / 1500.0);  // 1 frame in 1.5 s
}

void TestAnimationPlayer::open_decodedFastEnough_playsAsBefore()
{
    const auto player = OpenDecodedTaking(150);
    QVERIFY(player);
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(said.count(), 0);
}

void TestAnimationPlayer::open_allFramesFitButDecodeSlowly_playsAsBefore()
{
    // All kept: from the second round on it only draws, so it is not judged
    // (the owner: only those decoded again and again).
    const auto player = OpenDecodedTaking(1500, true, 64 * kFrameBytes);
    QVERIFY(player);
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    QVERIFY(WaitPlaying(*player));
    QVERIFY(!player->IsStreaming());
    QCOMPARE(said.count(), 0);
}

void TestAnimationPlayer::open_tooSlowButAskedToPlay_playsAsBefore()
{
    // animation_too_slow "play": it plays as before M12-08.
    const auto player = OpenDecodedTaking(500, false);
    QVERIFY(player);
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(said.count(), 0);
}

void TestAnimationPlayer::open_decodedALittleSlowerThanItPlays_playsAsBefore()
{
    // At least four fifths of their pace (200 ms of frames in 240 ms) is not
    // too slow: as it starts, the pages around are often being read and
    // decoded too, and it measures slower than it plays (measured: an
    // animation that decodes 72 frames a second measured 56.5).
    const auto player = OpenDecodedTaking(240);
    QVERIFY(player);
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(said.count(), 0);
}

void TestAnimationPlayer::playJudged_decodedSlowerThanItPlays_staysOnTheFirstFrameAndSaysSo()
{
    // The double page's second animation, at its first turn (M13): judged
    // as one opened with autoplay is, though opened without.
    const auto player = MakePlayer(false);
    player->SetStopWhenTooSlow(true);
    player->SetMemoryLimit(2 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    {
        const DecodeGate gate(*scheduler_);
        player->PlayJudged();
        QVERIFY(QTest::qWaitFor([&player] { return player->GetDecodingCount() > 0; }, kTimeoutMs));
        now_ += 500;
    }
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(said.count(), 1);
    QCOMPARE(said.at(0).at(1).toDouble(), 4.0);  // 2 frames in 500 ms
}

void TestAnimationPlayer::playJudged_againWhileOpen_notJudgedAgain()
{
    // Judged once, as its page is shown (docs/milestones/M12-animation.md,
    // 解碼跟不上時): played judged again while it stays open (the double
    // page's other one cannot play, M24-02), it plays, not timed from its
    // first start (M31.5, IMP-03).
    const auto player = MakePlayer(false);
    player->SetStopWhenTooSlow(true);
    player->SetLoop(false);
    player->SetMemoryLimit(2 * kFrameBytes);  // decoded while playing
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QVERIFY(player->IsStreaming());
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    player->PlayJudged();
    QVERIFY(WaitPlaying(*player));
    while (player->GetState() != AnimationPlayer::State::Ended) {
        QVERIFY(WaitIdle());
        now_ = std::max(now_, player->GetDueMs());
        player->Advance();
    }
    now_ += 5000;  // the other played meanwhile
    player->PlayJudged();
    QVERIFY(WaitPlaying(*player));
    QCOMPARE(said.count(), 0);
}

void TestAnimationPlayer::playJudged_judgingCutShortByAPause_judgedWhenPlayedJudgedAgain()
{
    // Paused before it was judged (out of sight, P): not judged yet; played
    // judged again, it is, timed from then (code review, M31.5: never judged
    // after IMP-03's change).
    const auto player = MakePlayer(false);
    player->SetStopWhenTooSlow(true);
    player->SetMemoryLimit(2 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QSignalSpy said(player.get(), &AnimationPlayer::TooSlowToPlay);
    {
        const DecodeGate gate(*scheduler_);
        player->PlayJudged();
        QVERIFY(QTest::qWaitFor([&player] { return player->GetDecodingCount() > 0; }, kTimeoutMs));
        player->Pause();
    }
    QVERIFY(WaitIdle());
    QCOMPARE(said.count(), 0);
    now_ += 5000;
    {
        const DecodeGate gate(*scheduler_);
        // Its frames made again, as large (turned upside down), waiting:
        // still decoded while playing.
        player->SetTarget(ScaledTo(kCanvas, 2));
        player->PlayJudged();
        QVERIFY(QTest::qWaitFor([&player] { return player->GetDecodingCount() > 0; }, kTimeoutMs));
        now_ += 500;
    }
    QVERIFY(WaitIdle());
    QCOMPARE(player->GetState(), AnimationPlayer::State::Paused);
    QCOMPARE(said.count(), 1);
    QCOMPARE(said.at(0).at(1).toDouble(), 4.0);  // 2 frames in 500 ms: from the second start
}

void TestAnimationPlayer::getPlannedBytes_allKeptOrDecodedWhilePlaying_isWhatTheyWillTake()
{
    const auto player = MakePlayer(false);
    player->SetMemoryLimit(64 * kFrameBytes);
    player->Open(PathOf(QStringLiteral("animation.gif")), 5, kCanvas, AsDecoded());
    QCOMPARE(player->GetPlannedBytes(), 5 * kFrameBytes);  // all kept
    player->SetMemoryLimit(3 * kFrameBytes);
    QVERIFY(player->IsStreaming());
    QCOMPARE(player->GetPlannedBytes(), 3 * kFrameBytes);  // as many as fit ahead
    player->Close();
    QCOMPARE(player->GetPlannedBytes(), qint64(0));
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAnimationPlayer)
#include "test_AnimationPlayer.moc"
