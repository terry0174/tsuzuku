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

}  // namespace

bool AddWebpCases(Generator& generator)
{
    const QImage rgb = MakePattern(PatternKind::Rgb);
    const QImage rgba = MakePattern(PatternKind::Rgba);
    const QString rgb_reference = Generator::ReferenceFor(PatternKind::Rgb);
    const QString rgba_reference = Generator::ReferenceFor(PatternKind::Rgba);
    const QColorSpace p3(QColorSpace::DisplayP3);
    const QByteArray lossy = Lossy(rgb);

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
        {{"broken/webp-truncated.webp",
          rgb_reference,
          "partial",
          "truncated",
          {},
          "cut near the end: the rows decoded are kept, with a warning"},
         // VP8 needs its whole first partition (the modes of every macroblock)
         // before any row, and in a small image it is a large part of the file.
         lossy.left(lossy.size() * 85 / 100)},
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
