#include "image/AnimationDecoder.h"

#include <QColorSpace>

#include <utility>

#include "image/ColorManagement.h"
#include "image/Decoders.h"
#include "image/FormatSniffer.h"
#include "image/Orientation.h"

namespace tsuzuku {

AnimationDecoder::AnimationDecoder(QByteArray data) : data_(std::move(data)) {}

AnimationDecoder::~AnimationDecoder() = default;

std::atomic<AnimationDecoder::ReaderWrapper> AnimationDecoder::reader_wrapper_{nullptr};

std::unique_ptr<AnimationDecoder> AnimationDecoder::Open(QByteArray data, qint64 max_pixels,
                                                         int threads, DecodeError* error)
{
    const ImageDecoder* decoder = FindDecoder(SniffFormat(data), error);
    if (decoder == nullptr) {
        return nullptr;
    }
    std::unique_ptr<AnimationDecoder> animation(new AnimationDecoder(std::move(data)));
    animation->reader_ = decoder->OpenFrames(
        animation->data_, DecodeOptions{max_pixels, std::nullopt, threads}, error);
    if (!animation->reader_) {
        return nullptr;
    }
    if (const ReaderWrapper wrapper = reader_wrapper_.load()) {
        animation->reader_ = wrapper(std::move(animation->reader_));
    }
    return animation;
}

void AnimationDecoder::SetReaderWrapper(ReaderWrapper wrapper)
{
    reader_wrapper_ = wrapper;
}

int AnimationDecoder::GetFrameCount() const
{
    return reader_->GetFrameCount();
}

int AnimationDecoder::GetPlays() const
{
    return reader_->GetPlays();
}

std::optional<AnimationFrame> AnimationDecoder::Next(DecodeError* error)
{
    std::optional<DecodedFrame> decoded = reader_->Next(error);
    if (!decoded) {
        return std::nullopt;
    }
    return Prepare(std::move(*decoded), error);
}

bool AnimationDecoder::Rewind(DecodeError* error)
{
    return reader_->Rewind(error);
}

bool AnimationDecoder::HasIndependentFrames() const
{
    return reader_->HasIndependentFrames();
}

std::optional<AnimationFrame> AnimationDecoder::DecodeAt(int index, DecodeError* error) const
{
    std::optional<DecodedFrame> decoded = reader_->DecodeAt(index, error);
    if (!decoded) {
        return std::nullopt;
    }
    return Prepare(std::move(*decoded), error);
}

int AnimationDecoder::GetColorSpaceResolutions() const
{
    const std::lock_guard lock(colors_mutex_);
    return resolutions_;
}

SourceColorSpace AnimationDecoder::ColorSpaceOf(const DecodedImage& image) const
{
    const std::lock_guard lock(colors_mutex_);
    if (!colors_ || colors_->icc_profile != image.icc_profile ||
        colors_->declared != image.declared_color_space) {
        colors_ = Colors{image.icc_profile, image.declared_color_space,
                         ResolveColorSpace(image.icc_profile, image.declared_color_space)};
        ++resolutions_;
    }
    return colors_->source;
}

std::optional<AnimationFrame> AnimationDecoder::Prepare(DecodedFrame decoded,
                                                        DecodeError* error) const
{
    // As ImageLoader does with the first frame: to sRGB, then upright. The
    // profile is the file's, the same for every frame: parsed once.
    QImage image = std::move(decoded.image.image);
    if (decoded.image.srgb) {
        image.setColorSpace(QColorSpace::SRgb);
    } else {
        image = ConvertToSrgb(std::move(image), ColorSpaceOf(decoded.image)).image;
    }
    AnimationFrame frame;
    frame.image = image.isNull() ? image : ApplyOrientation(image, decoded.image.orientation);
    frame.delay_ms = decoded.delay_ms;
    if (frame.image.isNull()) {
        SetDecodeError(error, LoadError::Reason::OutOfMemory,
                       QStringLiteral("cannot convert a frame"));
        return std::nullopt;
    }
    return frame;
}

}  // namespace tsuzuku
