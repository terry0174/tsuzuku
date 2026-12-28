#pragma once

#include <QByteArray>
#include <QImage>

#include <atomic>
#include <memory>
#include <mutex>
#include <optional>

#include "image/ColorManagement.h"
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
// upright as the first frame is (ImageLoader). Keeps the file's data. Use
// Next() and Rewind() from one thread at a time, any thread; DecodeAt() from
// any number at once (同時解碼).
class AnimationDecoder {
public:
    // Opens data, the whole file: nothing, with error filled, when its format
    // has no animations, it cannot be read as one, or its canvas has more
    // pixels than max_pixels (TooLarge). AVIF and JPEG XL decode with up to
    // threads threads.
    static std::unique_ptr<AnimationDecoder> Open(QByteArray data, qint64 max_pixels, int threads,
                                                  DecodeError* error);

    // How the frames are read: as the decoder reads them, unless replaced.
    // Tests replace it with one that wraps the decoder's reader, to fail a
    // frame as running out of memory does (M31.5, IMP-01); set it before
    // animations open, nullptr to read as the decoders do again.
    using ReaderWrapper = std::unique_ptr<FrameReader> (*)(std::unique_ptr<FrameReader> reader);
    static void SetReaderWrapper(ReaderWrapper wrapper);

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

    // Whether every frame can be decoded on its own (WebP whose frames are
    // all whole pictures, docs/milestones/M12-animation.md, 同時解碼): then
    // DecodeAt() gives any of them.
    bool HasIndependentFrames() const;
    // Frame index (from 0) on its own, as Next() gives it there; nothing,
    // with error filled, when the frames are not independent, there is no
    // such frame, or it cannot be decoded. From any number of threads at
    // once, also while another uses Next().
    std::optional<AnimationFrame> DecodeAt(int index, DecodeError* error) const;

    // How many times the colour space of the frames was resolved from their
    // ICC profile (tests): once for an animation, whose frames share their
    // file's (docs/milestones/M17-rar-7z.md, M12-R5).
    int GetColorSpaceResolutions() const;

private:
    explicit AnimationDecoder(QByteArray data);
    // A frame as decoded, converted and turned upright as ImageLoader does
    // with the first.
    std::optional<AnimationFrame> Prepare(DecodedFrame decoded, DecodeError* error) const;
    // The colour space of image: resolved for the first frame, and kept
    // while the frames have the same profile and declared colour space.
    SourceColorSpace ColorSpaceOf(const DecodedImage& image) const;

    static std::atomic<ReaderWrapper> reader_wrapper_;

    QByteArray data_;                      // the file, which reader_ reads
    std::unique_ptr<FrameReader> reader_;  // declared after data_: goes first
    // ColorSpaceOf()'s, from any thread (DecodeAt()).
    struct Colors {
        QByteArray icc_profile;
        QColorSpace declared;
        SourceColorSpace source;
    };
    mutable std::mutex colors_mutex_;
    mutable std::optional<Colors> colors_;
    mutable int resolutions_ = 0;
};

}  // namespace tsuzuku
