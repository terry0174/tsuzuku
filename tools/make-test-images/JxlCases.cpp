// The JPEG XL images of the test set, written with libjxl's encoder (single
// threaded, so the output is the same every time).

#include <QColorSpace>
#include <QDir>
#include <QFile>
#include <QList>
#include <QTransform>

#include <cstring>
#include <vector>

#include <jxl/encode.h>
#include <jxl/encode_cxx.h>

#include "Cases.h"
#include "Generator.h"
#include "Pattern.h"
#include "Transforms.h"

namespace tsuzuku::test_images {

namespace {

struct JxlOptions {
    bool lossless = true;  // false: lossy (VarDCT in XYB, distance 1)
    bool progressive = false;
    int bits = 8;
    bool alpha = false;
    int orientation = 1;     // EXIF values, as JxlOrientation
    QByteArray icc_profile;  // none: sRGB
    QList<int> durations;    // of each frame of an animation, in milliseconds; 500 if not given
    int loops = 0;           // how many times an animation plays; 0: forever
    int effort = 0;          // of the encoder, 1 (fastest) to 9; 0: libjxl's default
};

// The samples of an image, interleaved grey, RGB or with alpha, 8 or 16 bits
// (native byte order). Format_Grayscale8 images give one colour channel.
std::vector<uint8_t> Samples(const QImage& image, const JxlOptions& options)
{
    const bool gray = image.format() == QImage::Format_Grayscale8;
    std::vector<uint8_t> samples;
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = image.pixel(x, y);
            QList<int> channels;
            if (gray) {
                channels << qRed(pixel);
            } else {
                channels << qRed(pixel) << qGreen(pixel) << qBlue(pixel);
            }
            if (options.alpha) {
                channels << qAlpha(pixel);
            }
            for (const int value : channels) {
                if (options.bits == 16) {
                    const auto wide = static_cast<uint16_t>(value * 257);  // value, in 16 bits
                    uint8_t bytes[2];
                    std::memcpy(bytes, &wide, 2);
                    samples.insert(samples.end(), bytes, bytes + 2);
                } else {
                    samples.push_back(static_cast<uint8_t>(value));
                }
            }
        }
    }
    return samples;
}

// Runs the encoder to the end: the file, or nothing on failure.
QByteArray Output(JxlEncoder* encoder)
{
    JxlEncoderCloseInput(encoder);
    std::vector<uint8_t> output(4096);
    uint8_t* next = output.data();
    size_t available = output.size();
    JxlEncoderStatus status = JXL_ENC_NEED_MORE_OUTPUT;
    while ((status = JxlEncoderProcessOutput(encoder, &next, &available)) ==
           JXL_ENC_NEED_MORE_OUTPUT) {
        const auto used = static_cast<size_t>(next - output.data());
        output.resize(output.size() * 2);
        next = output.data() + used;
        available = output.size() - used;
    }
    if (status != JXL_ENC_SUCCESS) {
        return {};
    }
    return QByteArray(reinterpret_cast<const char*>(output.data()),
                      static_cast<qsizetype>(next - output.data()));
}

