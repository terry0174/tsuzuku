#pragma once

#include "image/FormatSniffer.h"
#include "image/ImageDecoder.h"

namespace tsuzuku {

// The decoder of a format (docs/milestones/M4-image-decoding.md, 各格式): one
// instance shared by all threads, as decoders keep no state. Nothing, with the
// reason in error, for the formats this version does not decode: HEIC
// (UnsupportedFormat, saying so) and unknown data (UnknownFormat).
const ImageDecoder* FindDecoder(ImageFormat format, DecodeError* error);

}  // namespace tsuzuku
