#include "image/decoders/JpegXlDecoder.h"

#include <QColor>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <utility>

#include <jxl/decode.h>
#include <jxl/decode_cxx.h>
#include <jxl/memory_manager.h>
#include <jxl/thread_parallel_runner.h>
#include <jxl/thread_parallel_runner_cxx.h>

#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

// JpegXlDecoder::SetMemoryLimitForTesting(); 0: not set.
std::atomic<qint64> memory_limit_for_testing{0};

// libjxl's allocations to decode an image, counted: over the limit they fail,
// which libjxl reports as an error (docs/milestones/M33.5-bug-fixes.md). So
// the frames a decoder does not report (IsRefused() checks those it does)
// are limited too. libjxl allocates on the parallel runner's threads as well.
class JxlBudget {
public:
    JxlBudget() : manager_{this, &Alloc, &Free} {}
    JxlBudget(const JxlBudget&) = delete;
    JxlBudget& operator=(const JxlBudget&) = delete;

    // For JxlDecoderMake(), which copies it: this outlives the decoder.
    const JxlMemoryManager* GetManager() const { return &manager_; }
    // The most libjxl may hold at a time; 0: no limit.
    void SetLimit(qint64 bytes) { limit_.store(bytes); }
    qint64 GetLimit() const { return limit_.load(); }
    bool IsExceeded() const { return exceeded_.load(); }

private:
    // Before what libjxl gets: its size, which free() is not given. libjxl
    // aligns what it needs itself.
    static constexpr std::size_t kHeader = 16;

    static void* Alloc(void* opaque, std::size_t size)
    {
        auto* budget = static_cast<JxlBudget*>(opaque);
        const qint64 limit = budget->limit_.load();
        const qint64 used = budget->used_.fetch_add(qint64(size)) + qint64(size);
        if (limit > 0 && used > limit) {
            budget->used_.fetch_sub(qint64(size));
            budget->exceeded_.store(true);
            return nullptr;
        }
        auto* block = static_cast<unsigned char*>(std::malloc(size + kHeader));
        if (block == nullptr) {
            budget->used_.fetch_sub(qint64(size));
            return nullptr;
        }
        std::memcpy(block, &size, sizeof(size));
        return block + kHeader;
    }

    static void Free(void* opaque, void* address)
    {
        if (address == nullptr) {
            return;
        }
        auto* budget = static_cast<JxlBudget*>(opaque);
        unsigned char* block = static_cast<unsigned char*>(address) - kHeader;
        std::size_t size = 0;
        std::memcpy(&size, block, sizeof(size));
        budget->used_.fetch_sub(qint64(size));
        std::free(block);
    }

    JxlMemoryManager manager_;
    std::atomic<qint64> used_{0};
    std::atomic<qint64> limit_{0};
    std::atomic<bool> exceeded_{false};
};

// What libjxl may hold to decode an image of pixels (the canvas or its largest
// layer, the larger) on threads, when there is a pixel limit. Measured with
// libjxl 0.13 (docs/milestones/M33.5-bug-fixes.md): 3 (lossy) to 17 (lossless,
// 16-bit, alpha) bytes a pixel, 4 MiB for a small image, about 1 MiB more a
// thread; about four times as much.
qint64 JxlMemoryLimit(qint64 pixels, int threads, qint64 max_pixels)
{
    if (const qint64 testing = memory_limit_for_testing.load(); testing > 0) {
        return testing;
    }
    if (max_pixels <= 0) {
        return 0;  // no limit, as for the layers
    }
    constexpr qint64 kMinBytes = qint64(64) << 20;
    constexpr qint64 kBytesPerPixel = 64;
    constexpr qint64 kBytesPerThread = qint64(4) << 20;
    return std::max(kMinBytes, kBytesPerPixel * pixels) + kBytesPerThread * std::max(threads, 1);
}

// libjxl's failure: too large when it asked for more than budget allows.
void SetFailure(const JxlBudget& budget, const QString& what, DecodeError* error)
{
    if (budget.IsExceeded()) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("needs more than %1 MiB to decode")
                           .arg(QString::number(budget.GetLimit() >> 20)));
        return;
    }
    SetDecodeError(error, LoadError::Reason::Corrupt, what);
}

