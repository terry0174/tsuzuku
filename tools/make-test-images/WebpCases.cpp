// The WebP images of the test set, written with libwebp.

#include <QColorSpace>
#include <QList>
#include <QTransform>

#include <webp/encode.h>
#include <webp/mux.h>

#include "Generator.h"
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

}  // namespace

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
        {{"webp/animated.webp",
          rgb_reference,
          "exact",
          "first frame",
          {},
          "two frames: the first is shown until animations come (M12)"},
         Animated({rgb, rgb.transformed(QTransform().rotate(180))})},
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
    return true;
}

}  // namespace tsuzuku::test_images
