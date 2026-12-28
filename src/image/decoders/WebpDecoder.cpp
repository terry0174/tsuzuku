#include "image/decoders/WebpDecoder.h"

#include <QColor>
#include <QScopeGuard>
#include <QSysInfo>

#include <algorithm>
#include <cstring>

#include <webp/decode.h>
#include <webp/demux.h>

#include "diagnostics/LibraryVersions.h"

namespace tsuzuku {

namespace {

// libwebp's animation decoder works out places in the canvas in int: an
// animation's canvas at most 2^29 pixels, whatever the pixel limit (docs/
// milestones/M31-bug-fixes.md).
constexpr qint64 kMaxAnimationPixels = qint64(1) << 29;

bool IsAnimationTooLarge(const WebPBitstreamFeatures& features, DecodeError* error)
{
    if (qint64(features.width) * features.height <= kMaxAnimationPixels) {
        return false;
    }
    SetDecodeError(
        error, LoadError::Reason::TooLarge,
        QStringLiteral("an animation of %1 x %2 pixels").arg(features.width).arg(features.height));
    return true;
}

const uint8_t* Bytes(QByteArrayView data)
{
    return reinterpret_cast<const uint8_t*>(data.data());
}

QString StatusText(VP8StatusCode status)
{
    switch (status) {
        case VP8_STATUS_OK:
            return QStringLiteral("no error");
        case VP8_STATUS_OUT_OF_MEMORY:
            return QStringLiteral("out of memory");
        case VP8_STATUS_INVALID_PARAM:
            return QStringLiteral("invalid parameter");
        case VP8_STATUS_BITSTREAM_ERROR:
            return QStringLiteral("bitstream error");
        case VP8_STATUS_UNSUPPORTED_FEATURE:
            return QStringLiteral("unsupported feature");
        case VP8_STATUS_SUSPENDED:
            return QStringLiteral("the data ends early");
        case VP8_STATUS_USER_ABORT:
            return QStringLiteral("aborted");
        case VP8_STATUS_NOT_ENOUGH_DATA:
            return QStringLiteral("not enough data");
    }
    return QStringLiteral("unknown error");
}

LoadError::Reason ReasonFor(VP8StatusCode status)
{
    if (status == VP8_STATUS_OUT_OF_MEMORY) {
        return LoadError::Reason::OutOfMemory;
    }
    if (status == VP8_STATUS_UNSUPPORTED_FEATURE) {
        return LoadError::Reason::UnsupportedFormat;
    }
    return LoadError::Reason::Corrupt;
}

// Premultiplied BGRA is QImage's Format_ARGB32_Premultiplied on little-endian
// machines; premultiplied ARGB on big-endian ones.
WEBP_CSP_MODE PremultipliedMode()
{
    return QSysInfo::ByteOrder == QSysInfo::LittleEndian ? MODE_bgrA : MODE_Argb;
}

// The ICC profile of the file demuxer read, if any.
QByteArray IccProfileOf(WebPDemuxer* demuxer)
{
    WebPChunkIterator chunk;
    if (demuxer == nullptr || !WebPDemuxGetChunk(demuxer, "ICCP", 1, &chunk)) {
        return {};
    }
    QByteArray profile(reinterpret_cast<const char*>(chunk.chunk.bytes),
                       static_cast<qsizetype>(chunk.chunk.size));
    WebPDemuxReleaseChunkIterator(&chunk);
    return profile;
}

// The demuxer for the chunks around the image: ICC profile, frame count. It
// also reads a file cut short (WebPDemuxPartial), whose profile, before the
// image, is then still there.
struct Demuxer {
    explicit Demuxer(QByteArrayView data)
    {
        const WebPData webp{Bytes(data), static_cast<size_t>(data.size())};
        WebPDemuxState state = WEBP_DEMUX_PARSE_ERROR;
        demuxer = WebPDemuxPartial(&webp, &state);
    }
    ~Demuxer() { WebPDemuxDelete(demuxer); }
    Demuxer(const Demuxer&) = delete;
    Demuxer& operator=(const Demuxer&) = delete;

