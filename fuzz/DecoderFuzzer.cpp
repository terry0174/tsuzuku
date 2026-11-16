// A decoder, chosen by TSUZUKU_FUZZ_FORMAT (an ImageFormat value), with what
// ImageLoader does after it: the colour conversion and the orientation.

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
    return 0;
}
