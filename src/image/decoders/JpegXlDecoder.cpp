#include "image/decoders/JpegXlDecoder.h"

#include <QColor>

#include <algorithm>

#include <jxl/decode.h>
#include <jxl/decode_cxx.h>
#include <jxl/thread_parallel_runner.h>
#include <jxl/thread_parallel_runner_cxx.h>

#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

// A decoder with the whole file as its input. The input is not closed, so a
// truncated file stops with JXL_DEC_NEED_MORE_INPUT, after which what was
// decoded can still be flushed. Without a parallel runner, on the thread
// that decodes (Decode() adds one for several threads).
JxlDecoderPtr MakeDecoder(QByteArrayView data, int events, bool keep_orientation)
{
    JxlDecoderPtr decoder = JxlDecoderMake(nullptr);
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

// The frames of an animation, counted from their headers: libjxl skips their
// pixels when no image is asked for. A damaged file counts the frames before
// the damage.
int CountFrames(QByteArrayView data)
{
    const JxlDecoderPtr decoder = MakeDecoder(data, JXL_DEC_FRAME, true);
    int frames = 0;
    while (decoder && JxlDecoderProcessInput(decoder.get()) == JXL_DEC_FRAME) {
        ++frames;
    }
    return std::max(frames, 1);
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

}  // namespace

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
    info.frame_count = basic.have_animation != JXL_FALSE ? CountFrames(data) : 1;
    return info;
}

std::optional<DecodedImage> JpegXlDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                                  DecodeError* error) const
{
    // libjxl turns the image upright: the basic information has the upright size.
    const JxlDecoderPtr decoder =
        MakeDecoder(data, JXL_DEC_BASIC_INFO | JXL_DEC_COLOR_ENCODING | JXL_DEC_FULL_IMAGE, false);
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
                SetDecodeError(error, LoadError::Reason::Corrupt,
                               QStringLiteral("invalid or unsupported JPEG XL data"));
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
        decoded.frame_count = CountFrames(data);
        if (decoded.frame_count > 1) {
            decoded.warnings << QStringLiteral("animation of %1 frames: showing the first frame")
                                    .arg(decoded.frame_count);
        }
    }
    return decoded;
}

}  // namespace tsuzuku