// A decoder with the whole file as its input. The input is not closed, so a
// truncated file stops with JXL_DEC_NEED_MORE_INPUT, after which what was
// decoded can still be flushed. Without a parallel runner, on the thread
// that decodes (Decode() adds one for several threads). Allocating through
// manager when given (JxlBudget).
JxlDecoderPtr MakeDecoder(QByteArrayView data, int events, bool keep_orientation,
                          const JxlMemoryManager* manager = nullptr)
{
    JxlDecoderPtr decoder = JxlDecoderMake(manager);
    if (!decoder || JxlDecoderSubscribeEvents(decoder.get(), events) != JXL_DEC_SUCCESS ||
        JxlDecoderSetKeepOrientation(decoder.get(), keep_orientation ? JXL_TRUE : JXL_FALSE) !=
            JXL_DEC_SUCCESS ||
        JxlDecoderSetUnpremultiplyAlpha(decoder.get(), JXL_TRUE) != JXL_DEC_SUCCESS ||
        JxlDecoderSetInput(decoder.get(), reinterpret_cast<const uint8_t*>(data.data()),
                           static_cast<size_t>(data.size())) != JXL_DEC_SUCCESS) {
        return nullptr;
    }
    return decoder;
}

// More extra channels are refused: libjxl decodes each as a plane of the
// image's size, though only alpha is used (docs/milestones/M31-bug-fixes.md).
constexpr uint32_t kMaxExtraChannels = 4;

// The first event of a decoder subscribed to JXL_DEC_BASIC_INFO.
bool ReadBasicInfo(JxlDecoder* decoder, JxlBasicInfo* basic, DecodeError* error)
{
    const JxlDecoderStatus status = JxlDecoderProcessInput(decoder);
    if (status == JXL_DEC_BASIC_INFO && JxlDecoderGetBasicInfo(decoder, basic) == JXL_DEC_SUCCESS) {
        return true;
    }
    SetDecodeError(error, LoadError::Reason::Corrupt,
                   status == JXL_DEC_NEED_MORE_INPUT
                       ? QStringLiteral("the file ends in the header")
                       : QStringLiteral("not a valid JPEG XL header"));
    return false;
}

Orientation OrientationOf(const JxlBasicInfo& basic)
{
    const int value = static_cast<int>(basic.orientation);
    return value >= 1 && value <= 8 ? static_cast<Orientation>(value) : Orientation::Normal;
}

// Ticks of an animation in milliseconds, rounded: at most what an int holds.
int Milliseconds(const JxlAnimationHeader& animation, uint32_t ticks)
{
    if (animation.tps_numerator == 0) {
        return 0;
    }
    const double ms =
        std::round(1000.0 * ticks * animation.tps_denominator / animation.tps_numerator);
    return static_cast<int>(std::min(ms, static_cast<double>(std::numeric_limits<int>::max())));
}

// Refused besides the image's size: more extra channels than
// kMaxExtraChannels, or a frame (a layer, which can be larger than the image
// and is allocated whole) over the pixel limit (docs/milestones/
// M31-bug-fixes.md). The layers are read from the frames' headers; *largest:
// the pixels of the largest (0 without a pixel limit).
bool IsRefused(QByteArrayView data, const JxlBasicInfo& basic, qint64 max_pixels, qint64* largest,
               DecodeError* error)
{
    *largest = 0;
    if (basic.num_extra_channels > kMaxExtraChannels) {
        SetDecodeError(error, LoadError::Reason::UnsupportedFormat,
                       QStringLiteral("%1 extra channels").arg(basic.num_extra_channels));
        return true;
    }
    if (max_pixels <= 0) {
        return false;
    }
    const JxlDecoderPtr decoder = MakeDecoder(data, JXL_DEC_FRAME, true);
    if (!decoder || JxlDecoderSetCoalescing(decoder.get(), JXL_FALSE) != JXL_DEC_SUCCESS) {
        return false;
    }
    while (JxlDecoderProcessInput(decoder.get()) == JXL_DEC_FRAME) {
        JxlFrameHeader header{};
        if (JxlDecoderGetFrameHeader(decoder.get(), &header) != JXL_DEC_SUCCESS) {
            continue;
        }
        *largest = std::max(*largest, qint64(header.layer_info.xsize) * header.layer_info.ysize);
        if (qint64(header.layer_info.xsize) * header.layer_info.ysize > max_pixels) {
            SetDecodeError(error, LoadError::Reason::TooLarge,
                           QStringLiteral("a layer of %1 x %2 pixels")
                               .arg(header.layer_info.xsize)
                               .arg(header.layer_info.ysize));
            return true;
        }
    }
    return false;
}

