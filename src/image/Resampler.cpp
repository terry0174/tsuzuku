#include "image/Resampler.h"

#include <QColorSpace>
#include <QSemaphore>
#include <QString>
#include <QSysInfo>
#include <QThreadPool>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <functional>
#include <memory>
#include <numbers>

#include <stb_image_resize2.h>

namespace tsuzuku {

namespace {

// The threads that help the calling thread with a scaling split into parts:
// the Resampler's own, apart from the TaskScheduler's, whose decoding threads
// call it.
class HelperPool : public QThreadPool {
public:
    HelperPool()
    {
        setObjectName(QStringLiteral("Resampler"));
        setMaxThreadCount(Resampler::kMaxThreads - 1);
    }
};

QThreadPool& Helpers()
{
    static HelperPool pool;
    return pool;
}

// Work split into parts, done by whoever takes them: the calling thread and
// the helpers. A helper that starts once every part is taken leaves without
// touching the work, which may be gone by then.
struct Parts {
    const std::function<bool(int)>* work = nullptr;
    int count = 0;
    std::atomic<int> next{0};
    std::atomic<bool> failed{false};
    QSemaphore done;  // released once for each part done
};

void TakeParts(Parts& parts)
{
    for (int part = parts.next++; part < parts.count; part = parts.next++) {
        if (!(*parts.work)(part)) {
            parts.failed = true;
        }
        parts.done.release();
    }
}

// Does work(0) to work(count - 1) at once, on the calling thread and up to
// count - 1 helpers; returns once every part is done, also when no helper
// could be started (the calling thread then does them all). False when one
// returned false.
bool RunParts(int count, const std::function<bool(int)>& work)
{
    auto parts = std::make_shared<Parts>();
    parts->work = &work;
    parts->count = count;
    for (int helper = 1; helper < count; ++helper) {
        try {
            Helpers().start([parts] { TakeParts(*parts); });
        } catch (...) {
            break;  // out of memory: the parts are done here
        }
    }
    TakeParts(*parts);
    parts->done.acquire(count);  // the parts the helpers took
    return !parts->failed;
}

// Runs the resize set up in resize with up to threads threads, the calling
// one included, as many as stb_image_resize2 finds worth it; splits gets
// how many parts it made. False when it failed (memory ran out).
bool Resize(STBIR_RESIZE& resize, int threads, int* splits)
{
    if (splits != nullptr) {
        *splits = 1;
    }
    if (threads == 1) {
        return stbir_resize_extended(&resize) != 0;
    }
    const int count = stbir_build_samplers_with_splits(&resize, threads);
    if (count <= 0) {
        stbir_free_samplers(&resize);
        return false;
    }
    if (splits != nullptr) {
        *splits = count;
    }
    bool resized = false;
    try {
        resized = RunParts(count, [&resize](int part) {
            return stbir_resize_extended_split(&resize, part, 1) != 0;
        });
    } catch (...) {
        // Nothing was started: the parts are not running.
    }
    stbir_free_samplers(&resize);
    return resized;
}

// Lanczos with 3 lobes (docs/milestones/M11-interpolation.md, 五種選項):
// sinc(x) sinc(x / 3) within 3 pixels of the filter, 0 beyond. Not one of
// stb_image_resize2's, which has 2 and 2.5 lobes.
stbir_real Lanczos3(stbir_real x, stbir_real /*scale*/, void* /*user_data*/)
{
    x = std::abs(x);
    if (x >= 3.0) {
        return 0.0;
    }
    if (x < 1e-9) {
        return 1.0;
    }
    const stbir_real pi_x = std::numbers::pi * x;
    return 3.0 * std::sin(pi_x) * std::sin(pi_x / 3.0) / (pi_x * pi_x);
}

stbir_real Lanczos3Support(stbir_real /*scale*/, void* /*user_data*/)
{
    return 3.0;
}

// image in its display format (ColorManagement): shared when it is one.
QImage ToDisplayFormat(const QImage& image)
{
    if (image.format() == QImage::Format_RGB32 ||
        image.format() == QImage::Format_ARGB32_Premultiplied) {
        return image;
    }
    QImage converted = image.convertToFormat(
        image.hasAlphaChannel() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
    converted.setColorSpace(image.colorSpace());
    return converted;
}

// The bytes of a display format, as stb_image_resize2 names them. Format_RGB32
// has 0xff in place of alpha: four channels filtered alike, which keeps it
// 0xff, without weighting the colours by it.
stbir_pixel_layout LayoutOf(QImage::Format format)
{
    if (format == QImage::Format_ARGB32_Premultiplied) {
        return QSysInfo::ByteOrder == QSysInfo::LittleEndian ? STBIR_BGRA_PM : STBIR_ARGB_PM;
    }
    return STBIR_4CHANNEL;
}

// Brings the premultiplied colours of rows first to last (of width pixels,
// stride bytes apart from bits) down to their alpha: the negative lobes of
// bicubic and Lanczos can take more from the alpha than from a colour, and a
// colour over its alpha is drawn wrong.
void ClampToAlpha(uchar* bits, qsizetype stride, int width, int first, int last)
{
    for (int y = first; y < last; ++y) {
        auto* line = reinterpret_cast<QRgb*>(bits + y * stride);
        for (int x = 0; x < width; ++x) {
            const QRgb pixel = line[x];
            const int alpha = qAlpha(pixel);
            if (alpha != 255 &&
                (qRed(pixel) > alpha || qGreen(pixel) > alpha || qBlue(pixel) > alpha)) {
                line[x] = qRgba(std::min(qRed(pixel), alpha), std::min(qGreen(pixel), alpha),
                                std::min(qBlue(pixel), alpha), alpha);
            }
        }
    }
}

// ClampToAlpha() over the whole image, in bands of rows on up to threads
// threads. Its pixels are taken here: QImage::bits() is not for threads.
void ClampToAlpha(QImage& image, int threads)
{
    uchar* bits = image.bits();
    const qsizetype stride = image.bytesPerLine();
    const int width = image.width();
    const int height = image.height();
    if (threads <= 1) {
        ClampToAlpha(bits, stride, width, 0, height);
        return;
    }
    RunParts(threads, [bits, stride, width, height, threads](int band) {
        ClampToAlpha(bits, stride, width, height * band / threads, height * (band + 1) / threads);
        return true;
    });
}

// The part within part of image (a display format) scaled to size with
// stb_image_resize2: Catmull-Rom for bicubic, Lanczos 3 for Lanczos. The part
// is the input region it maps to, exactly as a share of the whole: the
// samples are where the whole resize has them (the header's "HUGE IMAGES AND
// TILING"). With up to threads threads; splits gets the parts.
QImage ScaleWithStb(const QImage& image, QSize size, const QRect& part, Interpolation interpolation,
                    int threads, int* splits)
{
    QImage result(part.size(), image.format());
    if (result.isNull()) {
        return QImage();  // out of memory
    }
    STBIR_RESIZE resize;
    stbir_resize_init(&resize, image.constBits(), image.width(), image.height(),
                      image.bytesPerLine(), result.bits(), result.width(), result.height(),
                      result.bytesPerLine(), LayoutOf(image.format()), STBIR_TYPE_UINT8);
    stbir_set_edgemodes(&resize, STBIR_EDGE_CLAMP, STBIR_EDGE_CLAMP);
    if (interpolation == Interpolation::Lanczos) {
        stbir_set_filter_callbacks_new(&resize, Lanczos3, Lanczos3Support, nullptr, Lanczos3,
                                       Lanczos3Support, nullptr);
    } else {
        stbir_set_filters(&resize, STBIR_FILTER_CATMULLROM, STBIR_FILTER_CATMULLROM);
    }
    if (part != QRect(QPoint(0, 0), size)) {
        const double width = size.width();
        const double height = size.height();
        stbir_set_input_subrect(&resize, part.left() / width, part.top() / height,
                                (part.left() + part.width()) / width,
                                (part.top() + part.height()) / height);
    }
    threads = std::clamp(threads, 1, Resampler::kMaxThreads);
    if (!Resize(resize, threads, splits)) {
        return QImage();  // out of memory
    }
    if (result.format() == QImage::Format_ARGB32_Premultiplied) {
        try {
            ClampToAlpha(result, threads);
        } catch (...) {
            ClampToAlpha(result, 1);  // no thread could be started
        }
    }
    result.setColorSpace(image.colorSpace());
    return result;
}

bool IsShrinking(QSize from, QSize to)
{
    return to.width() <= from.width() && to.height() <= from.height();
}

}  // namespace

Interpolation Resampler::Resolve(Interpolation interpolation, bool shrinking)
{
    if (interpolation == Interpolation::Auto) {
        return shrinking ? Interpolation::Bilinear : Interpolation::Bicubic;
    }
    return interpolation;
}

bool Resampler::EnlargesBeforehand(Interpolation interpolation)
{
    const Interpolation enlarging = Resolve(interpolation, false);
    return enlarging == Interpolation::Bicubic || enlarging == Interpolation::Lanczos;
}

QImage Resampler::Scale(const QImage& image, QSize size, Interpolation interpolation, int threads,
                        int* splits)
{
    if (splits != nullptr) {
        *splits = 1;
    }
    if (image.isNull() || size.isEmpty()) {
        return QImage();
    }
    if (size == image.size()) {
        return image;
    }
    const QImage source = ToDisplayFormat(image);
    const Interpolation resolved = Resolve(interpolation, IsShrinking(source.size(), size));
    if (resolved == Interpolation::Bicubic || resolved == Interpolation::Lanczos) {
        return ScaleWithStb(source, size, QRect(QPoint(0, 0), size), resolved, threads, splits);
    }
    QImage result =
        source.scaled(size, Qt::IgnoreAspectRatio,
                      resolved == Interpolation::NearestNeighbor ? Qt::FastTransformation
                                                                 : Qt::SmoothTransformation);
    if (!result.isNull()) {
        result.setColorSpace(source.colorSpace());
    }
    return result;
}

QImage Resampler::ScalePart(const QImage& image, QSize size, const QRect& part,
                            Interpolation interpolation, int threads, int* splits)
{
    if (splits != nullptr) {
        *splits = 1;
    }
    if (image.isNull() || size.isEmpty() || part.isEmpty() ||
        !QRect(QPoint(0, 0), size).contains(part)) {
        return QImage();
    }
    const Interpolation resolved = Resolve(interpolation, IsShrinking(image.size(), size));
    if (resolved != Interpolation::Bicubic && resolved != Interpolation::Lanczos) {
        return QImage();  // Qt's, which scale whole images
    }
    return ScaleWithStb(ToDisplayFormat(image), size, part, resolved, threads, splits);
}

}  // namespace tsuzuku