QByteArray Encode(const QList<QImage>& frames, const JxlOptions& options)
{
    const JxlEncoderPtr encoder = JxlEncoderMake(nullptr);
    if (!encoder) {
        return {};
    }
    const QImage& first = frames.first();
    const bool gray = first.format() == QImage::Format_Grayscale8;
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = static_cast<uint32_t>(first.width());
    info.ysize = static_cast<uint32_t>(first.height());
    info.bits_per_sample = static_cast<uint32_t>(options.bits);
    info.num_color_channels = gray ? 1 : 3;
    info.uses_original_profile = options.lossless ? JXL_TRUE : JXL_FALSE;
    info.orientation = static_cast<JxlOrientation>(options.orientation);
    if (options.alpha) {
        info.alpha_bits = static_cast<uint32_t>(options.bits);
        info.num_extra_channels = 1;
    }
    if (frames.size() > 1) {
        info.have_animation = JXL_TRUE;
        info.animation.tps_numerator = 1000;  // durations in milliseconds
        info.animation.tps_denominator = 1;
        info.animation.num_loops = static_cast<uint32_t>(options.loops);
    }
    if (JxlEncoderSetBasicInfo(encoder.get(), &info) != JXL_ENC_SUCCESS) {
        return {};
    }
    if (options.alpha) {
        JxlExtraChannelInfo alpha;
        JxlEncoderInitExtraChannelInfo(JXL_CHANNEL_ALPHA, &alpha);
        alpha.bits_per_sample = static_cast<uint32_t>(options.bits);
        if (JxlEncoderSetExtraChannelInfo(encoder.get(), 0, &alpha) != JXL_ENC_SUCCESS) {
            return {};
        }
    }
    JxlEncoderStatus status = JXL_ENC_SUCCESS;
    if (options.icc_profile.isEmpty()) {
        JxlColorEncoding srgb;
        JxlColorEncodingSetToSRGB(&srgb, gray ? JXL_TRUE : JXL_FALSE);
        status = JxlEncoderSetColorEncoding(encoder.get(), &srgb);
    } else {
        status = JxlEncoderSetICCProfile(
            encoder.get(), reinterpret_cast<const uint8_t*>(options.icc_profile.constData()),
            static_cast<size_t>(options.icc_profile.size()));
    }
    JxlEncoderFrameSettings* settings = JxlEncoderFrameSettingsCreate(encoder.get(), nullptr);
    if (status != JXL_ENC_SUCCESS || settings == nullptr) {
        return {};
    }
    status = options.lossless ? JxlEncoderSetFrameLossless(settings, JXL_TRUE)
                              : JxlEncoderSetFrameDistance(settings, 1.0f);
    if (status == JXL_ENC_SUCCESS && options.effort > 0) {
        status = JxlEncoderFrameSettingsSetOption(settings, JXL_ENC_FRAME_SETTING_EFFORT,
                                                  options.effort);
    }
    if (status == JXL_ENC_SUCCESS && options.progressive) {
        // The DC and AC in separate passes, so that a truncated file still
        // holds the first passes.
        for (const JxlEncoderFrameSettingId id :
             {JXL_ENC_FRAME_SETTING_PROGRESSIVE_DC, JXL_ENC_FRAME_SETTING_PROGRESSIVE_AC}) {
            if (JxlEncoderFrameSettingsSetOption(settings, id, 1) != JXL_ENC_SUCCESS) {
                return {};
            }
        }
    }
    const JxlPixelFormat format{(gray ? 1u : 3u) + (options.alpha ? 1u : 0u),
                                options.bits == 16 ? JXL_TYPE_UINT16 : JXL_TYPE_UINT8,
                                JXL_NATIVE_ENDIAN, 0};
    for (qsizetype i = 0; i < frames.size(); ++i) {
        const QImage& frame = frames.at(i);
        if (frames.size() > 1) {
            JxlFrameHeader header;
            JxlEncoderInitFrameHeader(&header);
            header.duration = static_cast<uint32_t>(options.durations.value(i, 500));
            if (JxlEncoderSetFrameHeader(settings, &header) != JXL_ENC_SUCCESS) {
                return {};
            }
        }
        const std::vector<uint8_t> samples = Samples(frame, options);
        if (status != JXL_ENC_SUCCESS ||
            JxlEncoderAddImageFrame(settings, &format, samples.data(), samples.size()) !=
                JXL_ENC_SUCCESS) {
            return {};
        }
    }
    return Output(encoder.get());
}

// A JPEG file recompressed without loss, as cjxl does by default: libjxl keeps
// the DCT coefficients, and what it needs to rebuild the JPEG file exactly.
QByteArray RecompressJpeg(const QByteArray& jpeg)
{
    const JxlEncoderPtr encoder = JxlEncoderMake(nullptr);
    if (!encoder || jpeg.isEmpty() ||
        JxlEncoderStoreJPEGMetadata(encoder.get(), JXL_TRUE) != JXL_ENC_SUCCESS) {
        return {};
    }
    JxlEncoderFrameSettings* settings = JxlEncoderFrameSettingsCreate(encoder.get(), nullptr);
    if (settings == nullptr ||
        JxlEncoderAddJPEGFrame(settings, reinterpret_cast<const uint8_t*>(jpeg.constData()),
                               static_cast<size_t>(jpeg.size())) != JXL_ENC_SUCCESS) {
        return {};
    }
    return Output(encoder.get());
}

// The headers of a file, then noise of the same length in place of the image data.
QByteArray WithNoiseAfter(QByteArray jxl, qsizetype header_length)
{
    for (qsizetype i = header_length; i < jxl.size(); ++i) {
        jxl[i] = static_cast<char>((i * 73 + 41) & 0xFF);
    }
    return jxl;
}

}  // namespace

bool WriteJxlAnimations(const QString& folder, QString* error)
{
    // 08: the counter of 01 counter.gif; encoded fast (minutes in a Debug
    // build otherwise).
    QList<QImage> frames;
    JxlOptions options;
    options.effort = 1;
    for (int i = 1; i <= 30; ++i) {
        frames.append(CounterFrame(QSize(480, 480), i, i, 30));
        options.durations << 100;
    }
    const QByteArray jxl = Encode(frames, options);
    if (jxl.isEmpty()) {
        *error = QStringLiteral("cannot encode 08 counter.jxl");
        return false;
    }
    return WriteFileTo(QDir(folder).filePath(QStringLiteral("08 counter.jxl")), jxl, error);
}

