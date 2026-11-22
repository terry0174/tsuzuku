// The WebP images of the test set, written with libwebp.

#include <QColorSpace>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QTransform>

#include <algorithm>

#include <webp/encode.h>
#include <webp/mux.h>

#include <QDir>

#include "Cases.h"
#include "Generator.h"
#include "Pattern.h"
#include "Transforms.h"

namespace tsuzuku::test_images {

namespace {

// Format_ARGB32 and Format_RGB32 are B, G, R, A in memory on little-endian
// machines, the only ones the project builds for.
QImage Bgra(const QImage& image)
{
    return image.convertToFormat(QImage::Format_ARGB32);
}

QByteArray Take(uint8_t* data, size_t size)
{
    QByteArray bytes(reinterpret_cast<const char*>(data), static_cast<qsizetype>(size));
    WebPFree(data);
    return bytes;
}

QByteArray Lossy(const QImage& image)
{
    const QImage bgra = Bgra(image);
    uint8_t* out = nullptr;
    const size_t size = WebPEncodeBGRA(bgra.constBits(), bgra.width(), bgra.height(),
                                       static_cast<int>(bgra.bytesPerLine()), 90.0f, &out);
    return size == 0 ? QByteArray() : Take(out, size);
}

QByteArray Lossless(const QImage& image)
{
    const QImage bgra = Bgra(image);
    uint8_t* out = nullptr;
    const size_t size = WebPEncodeLosslessBGRA(bgra.constBits(), bgra.width(), bgra.height(),
                                               static_cast<int>(bgra.bytesPerLine()), &out);
    return size == 0 ? QByteArray() : Take(out, size);
}

QByteArray WithIccProfile(const QByteArray& webp, const QByteArray& icc)
{
    WebPMux* mux = WebPMuxNew();
    const WebPData image{reinterpret_cast<const uint8_t*>(webp.constData()),
                         static_cast<size_t>(webp.size())};
    const WebPData profile{reinterpret_cast<const uint8_t*>(icc.constData()),
                           static_cast<size_t>(icc.size())};
    WebPData assembled{nullptr, 0};
    QByteArray result;
    if (WebPMuxSetImage(mux, &image, 1) == WEBP_MUX_OK &&
        WebPMuxSetChunk(mux, "ICCP", &profile, 1) == WEBP_MUX_OK &&
        WebPMuxAssemble(mux, &assembled) == WEBP_MUX_OK) {
        result = QByteArray(reinterpret_cast<const char*>(assembled.bytes),
                            static_cast<qsizetype>(assembled.size));
    }
    WebPDataClear(&assembled);
    WebPMuxDelete(mux);
    return result;
}

// Lossless frames, 500 ms each.
QByteArray Animated(const QList<QImage>& frames)
{
    WebPAnimEncoderOptions encoder_options;
    WebPConfig config;
    if (!WebPAnimEncoderOptionsInit(&encoder_options) || !WebPConfigInit(&config)) {
        return {};
    }
    config.lossless = 1;
    const QSize size = frames.first().size();
    WebPAnimEncoder* encoder = WebPAnimEncoderNew(size.width(), size.height(), &encoder_options);
    if (encoder == nullptr) {
        return {};
    }
    int timestamp = 0;
    bool ok = true;
    for (const QImage& frame : frames) {
        const QImage bgra = Bgra(frame);
        WebPPicture picture;
        if (!WebPPictureInit(&picture)) {
            ok = false;
            break;
        }
        picture.use_argb = 1;
        picture.width = bgra.width();
        picture.height = bgra.height();
        ok = WebPPictureImportBGRA(&picture, bgra.constBits(),
                                   static_cast<int>(bgra.bytesPerLine())) &&
             WebPAnimEncoderAdd(encoder, &picture, timestamp, &config);
        WebPPictureFree(&picture);
        if (!ok) {
            break;
        }
        timestamp += 500;
    }
    WebPData assembled{nullptr, 0};
    ok = ok && WebPAnimEncoderAdd(encoder, nullptr, timestamp, nullptr) &&
         WebPAnimEncoderAssemble(encoder, &assembled);
    QByteArray result;
    if (ok) {
        result = QByteArray(reinterpret_cast<const char*>(assembled.bytes),
                            static_cast<qsizetype>(assembled.size));
    }
    WebPDataClear(&assembled);
    WebPAnimEncoderDelete(encoder);
    return result;
}

void AppendLe(QByteArray& bytes, quint32 value, int length)
{
    for (int i = 0; i < length; ++i) {
        bytes.append(static_cast<char>((value >> (8 * i)) & 0xFF));
    }
}

QByteArray Chunk(const char* fourcc, const QByteArray& payload)
{
    QByteArray chunk(fourcc, 4);
    AppendLe(chunk, static_cast<quint32>(payload.size()), 4);
    chunk.append(payload);
    if (payload.size() % 2 != 0) {
        chunk.append('\0');  // chunks are padded to an even size
    }
    return chunk;
}

// An animation of one frame covering the canvas (VP8X with the animation flag,
// ANIM, one ANMF), as some tools write. libwebp's encoder and muxer write a
// still image instead, so the chunks are written here (WebP container
// specification). still: a still WebP file, whose image chunk the frame takes.
QByteArray AnimationOfOneFrame(const QByteArray& still, QSize size)
{
    const auto width = static_cast<quint32>(size.width());
    const auto height = static_cast<quint32>(size.height());
    QByteArray vp8x;
    vp8x.append('\x02');  // the animation flag
    vp8x.append(QByteArray(3, '\0'));
    AppendLe(vp8x, width - 1, 3);
    AppendLe(vp8x, height - 1, 3);
    QByteArray anim(4, '\0');  // background colour
    AppendLe(anim, 0, 2);      // loop forever
    QByteArray anmf;
    AppendLe(anmf, 0, 3);  // x / 2
    AppendLe(anmf, 0, 3);  // y / 2
    AppendLe(anmf, width - 1, 3);
    AppendLe(anmf, height - 1, 3);
    AppendLe(anmf, 500, 3);      // duration in milliseconds
    anmf.append('\x02');         // do not blend, do not dispose
    anmf.append(still.mid(12));  // after "RIFF", the size and "WEBP"
    const QByteArray body =
        QByteArray("WEBP") + Chunk("VP8X", vp8x) + Chunk("ANIM", anim) + Chunk("ANMF", anmf);
    QByteArray riff("RIFF");
    AppendLe(riff, static_cast<quint32>(body.size()), 4);
    return riff + body;
}

// A frame of an animated WebP (an ANMF chunk): its pixels, where on the
// canvas (even: the container keeps half), how long, whether it is blended
// with the canvas by its alpha or replaces what is there, and whether its
// area is cleared to transparent once it has been shown.
struct WebpFrame {
    QImage pixels;
    QPoint at;
    int duration_ms = 0;
    bool blend = true;
    bool dispose = false;
};

// An animated WebP file of lossless frames, or lossy ones (WebP container
// specification): VP8X, ANIM with a background colour (a hint, which libwebp
// does not use) and a loop count (0: forever), and an ANMF chunk for each
// frame. With total, frames over again until there are that many: each
// encoded once.
QByteArray AnimatedWebp(QSize canvas, const QList<WebpFrame>& frames, int loop_count,
                        QRgb background, bool lossy = false, qsizetype total = 0)
{
    bool alpha = false;
    for (const WebpFrame& frame : frames) {
        alpha = alpha || frame.pixels.hasAlphaChannel();
    }
    QByteArray vp8x;
    vp8x.append(static_cast<char>(0x02 | (alpha ? 0x10 : 0x00)));  // animation, alpha
    vp8x.append(QByteArray(3, '\0'));
    AppendLe(vp8x, static_cast<quint32>(canvas.width() - 1), 3);
    AppendLe(vp8x, static_cast<quint32>(canvas.height() - 1), 3);
    QByteArray anim;
    AppendLe(anim, background, 4);  // blue, green, red, alpha
    AppendLe(anim, static_cast<quint32>(loop_count), 2);
    QByteArray body = QByteArray("WEBP") + Chunk("VP8X", vp8x) + Chunk("ANIM", anim);
    QList<QByteArray> chunks;
    for (const WebpFrame& frame : frames) {
        const QByteArray still = lossy ? Lossy(frame.pixels) : Lossless(frame.pixels);
        if (still.isEmpty()) {
            return {};
        }
        QByteArray anmf;
        AppendLe(anmf, static_cast<quint32>(frame.at.x() / 2), 3);
        AppendLe(anmf, static_cast<quint32>(frame.at.y() / 2), 3);
        AppendLe(anmf, static_cast<quint32>(frame.pixels.width() - 1), 3);
        AppendLe(anmf, static_cast<quint32>(frame.pixels.height() - 1), 3);
        AppendLe(anmf, static_cast<quint32>(frame.duration_ms), 3);
        anmf.append(static_cast<char>((frame.blend ? 0x00 : 0x02) | (frame.dispose ? 0x01 : 0x00)));
        anmf.append(still.mid(12));  // after "RIFF", the size and "WEBP"
        chunks.append(Chunk("ANMF", anmf));
    }
    for (qsizetype i = 0; i < std::max(total, chunks.size()); ++i) {
        body += chunks.at(i % chunks.size());
    }
    QByteArray riff("RIFF");
    AppendLe(riff, static_cast<quint32>(body.size()), 4);
    return riff + body;
}

// The frames of an animated WebP as libwebp gives them: the canvas
// transparent to begin with; each frame blended with it by its alpha
// (non-premultiplied "over") or in place of what is there, its area cleared
// once it has been shown if it says so.
QList<QImage> ComposeWebp(QSize size, const QList<WebpFrame>& frames)
{
    QImage canvas(size, QImage::Format_ARGB32);
    canvas.fill(Qt::transparent);
    canvas.setColorSpace(QColorSpace::SRgb);
    QList<QImage> shown;
    for (const WebpFrame& frame : frames) {
        for (int y = 0; y < frame.pixels.height(); ++y) {
            for (int x = 0; x < frame.pixels.width(); ++x) {
                const QPoint at = frame.at + QPoint(x, y);
                const QRgb source = frame.pixels.pixel(x, y);
                QRgb result = source;
                if (frame.blend) {
                    const QRgb below = canvas.pixel(at);
                    const double source_alpha = qAlpha(source) / 255.0;
                    const double below_alpha = qAlpha(below) / 255.0 * (1.0 - source_alpha);
                    const double alpha = source_alpha + below_alpha;
                    const auto channel = [&](int over, int under) {
                        return alpha == 0.0
                                   ? 0
                                   : qRound((over * source_alpha + under * below_alpha) / alpha);
                    };
                    result = qRgba(channel(qRed(source), qRed(below)),
                                   channel(qGreen(source), qGreen(below)),
                                   channel(qBlue(source), qBlue(below)), qRound(alpha * 255.0));
                }
                canvas.setPixel(at, result);
            }
        }
        shown.append(canvas.copy());
        if (frame.dispose) {
            const QRect area(frame.at, frame.pixels.size());
            for (int y = area.top(); y <= area.bottom(); ++y) {
                for (int x = area.left(); x <= area.right(); ++x) {
                    canvas.setPixel(x, y, qRgba(0, 0, 0, 0));
                }
            }
        }
    }
    return shown;
}

}  // namespace

namespace {

// The large animation (LargeFrame()) of count lossy frames of size, 33 ms
// each (30 a second), looping. A second of frames over again: encoding them
// takes a tenth of the time (minutes in a Debug build otherwise), and each
// frame is still decoded on its own.
QByteArray LargeWebp(QSize size, int count)
{
    constexpr int kSecond = 30;
    QList<WebpFrame> frames;
    for (int i = 1; i <= kSecond; ++i) {
        frames.append({LargeFrame(size, i, i, kSecond), QPoint(0, 0), 33, false, false});
    }
    return AnimatedWebp(size, frames, 0, 0xFFFFFFFF, true, count);
}

}  // namespace

QByteArray LoopingWebp(QSize canvas, const QList<QImage>& frames, int duration_ms)
{
    QList<WebpFrame> webp_frames;
    for (const QImage& frame : frames) {
        webp_frames.append({frame, QPoint(0, 0), duration_ms, false, false});
    }
    return AnimatedWebp(canvas, webp_frames, 0, 0xFFFFFFFF);
}

bool WriteWebpAnimations(const QString& folder, bool measure, QString* error)
{
    const QDir dir(folder);
    if (measure) {
        return WriteFileTo(dir.filePath(QStringLiteral("measure 1280x720 120.webp")),
                           LargeWebp(QSize(1280, 720), 120), error);
    }
    // 03: the counter of 01 counter.gif.
    const QSize square(480, 480);
    QList<WebpFrame> counter;
    for (int i = 1; i <= 30; ++i) {
        counter.append({CounterFrame(square, i, i, 30), QPoint(0, 0), 100, false, false});
    }
    // 06: half-transparent frames on a canvas red on the left and blue on
    // the right: a green square mixed with what is under it; another in
    // place of what is under it, cleared to transparent after it; a yellow
    // bar mixed.
    const QSize canvas(480, 360);
    QImage first(canvas, QImage::Format_ARGB32);
    first.fill(QColor(230, 30, 30));
    for (int y = 0; y < canvas.height(); ++y) {
        for (int x = canvas.width() / 2; x < canvas.width(); ++x) {
            first.setPixel(x, y, qRgb(40, 70, 230));
        }
    }
    QImage bar(480, 90, QImage::Format_ARGB32);
    bar.fill(QColor(250, 220, 30, 160));
    const QColor green(30, 200, 60, 128);
    const QList<WebpFrame> blend{
        {first, QPoint(0, 0), 700, false, false},
        {MakeSquare(180, green), QPoint(60, 60), 700, true, false},
        {MakeSquare(180, green), QPoint(240, 60), 700, false, true},
        {bar, QPoint(0, 270), 700, true, false},
    };
    return WriteFileTo(dir.filePath(QStringLiteral("03 counter.webp")),
                       AnimatedWebp(square, counter, 0, 0xFFFFFFFF), error) &&
           WriteFileTo(dir.filePath(QStringLiteral("06 blend.webp")),
                       AnimatedWebp(canvas, blend, 0, 0xFFFFFFFF), error) &&
           // 10: 1920 x 1080, 300 frames of 33 ms, about 10 seconds.
           WriteFileTo(dir.filePath(QStringLiteral("10 large.webp")),
                       LargeWebp(QSize(1920, 1080), 300), error);
}

bool AddWebpCases(Generator& generator)
{
    const QImage rgb = MakePattern(PatternKind::Rgb);
    const QImage rgba = MakePattern(PatternKind::Rgba);
    const QString rgb_reference = Generator::ReferenceFor(PatternKind::Rgb);
    const QString rgba_reference = Generator::ReferenceFor(PatternKind::Rgba);
    const QColorSpace p3(QColorSpace::DisplayP3);
    const QByteArray lossy = Lossy(rgb);
    const QByteArray lossy_p3 = Lossy(StoredInColorSpace(rgb, p3));
    const QByteArray lossy_p3_with_profile = WithIccProfile(lossy_p3, p3.iccProfile());

    struct Item {
        Case test_case;
        QByteArray bytes;
    };
    const QList<Item> items{
        {{"webp/lossy.webp", rgb_reference, "lossy", {}, {}, "lossy (VP8)"}, lossy},
        {{"webp/lossless.webp", rgb_reference, "exact", {}, {}, "lossless (VP8L)"}, Lossless(rgb)},
        {{"webp/lossy-alpha.webp", rgba_reference, "lossy", {}, {}, "lossy with alpha"},
         Lossy(rgba)},
        {{"webp/lossless-alpha.webp", rgba_reference, "exact", {}, {}, "lossless with alpha"},
         Lossless(rgba)},
        {{"webp/icc-display-p3.webp",
          rgb_reference,
          "exact",
          {},
          {},
          "Display P3 colours with its profile (ICCP chunk)"},
         WithIccProfile(Lossless(StoredInColorSpace(rgb, p3)), p3.iccProfile())},
        {{"webp/animated-one-frame.webp",
          rgb_reference,
          "exact",
          {},
          {},
          "an animation of one frame: shown without a warning"},
         AnimationOfOneFrame(Lossless(rgb), rgb.size())},
        {{"broken/webp-truncated.webp",
          rgb_reference,
          "partial",
          "truncated",
          {},
          "cut near the end: the rows decoded are kept, with a warning"},
         // VP8 needs its whole first partition (the modes of every macroblock)
         // before any row, and in a small image it is a large part of the file.
         lossy.left(lossy.size() * 85 / 100)},
        {{"broken/webp-icc-truncated.webp",
          rgb_reference,
          "partial",
          "truncated",
          {},
          "Display P3 with its profile, cut in the image data: the profile is still applied"},
         // The profile comes before the image: the same part of the image is cut.
         lossy_p3_with_profile.left(lossy_p3_with_profile.size() - lossy_p3.size() * 15 / 100)},
        {{"broken/webp-corrupt.webp", {}, {}, {}, "corrupt", "a WebP header, then noise"},
         QByteArray("RIFF\x40\x00\x00\x00WEBPVP8 ", 16) + QByteArray(56, '\x33')},
    };
    for (const Item& item : items) {
        if (item.bytes.isEmpty() || !generator.Add(item.test_case, item.bytes)) {
            return false;
        }
    }

    // Animations (M12): every frame as decoded, how long each is shown, and
    // how many times the animation plays (0: forever).
    const QSize canvas(kPatternWidth, kPatternHeight);
    const std::array<QColor, 4> quadrants = QuadrantColors(PatternKind::Rgb);
    QColor half_red = quadrants[0];
    half_red.setAlpha(128);
    QColor half_green = quadrants[1];
    half_green.setAlpha(128);
    const QList<WebpFrame> frames{
        {rgb, QPoint(0, 0), 100, false, false},
        {MakeSquare(16, quadrants[2]), QPoint(8, 8), 0, true, false},   // blue
        {MakeSquare(16, half_red), QPoint(40, 8), 20, true, true},      // over the green, cleared
        {MakeSquare(16, half_green), QPoint(8, 24), 50, false, false},  // in place of the blue
        {MakeSquare(8, quadrants[3]), QPoint(48, 32), 1000, true, false},
    };
    const QByteArray animated = Animated({rgb, rgb.transformed(QTransform().rotate(180))});
    const QByteArray animation = AnimatedWebp(canvas, frames, 3, qRgba(255, 255, 255, 255));
    return !animated.isEmpty() && !animation.isEmpty() &&
           generator.AddAnimation({"webp/animated.webp",
                                   rgb_reference,
                                   "exact",
                                   {},
                                   {},
                                   "two frames, half a second each, looping"},
                                  animated,
                                  {{rgb_reference, 500}, {Generator::TurnedReference(), 500}}, 0) &&
           generator.AddDrawnAnimation(
               {"webp/animation.webp",
                {},
                "exact",
                {},
                {},
                "five frames over part of the canvas: blended or not, cleared or not, half "
                "transparent; durations from 0 to 1 second; a white background colour, which "
                "decoders do not use; played three times"},
               animation, ComposeWebp(canvas, frames), {100, 0, 20, 50, 1000}, 3);
}

}  // namespace tsuzuku::test_images