    QByteArray IccProfile() const { return IccProfileOf(demuxer); }

    int FrameCount() const
    {
        return demuxer == nullptr ? 1
                                  : static_cast<int>(WebPDemuxGetI(demuxer, WEBP_FF_FRAME_COUNT));
    }

    // How long each frame of an animation is shown, in milliseconds, as the
    // file says (libwebp's animation decoder adds them up the same way).
    QList<int> Durations() const
    {
        QList<int> durations;
        WebPIterator frame;
        if (demuxer != nullptr && WebPDemuxGetFrame(demuxer, 1, &frame)) {
            do {
                durations << frame.duration;
            } while (WebPDemuxNextFrame(&frame));
            WebPDemuxReleaseIterator(&frame);
        }
        return durations;
    }

    WebPDemuxer* demuxer = nullptr;
};

std::optional<DecodedImage> DecodeFirstFrame(QByteArrayView data, const DecodeOptions& options,
                                             DecodeError* error)
{
    const WebPData webp{Bytes(data), static_cast<size_t>(data.size())};
    WebPAnimDecoderOptions decoder_options;
    if (!WebPAnimDecoderOptionsInit(&decoder_options)) {
        SetDecodeError(error, LoadError::Reason::Other,
                       QStringLiteral("cannot initialize libwebp"));
        return std::nullopt;
    }
    decoder_options.color_mode = PremultipliedMode();
    decoder_options.use_threads = 0;
    WebPAnimDecoder* decoder = WebPAnimDecoderNew(&webp, &decoder_options);
    if (decoder == nullptr) {
        SetDecodeError(error, LoadError::Reason::Corrupt, QStringLiteral("invalid animation"));
        return std::nullopt;
    }
    std::optional<DecodedImage> result;
    WebPAnimInfo info;
    uint8_t* canvas = nullptr;
    int timestamp = 0;
    if (!WebPAnimDecoderGetInfo(decoder, &info)) {
        SetDecodeError(error, LoadError::Reason::Corrupt, QStringLiteral("invalid animation"));
    } else if (options.max_pixels > 0 &&
               qint64(info.canvas_width) * info.canvas_height > options.max_pixels) {
        SetDecodeError(
            error, LoadError::Reason::TooLarge,
            QStringLiteral("%1 x %2 pixels").arg(info.canvas_width).arg(info.canvas_height));
    } else if (!WebPAnimDecoderGetNext(decoder, &canvas, &timestamp)) {
        SetDecodeError(error, LoadError::Reason::Corrupt,
                       QStringLiteral("cannot decode the first frame"));
    } else {
        const auto width = static_cast<int>(info.canvas_width);
        const auto height = static_cast<int>(info.canvas_height);
        QImage image(width, height, QImage::Format_ARGB32_Premultiplied);
        if (image.isNull()) {
            SetDecodeError(error, LoadError::Reason::OutOfMemory,
                           QStringLiteral("cannot allocate the canvas"));
        } else {
            for (int y = 0; y < height; ++y) {
                std::memcpy(image.scanLine(y), canvas + qsizetype(y) * width * 4,
                            static_cast<size_t>(width) * 4);
            }
            DecodedImage decoded;
            decoded.image = image;
            // The others: AnimationDecoder (M12). Some tools write
            // animations of one frame.
            decoded.frame_count = std::max(static_cast<int>(info.frame_count), 1);
            if (decoded.frame_count > 1) {
                decoded.plays = static_cast<int>(info.loop_count);
                if (decoded.frame_count <= WebpDecoder::kMaxFramesScanned) {
                    decoded.delays_ms = Demuxer(data).Durations();
                }
            }
            result = decoded;
        }
    }
    WebPAnimDecoderDelete(decoder);
    return result;
}

// Whether libwebp's animation decoder draws every frame of demuxer on a
// transparent canvas, without the frame before: its key frames (IsKeyFrame()
// in libwebp's anim_decode.c). The first; one covering the canvas, opaque or
// replacing what is there; one after a key frame cleared to transparent
// (docs/milestones/M12-animation.md, 同時解碼). Not looked at beyond
// WebpDecoder::kMaxFramesScanned: taken as not.
bool AllKeyFrames(WebPDemuxer* demuxer)
{
    WebPIterator frame;
    if (demuxer == nullptr ||
        WebPDemuxGetI(demuxer, WEBP_FF_FRAME_COUNT) >
            static_cast<uint32_t>(WebpDecoder::kMaxFramesScanned) ||
        !WebPDemuxGetFrame(demuxer, 1, &frame)) {
        return false;
    }
    const auto width = static_cast<int>(WebPDemuxGetI(demuxer, WEBP_FF_CANVAS_WIDTH));
    const auto height = static_cast<int>(WebPDemuxGetI(demuxer, WEBP_FF_CANVAS_HEIGHT));
    bool all = true;
    WebPMuxAnimDispose before = WEBP_MUX_DISPOSE_NONE;  // of the frame before
    do {
        const bool whole = frame.width == width && frame.height == height;
        const bool key =
            frame.frame_num == 1 ||
            ((frame.has_alpha == 0 || frame.blend_method == WEBP_MUX_NO_BLEND) && whole) ||
            before == WEBP_MUX_DISPOSE_BACKGROUND;  // the frames before are key frames
        if (!key) {
            all = false;
            break;
        }
        before = frame.dispose_method;
    } while (WebPDemuxNextFrame(&frame));
    WebPDemuxReleaseIterator(&frame);
    return all;
}

// The frames of an animated WebP file as libwebp's animation decoder
// composes them on the canvas (blending, disposal), premultiplied as QImage
// has them. The canvas is allocated when it is created. demuxer, of the whole
// file, which it owns, gives the profile; when every frame is a key frame,
// each can also be decoded on its own with it (DecodeAt()), else it goes.
class WebpFrames : public FrameReader {
public:
    WebpFrames(WebPAnimDecoder* decoder, const WebPAnimInfo& info, WebPDemuxer* demuxer)
        : decoder_(decoder),
          info_(info),
          icc_profile_(IccProfileOf(demuxer)),
          demuxer_(demuxer),
          independent_(AllKeyFrames(demuxer))
    {
        if (!independent_) {
            WebPDemuxDelete(demuxer_);  // not needed (code review)
            demuxer_ = nullptr;
        }
    }
    ~WebpFrames() override
    {
        WebPAnimDecoderDelete(decoder_);
        WebPDemuxDelete(demuxer_);
    }
    WebpFrames(const WebpFrames&) = delete;
    WebpFrames& operator=(const WebpFrames&) = delete;