bool AddJxlCases(Generator& generator)
{
    const QImage rgb = MakePattern(PatternKind::Rgb);
    const QString rgb_reference = Generator::ReferenceFor(PatternKind::Rgb);
    const QColorSpace p3(QColorSpace::DisplayP3);
    const QImage p3_pixels = StoredInColorSpace(rgb, p3);
    // The options of each case, named: GCC warns about designated initializers
    // that leave members out (-Wmissing-field-initializers).
    JxlOptions lossy;
    lossy.lossless = false;
    JxlOptions lossy_progressive = lossy;
    lossy_progressive.progressive = true;
    JxlOptions alpha;
    alpha.alpha = true;
    JxlOptions bits_16;
    bits_16.bits = 16;
    JxlOptions orientation_6;
    orientation_6.orientation = 6;
    JxlOptions orientation_5;
    orientation_5.orientation = 5;
    JxlOptions display_p3;
    display_p3.icc_profile = p3.iccProfile();
    JxlOptions display_p3_lossy = display_p3;
    display_p3_lossy.lossless = false;
    const QByteArray lossless = Encode({rgb}, {});
    const QByteArray progressive = Encode({rgb}, lossy_progressive);

    // jpeg/baseline.jpg, written just before by AddJpegCases.
    QFile jpeg_file(QDir(generator.GetRoot()).filePath(QStringLiteral("jpeg/baseline.jpg")));
    const QByteArray jpeg =
        jpeg_file.open(QIODevice::ReadOnly) ? jpeg_file.readAll() : QByteArray();

    struct Item {
        Case test_case;
        QByteArray bytes;
    };
    const QList<Item> items{
        {{"jxl/lossless.jxl", rgb_reference, "exact", {}, {}, "lossless (modular)"}, lossless},
        {{"jxl/lossy.jxl", rgb_reference, "lossy", {}, {}, "lossy (VarDCT in XYB, distance 1)"},
         Encode({rgb}, lossy)},
        {{"jxl/alpha.jxl",
          Generator::ReferenceFor(PatternKind::Rgba),
          "exact",
          {},
          {},
          "lossless, with alpha"},
         Encode({MakePattern(PatternKind::Rgba)}, alpha)},
        {{"jxl/gray.jxl",
          Generator::ReferenceFor(PatternKind::Gray),
          "exact",
          {},
          {},
          "greyscale, lossless"},
         Encode({MakePattern(PatternKind::Gray)}, {})},
        {{"jxl/16bit.jxl", rgb_reference, "exact", {}, {}, "16-bit, lossless"},
         Encode({rgb}, bits_16)},
        {{"jxl/orientation-6.jxl",
          rgb_reference,
          "exact",
          {},
          {},
          "stored turned, with orientation 6 in the header"},
         Encode({StoredForOrientation(rgb, 6)}, orientation_6)},
        {{"jxl/orientation-5.jxl",
          rgb_reference,
          "exact",
          {},
          {},
          "stored transposed, with orientation 5 in the header"},
         Encode({StoredForOrientation(rgb, 5)}, orientation_5)},
        {{"jxl/icc-display-p3.jxl",
          rgb_reference,
          "exact",
          {},
          {},
          "Display P3 colours with its profile, lossless: converted from the profile"},
         Encode({p3_pixels}, display_p3)},
        {{"jxl/icc-display-p3-lossy.jxl",
          rgb_reference,
          "lossy",
          {},
          {},
          "Display P3 colours with its profile, lossy: libjxl gives sRGB"},
         Encode({p3_pixels}, display_p3_lossy)},
        {{"jxl/from-jpeg.jxl",
          rgb_reference,
          "lossy",
          {},
          {},
          "jpeg/baseline.jpg recompressed without loss"},
         RecompressJpeg(jpeg)},
        {{"broken/jxl-truncated.jxl",
          rgb_reference,
          "partial",
          "truncated",
          {},
          "progressive, cut in the last passes: the passes read are shown, with a warning"},
         progressive.left(progressive.size() * 3 / 4)},
        {{"broken/jxl-corrupt.jxl",
          {},
          {},
          {},
          "corrupt",
          "the headers of jxl/lossless.jxl, then noise"},
         WithNoiseAfter(lossless, 24)},
    };
    for (const Item& item : items) {
        if (item.bytes.isEmpty() || !generator.Add(item.test_case, item.bytes)) {
            return false;
        }
    }

    // Animations (M12): every frame as decoded, how long each is shown, and
    // how many times the animation plays (0: forever).
    const QImage turned = rgb.transformed(QTransform().rotate(180));
    JxlOptions three_frames;
    three_frames.durations = {100, 200, 50};
    three_frames.loops = 2;
    const QByteArray animated = Encode({rgb, turned}, {});
    const QByteArray animation = Encode({rgb, turned, rgb}, three_frames);
    const QString turned_reference = Generator::TurnedReference();
    return !animated.isEmpty() && !animation.isEmpty() &&
           generator.AddAnimation({"jxl/animated.jxl",
                                   rgb_reference,
                                   "exact",
                                   {},
                                   {},
                                   "two frames, half a second each, looping"},
                                  animated, {{rgb_reference, 500}, {turned_reference, 500}}, 0) &&
           generator.AddAnimation(
               {"jxl/animation.jxl",
                rgb_reference,
                "exact",
                {},
                {},
                "three frames of 100, 200 and 50 ms; played twice"},
               animation, {{rgb_reference, 100}, {turned_reference, 200}, {rgb_reference, 50}}, 2);
}

}  // namespace tsuzuku::test_images