// How long each frame of an animation is shown, in milliseconds, read from
// their headers: libjxl skips their pixels when no image is asked for. A
// damaged file gives the frames before the damage.
QList<int> FrameDurations(QByteArrayView data, const JxlAnimationHeader& animation)
{
    const JxlDecoderPtr decoder = MakeDecoder(data, JXL_DEC_FRAME, true);
    QList<int> durations;
    while (decoder && JxlDecoderProcessInput(decoder.get()) == JXL_DEC_FRAME) {
        JxlFrameHeader header{};
        durations << (JxlDecoderGetFrameHeader(decoder.get(), &header) == JXL_DEC_SUCCESS
                          ? Milliseconds(animation, header.duration)
                          : 0);
    }
    return durations;
}

// The frames of an animation, counted from their headers (FrameDurations()).
int CountFrames(QByteArrayView data, const JxlAnimationHeader& animation)
{
    return std::max(static_cast<int>(FrameDurations(data, animation).size()), 1);
}

// Whether the colours are sRGB (or its grey), so that nothing needs converting.
bool IsSrgb(const JxlColorEncoding& encoding)
{
    const bool gray = encoding.color_space == JXL_COLOR_SPACE_GRAY;
    return (gray || encoding.color_space == JXL_COLOR_SPACE_RGB) &&
           encoding.white_point == JXL_WHITE_POINT_D65 &&
           (gray || encoding.primaries == JXL_PRIMARIES_SRGB) &&
           encoding.transfer_function == JXL_TRANSFER_FUNCTION_SRGB;
}

// At JXL_DEC_COLOR_ENCODING. libjxl converts lossy (XYB) images to the colour
// space asked for by itself; other images it converts only with a colour
// management system, which would fail the whole image on a profile it cannot
// use. Those keep their colours, and ColorManagement converts them from the
// ICC profile libjxl gives (made from the header when the file has none).
void ReadColors(JxlDecoder* decoder, const JxlBasicInfo& basic, DecodedImage* decoded)
{
    JxlColorEncoding encoding{};
    if (JxlDecoderGetColorAsEncodedProfile(decoder, JXL_COLOR_PROFILE_TARGET_ORIGINAL, &encoding) ==
            JXL_DEC_SUCCESS &&
        (encoding.transfer_function == JXL_TRANSFER_FUNCTION_PQ ||
         encoding.transfer_function == JXL_TRANSFER_FUNCTION_HLG)) {
        decoded->warnings << QStringLiteral("HDR image shown without tone mapping");
    }
    if (basic.uses_original_profile == JXL_FALSE) {
        JxlColorEncoding srgb{};  // JxlColorEncodingSetToSRGB is in the encoder's header
        srgb.color_space =
            basic.num_color_channels == 1 ? JXL_COLOR_SPACE_GRAY : JXL_COLOR_SPACE_RGB;
        srgb.white_point = JXL_WHITE_POINT_D65;
        srgb.primaries = JXL_PRIMARIES_SRGB;
        srgb.transfer_function = JXL_TRANSFER_FUNCTION_SRGB;
        srgb.rendering_intent = JXL_RENDERING_INTENT_RELATIVE;
        // On failure the pixels stay as they are, described below.
        JxlDecoderSetPreferredColorProfile(decoder, &srgb);
    }
    if (JxlDecoderGetColorAsEncodedProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA, &encoding) ==
            JXL_DEC_SUCCESS &&
        IsSrgb(encoding)) {
        decoded->srgb = true;
        return;
    }
    size_t size = 0;
    if (JxlDecoderGetICCProfileSize(decoder, JXL_COLOR_PROFILE_TARGET_DATA, &size) ==
            JXL_DEC_SUCCESS &&
        size > 0) {
        QByteArray icc(static_cast<qsizetype>(size), Qt::Uninitialized);
        if (JxlDecoderGetColorAsICCProfile(decoder, JXL_COLOR_PROFILE_TARGET_DATA,
                                           reinterpret_cast<uint8_t*>(icc.data()),
                                           size) == JXL_DEC_SUCCESS) {
            decoded->icc_profile = icc;
            return;
        }
    }
    decoded->warnings << QStringLiteral("the colour space is unknown; colours not converted");
    decoded->srgb = true;
}

