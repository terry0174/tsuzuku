#pragma once

#include <QByteArray>
#include <QImage>

#include <memory>
#include <optional>

#include "image/ImageDecoder.h"

namespace tsuzuku {

// A frame of an animation ready to show: the whole canvas, upright and in
// sRGB as ImageLoader gives the first frame (Format_RGB32 or
// Format_ARGB32_Premultiplied), and how long it is shown as the file says.
struct AnimationFrame {
    QImage image;
    int delay_ms = 0;
};

// Decodes the frames of an animation one after another (docs/milestones/
// M12-animation.md, 解碼影格): GIF with Qt, WebP with libwebp, AVIF image
// sequences with libavif, JPEG XL with libjxl. The library composes each
// frame (GIF's disposal, WebP's blending); it is converted to sRGB and turned
// upright as the first frame is (ImageLoader). Keeps the file's data. Use it
// from one thread at a time, any thread.
class AnimationDecoder {
public:
    // Opens data, the whole file: nothing, with error filled, when its format
    // has no animations, it cannot be read as one, or its canvas has more
    // pixels than max_pixels (TooLarge). AVIF and JPEG XL decode with up to
    // threads threads.
    static std::unique_ptr<AnimationDecoder> Open(QByteArray data, qint64 max_pixels, int threads,
                                                  DecodeError* error);

    ~AnimationDecoder();
    AnimationDecoder(const AnimationDecoder&) = delete;
    AnimationDecoder& operator=(const AnimationDecoder&) = delete;

    // The frames it gives: of a GIF cut short, those before the cut.
    int GetFrameCount() const;
    // How many times the animation plays as the file says; 0 for forever.
    int GetPlays() const;

    // The next frame; nothing after the last, with error untouched, or when
    // it cannot be decoded, with error filled (a file cut short, damage).
    std::optional<AnimationFrame> Next(DecodeError* error);
    // Back to before the first frame.
    bool Rewind(DecodeError* error);

private:
    explicit AnimationDecoder(QByteArray data);

    QByteArray data_;                      // the file, which reader_ reads
    std::unique_ptr<FrameReader> reader_;  // declared after data_: goes first
};

}  // namespace tsuzuku
