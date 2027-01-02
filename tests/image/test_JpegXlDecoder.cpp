#include <QColorSpace>
#include <QScopeGuard>
#include <QTest>

#include <algorithm>
#include <vector>

#include <jxl/decode.h>
#include <jxl/decode_cxx.h>
#include <jxl/encode.h>
#include <jxl/encode_cxx.h>

#include "DecoderTestSupport.h"
#include "image/decoders/JpegXlDecoder.h"

namespace tsuzuku {

namespace {

DecodeOptions Options()
{
    return DecodeOptions{100'000'000, std::nullopt, 1};
}

std::optional<DecodedImage> Decode(const QString& file, DecodeError* error)
{
    return JpegXlDecoder().Decode(ReadTestImage(file), Options(), error);
}

// A lossless image of 4 x 4 grey pixels in 16 bits that declares BT.2100's
// primaries and transfer: the file, or nothing when the encoder fails.
QByteArray Bt2100Jxl(JxlTransferFunction transfer)
{
    const JxlEncoderPtr encoder = JxlEncoderMake(nullptr);
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = 4;
    info.ysize = 4;
    info.bits_per_sample = 16;
    info.num_color_channels = 3;
    info.uses_original_profile = JXL_TRUE;
    if (JxlEncoderSetBasicInfo(encoder.get(), &info) != JXL_ENC_SUCCESS) {
        return {};
    }
    JxlColorEncoding color{};
    color.color_space = JXL_COLOR_SPACE_RGB;
    color.white_point = JXL_WHITE_POINT_D65;
    color.primaries = JXL_PRIMARIES_2100;
    color.transfer_function = transfer;
    color.rendering_intent = JXL_RENDERING_INTENT_RELATIVE;
    if (JxlEncoderSetColorEncoding(encoder.get(), &color) != JXL_ENC_SUCCESS) {
        return {};
    }
    JxlEncoderFrameSettings* settings = JxlEncoderFrameSettingsCreate(encoder.get(), nullptr);
    if (JxlEncoderSetFrameLossless(settings, JXL_TRUE) != JXL_ENC_SUCCESS) {
        return {};
    }
    const std::vector<uint16_t> samples(4 * 4 * 3, 30000);
    const JxlPixelFormat format{3, JXL_TYPE_UINT16, JXL_NATIVE_ENDIAN, 0};
    if (JxlEncoderAddImageFrame(settings, &format, samples.data(),
                                samples.size() * sizeof(uint16_t)) != JXL_ENC_SUCCESS) {
        return {};
    }
    JxlEncoderCloseInput(encoder.get());
    std::vector<uint8_t> output(4096);
    uint8_t* next = output.data();
    size_t available = output.size();
    if (JxlEncoderProcessOutput(encoder.get(), &next, &available) != JXL_ENC_SUCCESS) {
        return {};
    }
    return QByteArray(reinterpret_cast<const char*>(output.data()),
                      static_cast<qsizetype>(next - output.data()));
}

// A lossless 8-bit RGB image of canvas whose only frame is layer at 0, 0
// (cut by the canvas when larger), with extra (optional) channels: the file,
// or nothing when the encoder fails.
QByteArray LayeredJxl(QSize canvas, QSize layer, int extra)
{
    const JxlEncoderPtr encoder = JxlEncoderMake(nullptr);
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = static_cast<uint32_t>(canvas.width());
    info.ysize = static_cast<uint32_t>(canvas.height());
    info.bits_per_sample = 8;
    info.num_color_channels = 3;
    info.num_extra_channels = static_cast<uint32_t>(extra);
    info.uses_original_profile = JXL_TRUE;
    if (JxlEncoderSetBasicInfo(encoder.get(), &info) != JXL_ENC_SUCCESS) {
        return {};
    }
    for (int i = 0; i < extra; ++i) {
        JxlExtraChannelInfo channel;
        JxlEncoderInitExtraChannelInfo(JXL_CHANNEL_OPTIONAL, &channel);
        channel.bits_per_sample = 8;
        if (JxlEncoderSetExtraChannelInfo(encoder.get(), static_cast<size_t>(i), &channel) !=
            JXL_ENC_SUCCESS) {
            return {};
        }
    }
    JxlColorEncoding color{};
    color.color_space = JXL_COLOR_SPACE_RGB;
    color.white_point = JXL_WHITE_POINT_D65;
    color.primaries = JXL_PRIMARIES_SRGB;
    color.transfer_function = JXL_TRANSFER_FUNCTION_SRGB;
    color.rendering_intent = JXL_RENDERING_INTENT_RELATIVE;
    if (JxlEncoderSetColorEncoding(encoder.get(), &color) != JXL_ENC_SUCCESS) {
        return {};
    }
    JxlEncoderFrameSettings* settings = JxlEncoderFrameSettingsCreate(encoder.get(), nullptr);
    if (JxlEncoderSetFrameLossless(settings, JXL_TRUE) != JXL_ENC_SUCCESS) {
        return {};
    }
    JxlFrameHeader header;
    JxlEncoderInitFrameHeader(&header);
    header.layer_info.have_crop = JXL_TRUE;
    header.layer_info.xsize = static_cast<uint32_t>(layer.width());
    header.layer_info.ysize = static_cast<uint32_t>(layer.height());
    if (JxlEncoderSetFrameHeader(settings, &header) != JXL_ENC_SUCCESS) {
        return {};
    }
    const auto pixels = static_cast<size_t>(layer.width()) * static_cast<size_t>(layer.height());
    const std::vector<uint8_t> samples(pixels * 3, 128);
    const JxlPixelFormat format{3, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0};
    if (JxlEncoderAddImageFrame(settings, &format, samples.data(), samples.size()) !=
        JXL_ENC_SUCCESS) {
        return {};
    }
    const std::vector<uint8_t> plane(pixels, 200);
    const JxlPixelFormat plane_format{1, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0};
    for (int i = 0; i < extra; ++i) {
        if (JxlEncoderSetExtraChannelBuffer(settings, &plane_format, plane.data(), plane.size(),
                                            static_cast<uint32_t>(i)) != JXL_ENC_SUCCESS) {
            return {};
        }
    }
    JxlEncoderCloseInput(encoder.get());
    std::vector<uint8_t> output(64 * 1024);
    size_t written = 0;
    for (;;) {
        uint8_t* next = output.data() + written;
        size_t available = output.size() - written;
        const JxlEncoderStatus status = JxlEncoderProcessOutput(encoder.get(), &next, &available);
        written = static_cast<size_t>(next - output.data());
        if (status == JXL_ENC_SUCCESS) {
            break;
        }
        if (status != JXL_ENC_NEED_MORE_OUTPUT) {
            return {};
        }
        output.resize(output.size() * 2);
    }
    return QByteArray(reinterpret_cast<const char*>(output.data()),
                      static_cast<qsizetype>(written));
}

// A lossless image of 64 x 64 of two frames: the first a layer of first_layer
// at 0, 0 (cut by the canvas), not the last; the second the canvas, grey.
// Written quickly (effort 1).
QByteArray TwoFrameJxl(QSize first_layer)
{
    const JxlEncoderPtr encoder = JxlEncoderMake(nullptr);
    JxlBasicInfo info;
    JxlEncoderInitBasicInfo(&info);
    info.xsize = 64;
    info.ysize = 64;
    info.bits_per_sample = 8;
    info.num_color_channels = 3;
    info.uses_original_profile = JXL_TRUE;
    if (JxlEncoderSetBasicInfo(encoder.get(), &info) != JXL_ENC_SUCCESS) {
        return {};
    }
    JxlColorEncoding color{};
    color.color_space = JXL_COLOR_SPACE_RGB;
    color.white_point = JXL_WHITE_POINT_D65;
    color.primaries = JXL_PRIMARIES_SRGB;
    color.transfer_function = JXL_TRANSFER_FUNCTION_SRGB;
    color.rendering_intent = JXL_RENDERING_INTENT_RELATIVE;
    if (JxlEncoderSetColorEncoding(encoder.get(), &color) != JXL_ENC_SUCCESS) {
        return {};
    }
    JxlEncoderFrameSettings* settings = JxlEncoderFrameSettingsCreate(encoder.get(), nullptr);
    if (JxlEncoderSetFrameLossless(settings, JXL_TRUE) != JXL_ENC_SUCCESS ||
        JxlEncoderFrameSettingsSetOption(settings, JXL_ENC_FRAME_SETTING_EFFORT, 1) !=
            JXL_ENC_SUCCESS) {
        return {};
    }
    const JxlPixelFormat format{3, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 0};
    for (const QSize layer : {first_layer, QSize(64, 64)}) {
        JxlFrameHeader header;
        JxlEncoderInitFrameHeader(&header);
        header.layer_info.have_crop = JXL_TRUE;
        header.layer_info.xsize = static_cast<uint32_t>(layer.width());
        header.layer_info.ysize = static_cast<uint32_t>(layer.height());
        const std::vector<uint8_t> samples(
            static_cast<size_t>(layer.width()) * static_cast<size_t>(layer.height()) * 3, 128);
        if (JxlEncoderSetFrameHeader(settings, &header) != JXL_ENC_SUCCESS ||
            JxlEncoderAddImageFrame(settings, &format, samples.data(), samples.size()) !=
                JXL_ENC_SUCCESS) {
            return {};
        }
    }
    JxlEncoderCloseInput(encoder.get());
    std::vector<uint8_t> output(64 * 1024);
    size_t written = 0;
    for (;;) {
        uint8_t* next = output.data() + written;
        size_t available = output.size() - written;
        const JxlEncoderStatus status = JxlEncoderProcessOutput(encoder.get(), &next, &available);
        written = static_cast<size_t>(next - output.data());
        if (status == JXL_ENC_SUCCESS) {
            break;
        }
        if (status != JXL_ENC_NEED_MORE_OUTPUT) {
            return {};
        }
        output.resize(output.size() * 2);
    }
    return QByteArray(reinterpret_cast<const char*>(output.data()),
                      static_cast<qsizetype>(written));
}

// The sizes of the frames a decoder reports (coalescing off).
QList<QSize> ReportedLayers(const QByteArray& file)
{
    const JxlDecoderPtr decoder = JxlDecoderMake(nullptr);
    QList<QSize> layers;
    if (JxlDecoderSubscribeEvents(decoder.get(), JXL_DEC_FRAME) != JXL_DEC_SUCCESS ||
        JxlDecoderSetCoalescing(decoder.get(), JXL_FALSE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetInput(decoder.get(), reinterpret_cast<const uint8_t*>(file.constData()),
                           static_cast<size_t>(file.size())) != JXL_DEC_SUCCESS) {
        return layers;
    }
    while (JxlDecoderProcessInput(decoder.get()) == JXL_DEC_FRAME) {
        JxlFrameHeader header{};
        JxlDecoderGetFrameHeader(decoder.get(), &header);
        layers << QSize(static_cast<int>(header.layer_info.xsize),
                        static_cast<int>(header.layer_info.ysize));
    }
    return layers;
}

// file with its first frame's type made skip-progressive, which a decoder
// reports only when it is the last or shown for a while (not here); empty
// when not found. The encoder has the first frame's header start at a byte,
// after the image's header; its bits 1 and 2 (from the lowest) are the type.
QByteArray WithFirstFrameNotReported(const QByteArray& file)
{
    for (qsizetype at = 2; at < std::min<qsizetype>(file.size(), 256); ++at) {
        QByteArray changed = file;
        changed[at] = char(changed.at(at) | 0x06);
        if (ReportedLayers(changed) == QList<QSize>{QSize(64, 64)}) {
            return changed;
        }
    }
    return {};
}

}  // namespace

class TestJpegXlDecoder : public QObject {
    Q_OBJECT

private slots:
    void decode_testImages_matchTheManifest_data();
    void decode_testImages_matchTheManifest();
    void readInfo_turnedImage_reportsStoredSizeAndOrientation();
    void decode_turnedImage_isTurnedByLibjxl();
    void readInfo_animation_reportsTheFrameCount();
    void decode_animation_reportsTheFrameCount();
    void decode_16bitFile_reportsTheBitDepth();
    void decode_lossyImage_isSrgbFromLibjxl();
    void decode_losslessDisplayP3_givesItsProfile();
    void readInfo_notJpegXl_failsAsCorrupt();
    void decode_emptyData_failsAsCorrupt();
    void decode_cutAnywhere_isRefusedOrShownAsFarAsDecoded();
    void decode_hdrTransfer_warnsOfTheMissingToneMapping_data();
    void decode_hdrTransfer_warnsOfTheMissingToneMapping();
    void decode_moreThanThePixelLimit_isRefused();
    void decode_severalThreads_givesTheSameImage_data();
    void decode_severalThreads_givesTheSameImage();
    void decode_layerLargerThanThePixelLimit_isTooLarge_data();
    void decode_layerLargerThanThePixelLimit_isTooLarge();
    void decode_frameNotReportedLargerThanTheLimit_isTooLarge();
    void decode_memoryLimitTooSmall_isTooLarge();
    void decode_manyExtraChannels_isRefused_data();
    void decode_manyExtraChannels_isRefused();
};

void TestJpegXlDecoder::decode_testImages_matchTheManifest_data()
{
    QTest::addColumn<TestImage>("test");
    const QList<TestImage> images =
        LoadTestImages(QStringLiteral("jxl/")) + LoadTestImages(QStringLiteral("broken/jxl-"));
    QVERIFY(images.size() >= 13);
    for (const TestImage& image : images) {
        QTest::newRow(qPrintable(image.file)) << image;
    }
}

void TestJpegXlDecoder::decode_testImages_matchTheManifest()
{
    QFETCH(TestImage, test);
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(test.file, &error);
    QString message;
    QVERIFY2(MatchesManifest(test, decoded, error, &message), qPrintable(message));
}

void TestJpegXlDecoder::readInfo_turnedImage_reportsStoredSizeAndOrientation()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        JpegXlDecoder().ReadInfo(ReadTestImage(QStringLiteral("jxl/orientation-6.jxl")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(48, 64));  // stored turned
    QCOMPARE(info->orientation, Orientation::Rotate90);
}

void TestJpegXlDecoder::decode_turnedImage_isTurnedByLibjxl()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        Decode(QStringLiteral("jxl/orientation-5.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->orientation, Orientation::Normal);  // nothing left to apply
    QCOMPARE(decoded->image.size(), QSize(64, 48));
}

void TestJpegXlDecoder::readInfo_animation_reportsTheFrameCount()
{
    DecodeError error;
    const std::optional<ImageInfo> info =
        JpegXlDecoder().ReadInfo(ReadTestImage(QStringLiteral("jxl/animated.jxl")), &error);
    QVERIFY2(info.has_value(), qPrintable(error.message));
    QCOMPARE(info->size, QSize(64, 48));
    QCOMPARE(info->frame_count, 2);
}

void TestJpegXlDecoder::decode_animation_reportsTheFrameCount()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(QStringLiteral("jxl/animated.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->frame_count, 2);
}

void TestJpegXlDecoder::decode_16bitFile_reportsTheBitDepth()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded = Decode(QStringLiteral("jxl/16bit.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->bit_depth, 16);
    QCOMPARE(decoded->image.format(), QImage::Format_RGB32);
}

void TestJpegXlDecoder::decode_lossyImage_isSrgbFromLibjxl()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        Decode(QStringLiteral("jxl/icc-display-p3-lossy.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY(decoded->srgb);
    QVERIFY(decoded->icc_profile.isEmpty());
}

void TestJpegXlDecoder::decode_losslessDisplayP3_givesItsProfile()
{
    DecodeError error;
    const std::optional<DecodedImage> decoded =
        Decode(QStringLiteral("jxl/icc-display-p3.jxl"), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QVERIFY(!decoded->srgb);
    const QColorSpace space = QColorSpace::fromIccProfile(decoded->icc_profile);
    QVERIFY(space.isValid());
    QCOMPARE(space.primaries(), QColorSpace::Primaries::DciP3D65);
}

void TestJpegXlDecoder::readInfo_notJpegXl_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!JpegXlDecoder().ReadInfo(QByteArrayView("not a jpeg xl file"), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestJpegXlDecoder::decode_emptyData_failsAsCorrupt()
{
    DecodeError error;
    QVERIFY(!JpegXlDecoder().Decode(QByteArrayView(), Options(), &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::Corrupt);
}

void TestJpegXlDecoder::decode_cutAnywhere_isRefusedOrShownAsFarAsDecoded()
{
    // An untrusted file can end anywhere: each length is refused as corrupt,
    // or shown as far as it was decoded with the warning, or whole when only
    // what follows the pixels is missing. Cut after the header, before the
    // pixels, it is said so.
    const QByteArray jxl = ReadTestImage(QStringLiteral("jxl/icc-display-p3.jxl"));
    DecodeError error;
    const std::optional<DecodedImage> whole = JpegXlDecoder().Decode(jxl, Options(), &error);
    QVERIFY2(whole.has_value(), qPrintable(error.message));
    const QString truncated = QStringLiteral("truncated: shown as far as it was decoded");
    const QString before_pixels = QStringLiteral("the file is truncated before any pixels");
    int refused_before_pixels = 0;
    for (qsizetype size = 0; size < jxl.size(); ++size) {
        const std::optional<DecodedImage> decoded =
            JpegXlDecoder().Decode(jxl.left(size), Options(), &error);
        const QByteArray at = QByteArray::number(size);
        if (decoded) {
            QVERIFY2(decoded->warnings.contains(truncated) || decoded->image == whole->image,
                     at.constData());
        } else {
            QVERIFY2(error.reason == LoadError::Reason::Corrupt, at.constData());
            refused_before_pixels += error.message == before_pixels ? 1 : 0;
        }
    }
    QVERIFY(refused_before_pixels > 0);
}

void TestJpegXlDecoder::decode_hdrTransfer_warnsOfTheMissingToneMapping_data()
{
    QTest::addColumn<int>("transfer");
    QTest::addColumn<bool>("hdr");
    QTest::newRow("PQ") << int(JXL_TRANSFER_FUNCTION_PQ) << true;
    QTest::newRow("HLG") << int(JXL_TRANSFER_FUNCTION_HLG) << true;
    QTest::newRow("BT.709 curve: not HDR") << int(JXL_TRANSFER_FUNCTION_709) << false;
}

void TestJpegXlDecoder::decode_hdrTransfer_warnsOfTheMissingToneMapping()
{
    // Shown with the colours of its profile, without tone mapping: said in
    // the image's information.
    QFETCH(int, transfer);
    QFETCH(bool, hdr);
    const QByteArray jxl = Bt2100Jxl(static_cast<JxlTransferFunction>(transfer));
    QVERIFY(!jxl.isEmpty());
    DecodeError error;
    const std::optional<DecodedImage> decoded = JpegXlDecoder().Decode(jxl, Options(), &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(4, 4));
    QCOMPARE(decoded->warnings.contains(QStringLiteral("HDR image shown without tone mapping")),
             hdr);
}

void TestJpegXlDecoder::decode_moreThanThePixelLimit_isRefused()
{
    DecodeError error;
    const DecodeOptions options{64 * 48 - 1, std::nullopt, 1};
    QVERIFY(!JpegXlDecoder()
                 .Decode(ReadTestImage(QStringLiteral("jxl/lossless.jxl")), options, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestJpegXlDecoder::decode_severalThreads_givesTheSameImage_data()
{
    QTest::addColumn<QString>("file");
    QTest::newRow("jxl/lossy.jxl") << QStringLiteral("jxl/lossy.jxl");
    QTest::newRow("jxl/lossless.jxl") << QStringLiteral("jxl/lossless.jxl");
    QTest::newRow("jxl/alpha.jxl") << QStringLiteral("jxl/alpha.jxl");
}

void TestJpegXlDecoder::decode_severalThreads_givesTheSameImage()
{
    // A page of the preview mode decodes with several threads
    // (docs/milestones/M8-cache-and-timing.md, 解碼器的執行緒): the same image.
    QFETCH(QString, file);
    const QByteArray data = ReadTestImage(file);
    DecodeOptions threaded = Options();
    threaded.threads = 4;
    DecodeError error;
    const std::optional<DecodedImage> one = JpegXlDecoder().Decode(data, Options(), &error);
    QVERIFY(one.has_value());
    const std::optional<DecodedImage> four = JpegXlDecoder().Decode(data, threaded, &error);
    QVERIFY(four.has_value());
    QCOMPARE(four->image, one->image);
}

void TestJpegXlDecoder::decode_layerLargerThanThePixelLimit_isTooLarge_data()
{
    // A frame (a layer) can be larger than the image, and libjxl allocates it
    // whole: each held to the pixel limit too (docs/milestones/
    // M31-bug-fixes.md).
    QTest::addColumn<QSize>("layer");
    QTest::addColumn<bool>("too_large");
    QTest::newRow("the size of the image") << QSize(64, 64) << false;
    QTest::newRow("larger than the limit") << QSize(128, 128) << true;
}

void TestJpegXlDecoder::decode_layerLargerThanThePixelLimit_isTooLarge()
{
    QFETCH(QSize, layer);
    QFETCH(bool, too_large);
    const QByteArray file = LayeredJxl(QSize(64, 64), layer, 0);
    QVERIFY(!file.isEmpty());
    const DecodeOptions options{10'000, std::nullopt, 1};  // over the image's 4,096
    DecodeError error;
    const std::optional<DecodedImage> decoded = JpegXlDecoder().Decode(file, options, &error);
    if (too_large) {
        QVERIFY(!decoded.has_value());
        QCOMPARE(error.reason, LoadError::Reason::TooLarge);
    } else {
        QVERIFY2(decoded.has_value(), qPrintable(error.message));
        QCOMPARE(decoded->image.size(), QSize(64, 64));
    }
}

void TestJpegXlDecoder::decode_frameNotReportedLargerThanTheLimit_isTooLarge()
{
    // The layers' check sees the frames a decoder reports; libjxl allocates
    // for those it does not too. What it holds to decode an image is limited
    // (docs/milestones/M33.5-bug-fixes.md): here 4 MiB, a layer of 1024 x 1024
    // taking about 12.
    JpegXlDecoder::SetMemoryLimitForTesting(4 * 1024 * 1024);
    const auto restore = qScopeGuard([] { JpegXlDecoder::SetMemoryLimitForTesting(0); });
    const QByteArray file = TwoFrameJxl(QSize(1024, 1024));
    QVERIFY(!file.isEmpty());
    QCOMPARE(ReportedLayers(file), (QList<QSize>{QSize(1024, 1024), QSize(64, 64)}));
    const QByteArray hidden = WithFirstFrameNotReported(file);
    QVERIFY(!hidden.isEmpty());
    const DecodeOptions options{10'000, std::nullopt, 1};  // over the image's 4,096
    DecodeError error;
    QVERIFY(!JpegXlDecoder().Decode(hidden, options, &error).has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
    // The image itself within the limit: decoded.
    const std::optional<DecodedImage> decoded =
        JpegXlDecoder().Decode(TwoFrameJxl(QSize(64, 64)), options, &error);
    QVERIFY2(decoded.has_value(), qPrintable(error.message));
    QCOMPARE(decoded->image.size(), QSize(64, 64));
}

void TestJpegXlDecoder::decode_memoryLimitTooSmall_isTooLarge()
{
    // libjxl's allocations failing over the limit are an error it reports,
    // too large, not a crash (docs/milestones/M33.5-bug-fixes.md).
    JpegXlDecoder::SetMemoryLimitForTesting(64 * 1024);
    const auto restore = qScopeGuard([] { JpegXlDecoder::SetMemoryLimitForTesting(0); });
    DecodeError error;
    QVERIFY(!JpegXlDecoder()
                 .Decode(ReadTestImage(QStringLiteral("jxl/lossy.jxl")), DecodeOptions{}, &error)
                 .has_value());
    QCOMPARE(error.reason, LoadError::Reason::TooLarge);
}

void TestJpegXlDecoder::decode_manyExtraChannels_isRefused_data()
{
    // libjxl decodes each extra channel as a plane of the image's size, though
    // only alpha is used: at most 4 (docs/milestones/M31-bug-fixes.md).
    QTest::addColumn<int>("extra");
    QTest::addColumn<bool>("refused");
    QTest::newRow("4") << 4 << false;
    QTest::newRow("5") << 5 << true;
}

void TestJpegXlDecoder::decode_manyExtraChannels_isRefused()
{
    QFETCH(int, extra);
    QFETCH(bool, refused);
    const QByteArray file = LayeredJxl(QSize(16, 16), QSize(16, 16), extra);
    QVERIFY(!file.isEmpty());
    DecodeError error;
    const std::optional<DecodedImage> decoded = JpegXlDecoder().Decode(file, Options(), &error);
    QCOMPARE(!decoded.has_value(), refused);
    if (refused) {
        QCOMPARE(error.reason, LoadError::Reason::UnsupportedFormat);
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestJpegXlDecoder)
#include "test_JpegXlDecoder.moc"