// At JXL_DEC_NEED_IMAGE_OUT_BUFFER: 8-bit RGBA straight into the image. libjxl
// repeats grey into R, G and B, and gives alpha 255 to images without alpha.
bool SetOutputBuffer(JxlDecoder* decoder, const JxlBasicInfo& basic, QImage* image,
                     DecodeError* error)
{
    const bool alpha = basic.alpha_bits > 0;
    *image = QImage(static_cast<int>(basic.xsize), static_cast<int>(basic.ysize),
                    alpha ? QImage::Format_RGBA8888 : QImage::Format_RGBX8888);
    if (image->isNull()) {
        SetDecodeError(
            error, LoadError::Reason::OutOfMemory,
            QStringLiteral("cannot allocate %1 x %2 pixels").arg(basic.xsize).arg(basic.ysize));
        return false;
    }
    // What a truncated file does not reach stays like this.
    image->fill(alpha ? QColor(Qt::transparent) : QColor(128, 128, 128));
    // Rows of 4 x width bytes, as QImage has them (its rows are 4-byte aligned).
    const JxlPixelFormat format{4, JXL_TYPE_UINT8, JXL_NATIVE_ENDIAN, 4};
    size_t size = 0;
    if (JxlDecoderImageOutBufferSize(decoder, &format, &size) != JXL_DEC_SUCCESS ||
        size > static_cast<size_t>(image->sizeInBytes()) ||
        JxlDecoderSetImageOutBuffer(decoder, &format, image->bits(), size) != JXL_DEC_SUCCESS) {
        SetDecodeError(error, LoadError::Reason::Corrupt,
                       QStringLiteral("the image does not fit its %1 x %2 buffer")
                           .arg(basic.xsize)
                           .arg(basic.ysize));
        return false;
    }
    return true;
}

// The frames of an animation as libjxl composes them (coalescing, the
// default), upright, each with its duration. The decoder has read the basic
// information and the colours; the frames follow.
class JxlFrames : public FrameReader {
public:
    JxlFrames(QByteArrayView data, std::unique_ptr<JxlBudget> budget, JxlDecoderPtr decoder,
              JxlThreadParallelRunnerPtr runner, const JxlBasicInfo& basic,
              const DecodedImage& colors, int frames)
        : data_(data),
          budget_(std::move(budget)),
          decoder_(std::move(decoder)),
          runner_(std::move(runner)),
          basic_(basic),
          frames_(frames)
    {
        colors_.srgb = colors.srgb;
        colors_.icc_profile = colors.icc_profile;
    }

    int GetFrameCount() const override { return frames_; }
    int GetPlays() const override { return static_cast<int>(basic_.animation.num_loops); }

    std::optional<DecodedFrame> Next(DecodeError* error) override
    {
        DecodedFrame frame;
        QImage image;
        for (;;) {
            switch (JxlDecoderProcessInput(decoder_.get())) {
                case JXL_DEC_BASIC_INFO:  // again after Rewind()
                    break;
                case JXL_DEC_COLOR_ENCODING: {
                    // Again after Rewind(), which forgets the profile asked for.
                    DecodedImage colors;
                    ReadColors(decoder_.get(), basic_, &colors);
                    break;
                }
                case JXL_DEC_FRAME: {
                    JxlFrameHeader header{};
                    if (JxlDecoderGetFrameHeader(decoder_.get(), &header) == JXL_DEC_SUCCESS) {
                        frame.delay_ms = Milliseconds(basic_.animation, header.duration);
                    }
                    break;
                }
                case JXL_DEC_NEED_IMAGE_OUT_BUFFER:
                    if (!SetOutputBuffer(decoder_.get(), basic_, &image, error)) {
                        return std::nullopt;
                    }
                    break;
                case JXL_DEC_FULL_IMAGE:
                    frame.image = colors_;
                    frame.image.image = image.convertToFormat(
                        basic_.alpha_bits > 0 ? QImage::Format_ARGB32_Premultiplied
                                              : QImage::Format_RGB32);
                    if (frame.image.image.isNull()) {
                        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                                       QStringLiteral("cannot convert frame %1").arg(index_ + 1));
                        return std::nullopt;
                    }
                    ++index_;
                    return frame;
                case JXL_DEC_SUCCESS:  // after the last frame
                    return std::nullopt;
                case JXL_DEC_NEED_MORE_INPUT:
                    SetDecodeError(error, LoadError::Reason::Corrupt,
                                   QStringLiteral("the file ends in frame %1").arg(index_ + 1));
                    return std::nullopt;
                default:
                    SetFailure(*budget_,
                               QStringLiteral("frame %1: invalid or unsupported JPEG XL data")
                                   .arg(index_ + 1),
                               error);
                    return std::nullopt;
            }
        }
    }

    bool Rewind(DecodeError* error) override
    {
        JxlDecoderRewind(decoder_.get());
        index_ = 0;
        // Rewinding drops the input; the events subscribed to stay.
        if (JxlDecoderSetInput(decoder_.get(), reinterpret_cast<const uint8_t*>(data_.data()),
                               static_cast<size_t>(data_.size())) != JXL_DEC_SUCCESS) {
            SetDecodeError(error, LoadError::Reason::Other, QStringLiteral("cannot rewind"));
            return false;
        }
        return true;
    }

