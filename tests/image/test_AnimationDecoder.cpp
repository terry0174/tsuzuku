#include <QTest>

#include <algorithm>
#include <atomic>
#include <memory>
#include <optional>
#include <thread>
#include <vector>

#include "DecoderTestSupport.h"
#include "image/AnimationDecoder.h"

namespace tsuzuku {

namespace {

constexpr qint64 kMaxPixels = 100'000'000;

std::unique_ptr<AnimationDecoder> Open(const QString& relative, DecodeError* error,
                                       qint64 max_pixels = kMaxPixels)
{
    return AnimationDecoder::Open(ReadTestImage(relative), max_pixels, 1, error);
}

// An animated WebP (the extended format: RIFF, then VP8X) with profile: the
// ICCP chunk right after VP8X, and VP8X's flag for it (libwebp's container
// specification).
QByteArray WithIccProfile(QByteArray webp, const QByteArray& profile)
{
    const auto put32 = [](QByteArray& bytes, qsizetype at, quint32 value) {
        for (int i = 0; i < 4; ++i) {
            bytes[at + i] = static_cast<char>((value >> (8 * i)) & 0xFF);
        }
    };
    if (webp.mid(12, 4) != "VP8X") {
        return QByteArray();
    }
    webp[20] = static_cast<char>(static_cast<quint8>(webp[20]) | 0x20);  // has a profile
    QByteArray chunk("ICCP\0\0\0\0", 8);
    put32(chunk, 4, static_cast<quint32>(profile.size()));
    chunk += profile;
    if (profile.size() % 2 != 0) {
        chunk += '\0';  // chunks are padded to even sizes
    }
    webp.insert(30, chunk);  // after VP8X: 12 bytes, its header (8), its 10 bytes
    put32(webp, 4, static_cast<quint32>(webp.size() - 8));
    return webp;
}

// A frame of animation as a test image: compared with its reference as the
// animation is, without the animation's warning (that of loading it).
TestImage FrameTest(const TestAnimation& animation, const TestFrame& frame)
{
    TestImage test = animation.image;
    test.reference = frame.reference;
    test.warning.clear();
    return test;
}

// Whether the next frame of decoder matches frame of animation; why says how
// not.
bool NextMatches(AnimationDecoder& decoder, const TestAnimation& animation, qsizetype index,
                 QString* why)
{
    DecodeError error;
    const std::optional<AnimationFrame> frame = decoder.Next(&error);
    const QString which = QStringLiteral("frame %1: ").arg(index + 1);
    if (!frame) {
        *why = which + error.message;
        return false;
    }
    QString message;
    if (!ResultMatches(FrameTest(animation, animation.frames.at(index)), frame->image, {},
                       &message)) {
        *why = which + message;
        return false;
    }
    if (frame->delay_ms != animation.frames.at(index).delay_ms) {
        *why = which + QStringLiteral("a delay of %1 ms, expected %2")
                           .arg(frame->delay_ms)
                           .arg(animation.frames.at(index).delay_ms);
        return false;
    }
    return true;
}

// The animation of the set in file; without frames when there is none.
TestAnimation FindAnimation(const QString& file)
{
    const QList<TestAnimation> animations = LoadTestAnimations();
    const auto found = std::find_if(
        animations.begin(), animations.end(),
        [&file](const TestAnimation& animation) { return animation.image.file == file; });
    return found != animations.end() ? *found : TestAnimation{};
}

}  // namespace

class TestAnimationDecoder : public QObject {
    Q_OBJECT

private slots:
    void next_testAnimations_matchTheManifest_data();
    void next_testAnimations_matchTheManifest();
    void open_stillFormat_isNotAnAnimation();
    void open_moreThanThePixelLimit_isRefused_data();
    void open_moreThanThePixelLimit_isRefused();
    void open_corruptData_fails_data();
    void open_corruptData_fails();
    void next_fileCutShort_failsWithTheFramesBeforeIt();
    void hasIndependentFrames_eachKind_onlyWebpOfWholeFrames_data();
    void hasIndependentFrames_eachKind_onlyWebpOfWholeFrames();
    void decodeAt_independentFrames_matchTheFramesInOrder();
    void decodeAt_fromSeveralThreadsAtOnce_givesTheSameFrames();
    void decodeAt_framesDecodedInOrderOnly_fails();
    void decodeAt_outOfRange_fails();
    void next_iccProfile_resolvedOnceForAllFrames();
};

void TestAnimationDecoder::next_testAnimations_matchTheManifest_data()
{
    QTest::addColumn<TestAnimation>("animation");
    const QList<TestAnimation> animations = LoadTestAnimations();
    QVERIFY(animations.size() >= 10);
    for (const TestAnimation& animation : animations) {
        QTest::newRow(qPrintable(animation.image.file)) << animation;
    }
}

void TestAnimationDecoder::next_testAnimations_matchTheManifest()
{
    // Every frame as the library composes it, converted and turned upright as
    // the first frame is, with its delay as the file says; then the end. The
    // count, and the plays as the file says. Rewound, the frames come again
    // (docs/milestones/M12-animation.md, 解碼影格).
    QFETCH(TestAnimation, animation);
    DecodeError error;
    const std::unique_ptr<AnimationDecoder> decoder = Open(animation.image.file, &error);
    QVERIFY2(decoder, qPrintable(error.message));
    QCOMPARE(decoder->GetFrameCount(), animation.frames.size());
    QCOMPARE(decoder->GetPlays(), animation.plays);
    QString why;
    for (qsizetype i = 0; i < animation.frames.size(); ++i) {
        QVERIFY2(NextMatches(*decoder, animation, i, &why), qPrintable(why));
    }
    DecodeError end;
    QVERIFY(!decoder->Next(&end));
    QVERIFY2(end.message.isEmpty(), qPrintable(end.message));
    QVERIFY2(decoder->Rewind(&error), qPrintable(error.message));
    for (qsizetype i = 0; i < std::min<qsizetype>(2, animation.frames.size()); ++i) {
        QVERIFY2(NextMatches(*decoder, animation, i, &why), qPrintable(why));
    }
}

void TestAnimationDecoder::open_stillFormat_isNotAnAnimation()
{
    DecodeError error;
    QVERIFY(!Open(QStringLiteral("jpeg/baseline.jpg"), &error));
    QCOMPARE(error.reason, LoadError::Reason::UnsupportedFormat);
    QVERIFY(!error.message.isEmpty());
}

void TestAnimationDecoder::open_moreThanThePixelLimit_isRefused_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("GIF") << QStringLiteral("qt/animation.gif");
    QTest::newRow("WebP") << QStringLiteral("webp/animation.webp");
    QTest::newRow("AVIF") << QStringLiteral("avif/sequence.avif");
    QTest::newRow("JPEG XL") << QStringLiteral("jxl/animation.jxl");
}

