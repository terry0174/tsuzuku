// A decoder, chosen by TSUZUKU_FUZZ_FORMAT (an ImageFormat value), with what
// ImageLoader does after it: the colour conversion and the orientation; then
// the same input decoded for a thumbnail; then the frames of an animation, as
// AnimationDecoder reads them (M12), also each on its own where it can.

#include <cstdlib>
#include <memory>
#include <optional>
#include <utility>

#include "FuzzSupport.h"
#include "image/ColorManagement.h"
#include "image/Decoders.h"
#include "image/Orientation.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    using namespace tsuzuku;
    const QByteArrayView input = FuzzInput(data, size);
    const ImageDecoder* decoder = FindDecoder(ImageFormat::TSUZUKU_FUZZ_FORMAT, nullptr);
    DecodeError error;
    decoder->ReadInfo(input, &error);
    // A small limit keeps each input fast; checking it is part of the test.
    std::optional<DecodedImage> decoded =
        decoder->Decode(input, DecodeOptions{4'000'000, std::nullopt}, &error);
    if (decoded) {
        const ColorConversion colors = ConvertToSrgb(
            std::move(decoded->image), decoded->icc_profile, decoded->declared_color_space);
        ApplyOrientation(colors.image, decoded->orientation);
    }
    // Decoders that can decode smaller (JPEG, WebP) do for a thumbnail. The
    // box varies with the input, so that every scaling factor is reached.
    const int side = 1 + (size > 0 ? data[size - 1] : 0);
    decoder->Decode(input, DecodeOptions{4'000'000, QSize(side, side)}, &error);
    // The frames of an animation (GIF, WebP, AVIF, JPEG XL; the other formats
    // have none): a few, converted as the first is, then the first again.
    if (std::unique_ptr<FrameReader> frames =
            decoder->OpenFrames(input, DecodeOptions{4'000'000, std::nullopt}, &error)) {
        frames->GetFrameCount();
        frames->GetPlays();
        for (int i = 0; i < 32; ++i) {
            std::optional<DecodedFrame> frame = frames->Next(&error);
            if (!frame) {
                break;
            }
            const ColorConversion colors =
                ConvertToSrgb(std::move(frame->image.image), frame->image.icc_profile,
                              frame->image.declared_color_space);
            ApplyOrientation(colors.image, frame->image.orientation);
        }
        if (frames->Rewind(&error)) {
            frames->Next(&error);
        }
        // Frames that can be decoded on their own (WebP of whole frames,
        // docs/milestones/M12-animation.md, 同時解碼): a few, each as Next()
        // gives it there, else the rule for which ones can is wrong; and
        // frames that are not there.
        if (frames->HasIndependentFrames() && frames->Rewind(&error)) {
            for (int i = 0; i < 8; ++i) {
                const std::optional<DecodedFrame> in_order = frames->Next(&error);
                const std::optional<DecodedFrame> alone = frames->DecodeAt(i, &error);
                if (in_order.has_value() != alone.has_value() ||
                    (in_order && in_order->image.image != alone->image.image)) {
                    std::abort();
                }
                if (!in_order) {
                    break;
                }
            }
            frames->DecodeAt(-1, &error);
            frames->DecodeAt(frames->GetFrameCount(), &error);
        }
    }
    return 0;
}