private:
    QByteArrayView data_;
    std::unique_ptr<JxlBudget> budget_;  // before the decoder, which uses it until it goes
    JxlDecoderPtr decoder_;
    // After the decoder, so that it goes first, once the decoder no longer
    // uses it (as in Decode()).
    JxlThreadParallelRunnerPtr runner_;
    JxlBasicInfo basic_;
    DecodedImage colors_;  // the colours of every frame: sRGB, or its profile
    int frames_;
    int index_ = 0;  // of the next frame
};

}  // namespace

void JpegXlDecoder::SetMemoryLimitForTesting(qint64 bytes)
{
    memory_limit_for_testing.store(bytes);
}

QString JpegXlDecoder::GetName() const
{
    return QStringLiteral("libjxl ") + LibjxlVersion();
}

std::optional<ImageInfo> JpegXlDecoder::ReadInfo(QByteArrayView data, DecodeError* error) const
{
    // The orientation is kept, so that the size is the stored one.
    const JxlDecoderPtr decoder = MakeDecoder(data, JXL_DEC_BASIC_INFO, true);
    if (!decoder) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot create the decoder"));
        return std::nullopt;
    }
    JxlBasicInfo basic{};
    if (!ReadBasicInfo(decoder.get(), &basic, error)) {
        return std::nullopt;
    }
    ImageInfo info;
    info.size = QSize(static_cast<int>(basic.xsize), static_cast<int>(basic.ysize));
    info.orientation = OrientationOf(basic);
    info.frame_count = basic.have_animation != JXL_FALSE ? CountFrames(data, basic.animation) : 1;
    info.animated = basic.have_animation != JXL_FALSE;
    return info;
}

qint64 JpegXlDecoder::DecodeMemory(QByteArrayView data, const ImageInfo& info,
                                   const DecodeOptions& options) const
{
    // A frame of three floats a pixel besides the 8-bit image: three times
    // as much.
    const qint64 image = ImageBytes(DecodedSize(data, info, options));
    return 4 * image;
}