    int GetFrameCount() const override { return static_cast<int>(info_.frame_count); }
    int GetPlays() const override { return static_cast<int>(info_.loop_count); }

    std::optional<DecodedFrame> Next(DecodeError* error) override
    {
        if (!WebPAnimDecoderHasMoreFrames(decoder_)) {
            return std::nullopt;
        }
        uint8_t* canvas = nullptr;
        int timestamp = 0;  // when the frame ends, in milliseconds from the start
        if (!WebPAnimDecoderGetNext(decoder_, &canvas, &timestamp)) {
            SetDecodeError(error, LoadError::Reason::Corrupt,
                           QStringLiteral("cannot decode frame %1").arg(index_ + 1));
            return std::nullopt;
        }
        const auto width = static_cast<int>(info_.canvas_width);
        const auto height = static_cast<int>(info_.canvas_height);
        DecodedFrame frame;
        frame.image.image = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
        if (frame.image.image.isNull()) {
            SetDecodeError(error, LoadError::Reason::OutOfMemory,
                           QStringLiteral("cannot allocate frame %1").arg(index_ + 1));
            return std::nullopt;
        }
        for (int y = 0; y < height; ++y) {
            std::memcpy(frame.image.image.scanLine(y), canvas + qsizetype(y) * width * 4,
                        static_cast<size_t>(width) * 4);
        }
        frame.image.icc_profile = icc_profile_;
        frame.delay_ms = std::max(timestamp - end_, 0);
        end_ = timestamp;
        ++index_;
        return frame;
    }