void TestAnimationDecoder::open_moreThanThePixelLimit_isRefused()
{
    // The canvas, 64 x 48, is refused before frames are decoded.
    QFETCH(QString, file);
    DecodeError error;
    QVERIFY(!Open(file, &error, 64 * 48 - 1));
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
    QVERIFY(Open(file, &error, 64 * 48));
}

void TestAnimationDecoder::open_corruptData_fails_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("GIF") << QStringLiteral("broken/gif-corrupt.gif");
    QTest::newRow("WebP") << QStringLiteral("broken/webp-corrupt.webp");
    QTest::newRow("AVIF") << QStringLiteral("broken/avif-corrupt.avif");
    QTest::newRow("JPEG XL") << QStringLiteral("broken/jxl-corrupt.jxl");
}

void TestAnimationDecoder::open_corruptData_fails()
{
    QFETCH(QString, file);
    DecodeError error;
    QVERIFY(!Open(file, &error));
    QVERIFY(!error.message.isEmpty());
}

void TestAnimationDecoder::next_fileCutShort_failsWithTheFramesBeforeIt()
{
    // A JPEG XL animation cut in its last frame: the frames before it come,
    // then the next fails, saying why, rather than ending (the GIF structure
    // tells where a truncated GIF ends; libjxl tells only while decoding).
    const QByteArray whole = ReadTestImage(QStringLiteral("jxl/animation.jxl"));
    DecodeError error;
    const std::unique_ptr<AnimationDecoder> decoder =
        AnimationDecoder::Open(whole.left(whole.size() - 8), kMaxPixels, 1, &error);
    QVERIFY2(decoder, qPrintable(error.message));
    int frames = 0;
    while (decoder->Next(&error)) {
        ++frames;
    }
    QVERIFY(frames < 3);
    QVERIFY(!error.message.isEmpty());
}

void TestAnimationDecoder::hasIndependentFrames_eachKind_onlyWebpOfWholeFrames_data()
{
    // docs/milestones/M12-animation.md, 同時解碼: WebP frames that libwebp
    // draws on a transparent canvas without the one before (its key frames).
    QTest::addColumn<QString>("file");
    QTest::addColumn<bool>("independent");
    QTest::newRow("WebP, two whole opaque frames") << QStringLiteral("webp/animated.webp") << true;
    QTest::newRow("WebP, frames over part of the one before")
        << QStringLiteral("webp/animation.webp") << false;
    QTest::newRow("GIF") << QStringLiteral("qt/animation.gif") << false;
    QTest::newRow("AVIF") << QStringLiteral("avif/sequence.avif") << false;
    QTest::newRow("JPEG XL") << QStringLiteral("jxl/animation.jxl") << false;
}

void TestAnimationDecoder::hasIndependentFrames_eachKind_onlyWebpOfWholeFrames()
{
    QFETCH(QString, file);
    QFETCH(bool, independent);
    DecodeError error;
    const std::unique_ptr<AnimationDecoder> decoder = Open(file, &error);
    QVERIFY2(decoder, qPrintable(error.message));
    QCOMPARE(decoder->HasIndependentFrames(), independent);
}