std::optional<DecodedImage> JpegXlDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                                  DecodeError* error) const
{
    // libjxl turns the image upright: the basic information has the upright
    // size. The budget before the decoder, which uses it until it goes.
    JxlBudget budget;
    const JxlDecoderPtr decoder =
        MakeDecoder(data, JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING | JXL_DEC_FULL_IMAGE, false,
                    budget.GetManager());
    // Several threads for a page of the preview; declared after the decoder,
    // the runner goes first, once the decoder no longer uses it.
    JxlThreadParallelRunnerPtr runner;
    if (decoder && options.threads > 1) {
        runner = JxlThreadParallelRunnerMake(nullptr, static_cast<size_t>(options.threads));
        if (!runner || JxlDecoderSetParallelRunner(decoder.get(), JxlThreadParallelRunner,
                                                   runner.get()) != JXL_DEC_SUCCESS) {
            runner.reset();  // on this thread then
        }
    }
    if (!decoder) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot create the decoder"));
        return std::nullopt;
    }
    JxlBasicInfo basic{};
    if (!ReadBasicInfo(decoder.get(), &basic, error)) {
        return std::nullopt;
    }
    if (options.max_pixels > 0 && qint64(basic.xsize) * basic.ysize > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(basic.xsize).arg(basic.ysize));
        return std::nullopt;
    }
    qint64 largest = 0;
    if (IsRefused(data, basic, options.max_pixels, &largest, error)) {
        return std::nullopt;
    }
    budget.SetLimit(JxlMemoryLimit(std::max(qint64(basic.xsize) * basic.ysize, largest),
                                   options.threads, options.max_pixels));

    DecodedImage decoded;
    decoded.bit_depth = static_cast<int>(basic.bits_per_sample);
    QImage image;
    for (bool done = false; !done;) {
        switch (JxlDecoderProcessInput(decoder.get())) {
            case JXL_DEC_COLOR_ENCODING:
                ReadColors(decoder.get(), basic, &decoded);
                break;
            case JXL_DEC_NEED_IMAGE_OUT_BUFFER:
                if (!SetOutputBuffer(decoder.get(), basic, &image, error)) {
                    return std::nullopt;
                }
                break;
            case JXL_DEC_FULL_IMAGE:  // the first frame: animations stop here
                done = true;
                break;
            case JXL_DEC_NEED_MORE_INPUT:
                if (image.isNull() || JxlDecoderFlushImage(decoder.get()) != JXL_DEC_SUCCESS) {
                    SetDecodeError(error, LoadError::Reason::Corrupt,
                                   QStringLiteral("the file is truncated before any pixels"));
                    return std::nullopt;
                }
                decoded.warnings << QStringLiteral("truncated: shown as far as it was decoded");
                done = true;
                break;
            default:  // JXL_DEC_ERROR, or the end of the file without an image
                SetFailure(budget, QStringLiteral("invalid or unsupported JPEG XL data"), error);
                return std::nullopt;
        }
    }
    decoded.image = image.convertToFormat(basic.alpha_bits > 0 ? QImage::Format_ARGB32_Premultiplied
                                                               : QImage::Format_RGB32);
    if (decoded.image.isNull()) {
        SetDecodeError(
            error, LoadError::Reason::OutOfMemory,
            QStringLiteral("cannot convert %1 x %2 pixels").arg(basic.xsize).arg(basic.ysize));
        return std::nullopt;
    }
    if (basic.have_animation != JXL_FALSE) {
        // The others: OpenFrames().
        QList<int> durations = FrameDurations(data, basic.animation);
        decoded.frame_count = std::max(static_cast<int>(durations.size()), 1);
        if (decoded.frame_count > 1) {
            decoded.plays = static_cast<int>(basic.animation.num_loops);
            decoded.delays_ms = std::move(durations);
        }
    }
    return decoded;
}

std::unique_ptr<FrameReader> JpegXlDecoder::OpenFrames(QByteArrayView data,
                                                       const DecodeOptions& options,
                                                       DecodeError* error) const
{
    // libjxl turns the frames upright, and composes them (coalescing).
    auto budget = std::make_unique<JxlBudget>();
    JxlDecoderPtr decoder = MakeDecoder(
        data, JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING | JXL_DEC_FRAME | JXL_DEC_FULL_IMAGE,
        false, budget->GetManager());
    if (!decoder) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot create the decoder"));
        return nullptr;
    }
    JxlThreadParallelRunnerPtr runner;
    if (options.threads > 1) {
        runner = JxlThreadParallelRunnerMake(nullptr, static_cast<size_t>(options.threads));
        if (!runner || JxlDecoderSetParallelRunner(decoder.get(), JxlThreadParallelRunner,
                                                   runner.get()) != JXL_DEC_SUCCESS) {
            runner.reset();  // on the thread that decodes then
        }
    }
    JxlBasicInfo basic{};
    if (!ReadBasicInfo(decoder.get(), &basic, error)) {
        return nullptr;
    }
    if (basic.have_animation == JXL_FALSE) {
        SetDecodeError(error, LoadError::Reason::UnsupportedFormat,
                       QStringLiteral("a still JPEG XL image"));
        return nullptr;
    }
    if (options.max_pixels > 0 && qint64(basic.xsize) * basic.ysize > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(basic.xsize).arg(basic.ysize));
        return nullptr;
    }
    qint64 largest = 0;
    if (IsRefused(data, basic, options.max_pixels, &largest, error)) {
        return nullptr;
    }
    budget->SetLimit(JxlMemoryLimit(std::max(qint64(basic.xsize) * basic.ysize, largest),
                                    options.threads, options.max_pixels));
    DecodedImage colors;
    if (JxlDecoderProcessInput(decoder.get()) != JXL_DEC_COLOR_ENCODING) {
        SetDecodeError(error, LoadError::Reason::Corrupt,
                       QStringLiteral("no colour encoding before the frames"));
        return nullptr;
    }
    ReadColors(decoder.get(), basic, &colors);
    return std::make_unique<JxlFrames>(data, std::move(budget), std::move(decoder),
                                       std::move(runner), basic, colors,
                                       CountFrames(data, basic.animation));
}

}  // namespace tsuzuku