    bool Rewind(DecodeError* error) override
    {
        Q_UNUSED(error);
        WebPAnimDecoderReset(decoder_);
        end_ = 0;
        index_ = 0;
        return true;
    }

    bool HasIndependentFrames() const override { return independent_; }

    std::optional<DecodedFrame> DecodeAt(int index, DecodeError* error) const override
    {
        if (!independent_) {
            return FrameReader::DecodeAt(index, error);
        }
        // The demuxer only reads its data: any number of threads at once.
        // (Frame 0 would be the last.)
        WebPIterator at;
        if (index < 0 || !WebPDemuxGetFrame(demuxer_, index + 1, &at)) {
            SetDecodeError(error, LoadError::Reason::Other,
                           QStringLiteral("there is no frame %1").arg(index + 1));
            return std::nullopt;
        }
        const auto release = qScopeGuard([&at] { WebPDemuxReleaseIterator(&at); });
        const auto width = static_cast<int>(info_.canvas_width);
        const auto height = static_cast<int>(info_.canvas_height);
        DecodedFrame frame;
        QImage& canvas = frame.image.image;
        canvas = QImage(width, height, QImage::Format_ARGB32_Premultiplied);
        if (canvas.isNull()) {
            SetDecodeError(error, LoadError::Reason::OutOfMemory,
                           QStringLiteral("cannot allocate frame %1").arg(index + 1));
            return std::nullopt;
        }
        // As the animation decoder draws a key frame: on a transparent canvas,
        // in its area, with the same options.
        if (at.width != width || at.height != height) {
            canvas.fill(Qt::transparent);
        }
        WebPDecoderConfig config;
        if (!WebPInitDecoderConfig(&config)) {
            SetDecodeError(error, LoadError::Reason::Other,
                           QStringLiteral("cannot initialize libwebp"));
            return std::nullopt;
        }
        config.output.colorspace = PremultipliedMode();
        config.output.is_external_memory = 1;
        config.options.use_threads = 0;
        WebPRGBABuffer& rgba = config.output.u.RGBA;
        rgba.stride = static_cast<int>(canvas.bytesPerLine());
        rgba.rgba = canvas.bits() + qsizetype(at.y_offset) * canvas.bytesPerLine() +
                    qsizetype(at.x_offset) * 4;
        rgba.size = static_cast<size_t>(rgba.stride) * static_cast<size_t>(at.height);
        const VP8StatusCode status = WebPDecode(at.fragment.bytes, at.fragment.size, &config);
        WebPFreeDecBuffer(&config.output);  // nothing of its own with external memory
        if (status != VP8_STATUS_OK) {
            SetDecodeError(error, ReasonFor(status),
                           QStringLiteral("cannot decode frame %1: %2")
                               .arg(index + 1)
                               .arg(StatusText(status)));
            return std::nullopt;
        }
        frame.image.icc_profile = icc_profile_;
        frame.delay_ms = at.duration;
        return frame;
    }

private:
    WebPAnimDecoder* decoder_;
    WebPAnimInfo info_;
    QByteArray icc_profile_;
    WebPDemuxer* demuxer_;  // for DecodeAt(): null when the frames are not independent
    bool independent_;
    int end_ = 0;    // when the frame before ended
    int index_ = 0;  // of the next frame
};

}  // namespace

QString WebpDecoder::GetName() const
{
    return QStringLiteral("libwebp ") + LibwebpVersion();
}

std::optional<ImageInfo> WebpDecoder::ReadInfo(QByteArrayView data, DecodeError* error) const
{
    WebPBitstreamFeatures features;
    const VP8StatusCode status =
        WebPGetFeatures(Bytes(data), static_cast<size_t>(data.size()), &features);
    if (status != VP8_STATUS_OK) {
        SetDecodeError(error, ReasonFor(status), StatusText(status));
        return std::nullopt;
    }
    ImageInfo info;
    info.size = QSize(features.width, features.height);
    info.frame_count = features.has_animation ? Demuxer(data).FrameCount() : 1;
    info.animated = features.has_animation != 0;
    return info;
}

std::unique_ptr<FrameReader> WebpDecoder::OpenFrames(QByteArrayView data,
                                                     const DecodeOptions& options,
                                                     DecodeError* error) const
{
    WebPBitstreamFeatures features;
    const VP8StatusCode status =
        WebPGetFeatures(Bytes(data), static_cast<size_t>(data.size()), &features);
    if (status != VP8_STATUS_OK) {
        SetDecodeError(error, ReasonFor(status), StatusText(status));
        return nullptr;
    }
    if (!features.has_animation) {
        SetDecodeError(error, LoadError::Reason::UnsupportedFormat,
                       QStringLiteral("a still WebP image"));
        return nullptr;
    }
    // libwebp's animation decoder allocates the canvas at once: checked first.
    if (options.max_pixels > 0 && qint64(features.width) * features.height > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(features.width).arg(features.height));
        return nullptr;
    }
    if (IsAnimationTooLarge(features, error)) {
        return nullptr;
    }
    WebPAnimDecoderOptions decoder_options;
    if (!WebPAnimDecoderOptionsInit(&decoder_options)) {
        SetDecodeError(error, LoadError::Reason::Other,
                       QStringLiteral("cannot initialize libwebp"));
        return nullptr;
    }
    decoder_options.color_mode = PremultipliedMode();
    decoder_options.use_threads = 0;
    const WebPData webp{Bytes(data), static_cast<size_t>(data.size())};
    WebPAnimDecoder* decoder = WebPAnimDecoderNew(&webp, &decoder_options);
    WebPAnimInfo info;
    if (decoder == nullptr || !WebPAnimDecoderGetInfo(decoder, &info)) {
        WebPAnimDecoderDelete(decoder);
        SetDecodeError(error, LoadError::Reason::Corrupt, QStringLiteral("invalid animation"));
        return nullptr;
    }
    // The animation decoder read the whole file: so does this demuxer.
    return std::make_unique<WebpFrames>(decoder, info, WebPDemux(&webp));
}

