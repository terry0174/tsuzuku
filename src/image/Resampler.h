#pragma once

#include <QImage>
#include <QRect>
#include <QSize>

#include "core/Interpolation.h"

namespace tsuzuku {

// Scales the preview mode's pages with their interpolation (docs/milestones/
// M11-interpolation.md, 五種選項): Qt for nearest neighbour and bilinear (Qt's
// smooth scaling, which averages the area when shrinking), stb_image_resize2
// for bicubic (Catmull-Rom) and Lanczos (3 lobes); Auto is bilinear when
// shrinking and bicubic when enlarging. The sRGB values are computed as they
// are, not in linear light, as Qt does.
//
// The images come in the display formats of the decoded images, Format_RGB32
// and Format_ARGB32_Premultiplied (ColorManagement); others are converted to
// them first. The results have that format and the image's colour space.
//
// stb_image_resize2 splits a large scaling into parts computed at once (效能):
// the calling thread and threads of the Resampler's own, as many as asked
// for, which it lowers when more would not make it faster. Qt's smooth
// scaling has threads of its own. Any thread.
class Resampler {
public:
    // The most threads a scaling uses: as many as a page decodes with
    // (PageLoader::kMaxDecoderThreads).
    static constexpr int kMaxThreads = 4;

    // The interpolation that scales an image down (shrinking: no side
    // larger) or up: Auto is Bilinear down and Bicubic up, the others are
    // themselves.
    static Interpolation Resolve(Interpolation interpolation, bool shrinking);
    // Whether interpolation enlarges in the background, with
    // stb_image_resize2: Auto, Bicubic and Lanczos. Nearest neighbour and
    // bilinear enlarge as the page is drawn (放大時的繪製).
    static bool EnlargesBeforehand(Interpolation interpolation);

    // image scaled to size with interpolation, resolved for the direction,
    // with up to threads threads (at most kMaxThreads); splits, if given,
    // gets the parts stb_image_resize2 split it into (1 for Qt's). image
    // itself when size is its size; null when size or image is empty, or
    // memory runs out.
    static QImage Scale(const QImage& image, QSize size, Interpolation interpolation,
                        int threads = 1, int* splits = nullptr);
    // The part within part of image scaled to size: the pixels Scale() gives
    // there, without scaling the rest (the part of an enlarged page in view,
    // 放大時的繪製); a value may be 1 apart, computed in another order. For
    // the interpolations of stb_image_resize2 only, as resolved for the
    // direction: null for the others, when part is empty or not within size,
    // or when memory runs out. threads and splits as for Scale().
    static QImage ScalePart(const QImage& image, QSize size, const QRect& part,
                            Interpolation interpolation, int threads = 1, int* splits = nullptr);
};

}  // namespace tsuzuku