void TestAnimationDecoder::decodeAt_independentFrames_matchTheFramesInOrder()
{
    // Each frame on its own, in any order: the pixels and the delay Next()
    // gives there.
    DecodeError error;
    const std::unique_ptr<AnimationDecoder> in_order =
        Open(QStringLiteral("webp/animated.webp"), &error);
    QVERIFY2(in_order, qPrintable(error.message));
    QList<AnimationFrame> expected;
    while (std::optional<AnimationFrame> frame = in_order->Next(&error)) {
        expected.append(*frame);
    }
    QCOMPARE(expected.size(), 2);
    const std::unique_ptr<AnimationDecoder> decoder =
        Open(QStringLiteral("webp/animated.webp"), &error);
    QVERIFY2(decoder, qPrintable(error.message));
    for (const int index : {1, 0, 1}) {
        const std::optional<AnimationFrame> frame = decoder->DecodeAt(index, &error);
        QVERIFY2(frame, qPrintable(error.message));
        QCOMPARE(frame->image, expected.at(index).image);
        QCOMPARE(frame->image.format(), expected.at(index).image.format());
        QCOMPARE(frame->delay_ms, expected.at(index).delay_ms);
    }
    // Next() as before, whatever was decoded on its own.
    QString why;
    const TestAnimation animation = FindAnimation(QStringLiteral("webp/animated.webp"));
    QCOMPARE(animation.frames.size(), 2);
    QVERIFY2(NextMatches(*decoder, animation, 0, &why), qPrintable(why));
}

void TestAnimationDecoder::decodeAt_fromSeveralThreadsAtOnce_givesTheSameFrames()
{
    // As the player decodes them, several at once.
    DecodeError error;
    const std::unique_ptr<AnimationDecoder> decoder =
        Open(QStringLiteral("webp/animated.webp"), &error);
    QVERIFY2(decoder, qPrintable(error.message));
    const std::optional<AnimationFrame> first = decoder->DecodeAt(0, &error);
    const std::optional<AnimationFrame> second = decoder->DecodeAt(1, &error);
    QVERIFY(first && second);
    std::atomic<int> wrong{0};
    std::vector<std::thread> threads;
    for (int t = 0; t < 4; ++t) {
        threads.emplace_back([&, t] {
            for (int i = 0; i < 40; ++i) {
                const int index = (i + t) % 2;
                DecodeError thread_error;
                const std::optional<AnimationFrame> frame = decoder->DecodeAt(index, &thread_error);
                if (!frame || frame->image != (index == 0 ? first : second)->image) {
                    ++wrong;
                }
            }
        });
    }
    for (std::thread& thread : threads) {
        thread.join();
    }
    QCOMPARE(wrong.load(), 0);
}

void TestAnimationDecoder::decodeAt_framesDecodedInOrderOnly_fails()
{
    // A frame drawn over the one before has nothing to be drawn over alone:
    // such animations are decoded in order only, even their first frame.
    for (const QString& file :
         {QStringLiteral("webp/animation.webp"), QStringLiteral("qt/animation.gif")}) {
        DecodeError error;
        const std::unique_ptr<AnimationDecoder> decoder = Open(file, &error);
        QVERIFY2(decoder, qPrintable(error.message));
        QVERIFY(!decoder->DecodeAt(0, &error));
        QVERIFY2(!error.message.isEmpty(), qPrintable(file));
    }
}

void TestAnimationDecoder::decodeAt_outOfRange_fails()
{
    DecodeError error;
    const std::unique_ptr<AnimationDecoder> decoder =
        Open(QStringLiteral("webp/animated.webp"), &error);
    QVERIFY2(decoder, qPrintable(error.message));
    for (const int index : {-1, 2}) {
        DecodeError out_of_range;
        QVERIFY(!decoder->DecodeAt(index, &out_of_range));
        QVERIFY(!out_of_range.message.isEmpty());
    }
}

void TestAnimationDecoder::next_iccProfile_resolvedOnceForAllFrames()
{
    // The profile is the file's, the same for every frame: resolved once
    // (docs/milestones/M17-rar-7z.md, M12-R5), the frames converted as each
    // on its own would be.
    const QByteArray plain = ReadTestImage(QStringLiteral("webp/animation.webp"));
    const QByteArray profile = QColorSpace(QColorSpace::DisplayP3).iccProfile();
    DecodeError error;
    const std::unique_ptr<AnimationDecoder> decoder =
        AnimationDecoder::Open(WithIccProfile(plain, profile), kMaxPixels, 1, &error);
    QVERIFY2(decoder, qPrintable(error.message));
    const std::unique_ptr<AnimationDecoder> original =
        AnimationDecoder::Open(plain, kMaxPixels, 1, &error);
    QVERIFY2(original, qPrintable(error.message));
    int frames = 0;
    while (const std::optional<AnimationFrame> frame = decoder->Next(&error)) {
        const std::optional<AnimationFrame> unconverted = original->Next(&error);
        QVERIFY(unconverted);
        QImage pixels = unconverted->image;
        pixels.setColorSpace(QColorSpace());  // as decoded, before the conversion
        QCOMPARE(frame->image, ConvertToSrgb(pixels, profile, QColorSpace()).image);
        ++frames;
    }
    QCOMPARE(frames, 5);
    QCOMPARE(decoder->GetColorSpaceResolutions(), 1);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAnimationDecoder)
#include "test_AnimationDecoder.moc"