QSize WebpDecoder::DecodedSize(QByteArrayView data, const ImageInfo& info,
                               const DecodeOptions& options) const
{
    Q_UNUSED(data);
    if (!options.target_size || info.animated || info.frame_count > 1) {
        return info.size;
    }
    return FitWithin(info.size, *options.target_size);
}

qint64 WebpDecoder::DecodeMemory(QByteArrayView data, const ImageInfo& info,
                                 const DecodeOptions& options) const
{
    const QSize decoded = DecodedSize(data, info, options);
    const qint64 image = ImageBytes(decoded);
    if (info.animated || info.frame_count > 1) {
        return 2 * image;
    }
    if (decoded == info.size) {
        return image;  // whole: what libwebp keeps is no more than the copy made after
    }
    // Smaller: libwebp keeps a lossless image's pixels (VP8L), and a lossy
    // one's alpha plane, whole whatever it decodes to (M31.5, IMD-05).
    WebPBitstreamFeatures features;
    if (WebPGetFeatures(Bytes(data), static_cast<size_t>(data.size()), &features) !=
        VP8_STATUS_OK) {
        return image;
    }
    const qint64 pixels = qint64(info.size.width()) * info.size.height();
    if (features.format == 2) {
        return image + 4 * pixels;
    }
    return features.has_alpha ? image + pixels : image;
}

std::optional<DecodedImage> WebpDecoder::Decode(QByteArrayView data, const DecodeOptions& options,
                                                DecodeError* error) const
{
    WebPBitstreamFeatures features;
    const VP8StatusCode status =
        WebPGetFeatures(Bytes(data), static_cast<size_t>(data.size()), &features);
    if (status != VP8_STATUS_OK) {
        SetDecodeError(error, ReasonFor(status), StatusText(status));
        return std::nullopt;
    }
    // For an animation, the size is the canvas of the VP8X chunk, which
    // libwebp's animation decoder allocates as a whole at once: check first.
    if (options.max_pixels > 0 && qint64(features.width) * features.height > options.max_pixels) {
        SetDecodeError(error, LoadError::Reason::TooLarge,
                       QStringLiteral("%1 x %2 pixels").arg(features.width).arg(features.height));
        return std::nullopt;
    }
    if (features.has_animation && IsAnimationTooLarge(features, error)) {
        return std::nullopt;
    }
    if (features.has_animation) {
        std::optional<DecodedImage> decoded = DecodeFirstFrame(data, options, error);
        if (decoded) {
            decoded->icc_profile = Demuxer(data).IccProfile();
        }
        return decoded;
    }
    // For a thumbnail, libwebp scales while decoding, straight to the fitted
    // size (the animation decoder above cannot).
    const QSize stored(features.width, features.height);
    const QSize size = options.target_size ? FitWithin(stored, *options.target_size) : stored;
    QImage image(size, QImage::Format_ARGB32_Premultiplied);
    if (image.isNull()) {
        SetDecodeError(
            error, LoadError::Reason::OutOfMemory,
            QStringLiteral("cannot allocate %1 x %2 pixels").arg(size.width()).arg(size.height()));
        return std::nullopt;
    }
    // Rows a file cut short does not reach: transparent, or opaque grey (as
    // PNG) without alpha, so that the Format_RGB32 image below stays opaque.
    image.fill(features.has_alpha ? QColor(Qt::transparent) : QColor(128, 128, 128));
    WebPDecoderConfig config;
    if (!WebPInitDecoderConfig(&config)) {
        SetDecodeError(error, LoadError::Reason::Other,
                       QStringLiteral("libwebp does not match its headers"));
        return std::nullopt;
    }
    config.output.colorspace = PremultipliedMode();
    config.output.is_external_memory = 1;
    config.output.u.RGBA.rgba = image.bits();
    config.output.u.RGBA.stride = static_cast<int>(image.bytesPerLine());
    config.output.u.RGBA.size = static_cast<size_t>(image.sizeInBytes());
    if (size != stored) {
        config.options.use_scaling = 1;
        config.options.scaled_width = size.width();
        config.options.scaled_height = size.height();
    }
    // Decoded incrementally, straight into the image: a file cut short still
    // gives the rows before the cut. config outlives the decoder, which keeps
    // a reference to it.
    WebPIDecoder* decoder = WebPIDecode(nullptr, 0, &config);
    if (decoder == nullptr) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot start the decoder"));
        return std::nullopt;
    }
    const VP8StatusCode update =
        WebPIUpdate(decoder, Bytes(data), static_cast<size_t>(data.size()));
    int last_y = 0;
    const bool has_rows = WebPIDecGetRGB(decoder, &last_y, nullptr, nullptr, nullptr) != nullptr;
    WebPIDelete(decoder);

    DecodedImage decoded;
    if (update == VP8_STATUS_SUSPENDED && has_rows && last_y > 0) {
        decoded.warnings
            << QStringLiteral("truncated after %1 of %2 rows").arg(last_y).arg(size.height());
    } else if (update != VP8_STATUS_OK) {
        SetDecodeError(error, ReasonFor(update), StatusText(update));
        return std::nullopt;
    }
    // Without alpha every pixel is opaque: the same bytes as Format_RGB32.
    if (!features.has_alpha && !image.reinterpretAsFormat(QImage::Format_RGB32)) {
        image = image.convertToFormat(QImage::Format_RGB32);
    }
    decoded.image = image;
    decoded.icc_profile = Demuxer(data).IccProfile();
    return decoded;
}

}  // namespace tsuzuku
