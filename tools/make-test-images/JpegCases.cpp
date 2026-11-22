// The JPEG images of the test set, written with TurboJPEG.

#include <QColorSpace>

#include <turbojpeg.h>

#include "Generator.h"
#include "Transforms.h"

namespace tsuzuku::test_images {

namespace {

struct JpegOptions {
    int pixel_format = TJPF_BGRX;
    int subsampling = TJSAMP_420;
    bool progressive = false;
    QByteArray icc_profile;
};

QByteArray Compress(const QImage& image, const JpegOptions& options)
{
    tjhandle handle = tj3Init(TJINIT_COMPRESS);
    if (handle == nullptr) {
        return {};
    }
    tj3Set(handle, TJPARAM_QUALITY, 90);
    tj3Set(handle, TJPARAM_SUBSAMP, options.subsampling);
    tj3Set(handle, TJPARAM_PROGRESSIVE, options.progressive ? 1 : 0);
    if (!options.icc_profile.isEmpty()) {
        tj3SetICCProfile(
            handle, reinterpret_cast<unsigned char*>(const_cast<char*>(options.icc_profile.data())),
            static_cast<size_t>(options.icc_profile.size()));
    }
    unsigned char* jpeg = nullptr;
    size_t size = 0;
    QByteArray result;
    if (tj3Compress8(handle, image.constBits(), image.width(),
                     static_cast<int>(image.bytesPerLine()), image.height(), options.pixel_format,
                     &jpeg, &size) == 0) {
        result = QByteArray(reinterpret_cast<const char*>(jpeg), static_cast<qsizetype>(size));
    }
    tj3Free(jpeg);
    tj3Destroy(handle);
    return result;
}

// Inserts an APP1 Exif segment after the start of image marker.
QByteArray WithExif(const QByteArray& jpeg, const QByteArray& exif)
{
    QByteArray segment("\xFF\xE1", 2);
    const int length = 2 + 6 + static_cast<int>(exif.size());
    segment.append(char(length >> 8)).append(char(length & 0xFF));
    segment.append("Exif\0\0", 6).append(exif);
    return jpeg.left(2) + segment + jpeg.mid(2);
}

// The pattern in CMYK as Adobe Photoshop stores it: inverted (0 is full ink).
// TurboJPEG writes CMYK as YCCK with an Adobe segment, as Photoshop does.
QImage InvertedCmyk(const QImage& rgb)
{
    QImage cmyk(rgb.size(), QImage::Format_CMYK8888);
    for (int y = 0; y < rgb.height(); ++y) {
        uchar* out = cmyk.scanLine(y);
        for (int x = 0; x < rgb.width(); ++x) {
            const QRgb pixel = rgb.pixel(x, y);
            // C = 255 - R and so on with no black; inverted, they are R, G, B, 255.
            out[4 * x + 0] = static_cast<uchar>(qRed(pixel));
            out[4 * x + 1] = static_cast<uchar>(qGreen(pixel));
            out[4 * x + 2] = static_cast<uchar>(qBlue(pixel));
            out[4 * x + 3] = 255;
        }
    }
    return cmyk;
}

// The start of frame segment says width x height: a header for a huge image
// in a file of a few kilobytes.
QByteArray WithHugeSize(QByteArray jpeg)
{
    const qsizetype sof = jpeg.indexOf(QByteArray("\xFF\xC0", 2));
    if (sof < 0 || sof + 9 > jpeg.size()) {
        return {};
    }
    for (const qsizetype offset : {sof + 5, sof + 7}) {  // height, then width
        jpeg[offset] = '\xC3';                           // 50000 = 0xC350
        jpeg[offset + 1] = '\x50';
    }
    return jpeg;
}

// The file cut halfway through its image data, after the start of scan
// marker: the headers are most of a small file, and a cut there is fatal.
QByteArray CutInImageData(const QByteArray& jpeg)
{
    const qsizetype scan = jpeg.indexOf(QByteArray("\xFF\xDA", 2));
    if (scan < 0) {
        return {};
    }
    return jpeg.left(scan + (jpeg.size() - scan) / 2);
}

}  // namespace

QByteArray JpegOf(const QImage& upright, int orientation)
{
    const QByteArray jpeg = Compress(
        StoredForOrientation(upright, orientation).convertToFormat(QImage::Format_RGB32), {});
    return orientation == 1 || jpeg.isEmpty() ? jpeg
                                              : WithExif(jpeg, ExifWithOrientation(orientation));
}

bool AddJpegCases(Generator& generator)
{
    const QImage rgb = MakePattern(PatternKind::Rgb);
    const QImage gray = MakePattern(PatternKind::Gray);
    const QString rgb_reference = Generator::ReferenceFor(PatternKind::Rgb);
    const QByteArray baseline = Compress(rgb, {});
    // The options of each case, named: GCC warns about designated initializers
    // that leave members out (-Wmissing-field-initializers).
    JpegOptions subsampling_444;
    subsampling_444.subsampling = TJSAMP_444;
    JpegOptions progressive;
    progressive.progressive = true;
    JpegOptions grey;
    grey.pixel_format = TJPF_GRAY;
    grey.subsampling = TJSAMP_GRAY;
    JpegOptions cmyk;
    cmyk.pixel_format = TJPF_CMYK;
    cmyk.subsampling = TJSAMP_444;
    JpegOptions display_p3;
    display_p3.icc_profile = QColorSpace(QColorSpace::DisplayP3).iccProfile();

    struct Item {
        Case test_case;
        QByteArray bytes;
    };
    QList<Item> items{
        {{"jpeg/baseline.jpg", rgb_reference, "lossy", {}, {}, "baseline, 4:2:0"}, baseline},
        {{"jpeg/baseline-444.jpg", rgb_reference, "lossy", {}, {}, "baseline, 4:4:4"},
         Compress(rgb, subsampling_444)},
        {{"jpeg/progressive.jpg", rgb_reference, "lossy", {}, {}, "progressive"},
         Compress(rgb, progressive)},
        {{"jpeg/gray.jpg",
          Generator::ReferenceFor(PatternKind::Gray),
          "lossy",
          {},
          {},
          "greyscale"},
         Compress(gray, grey)},
        {{"jpeg/cmyk-adobe.jpg",
          rgb_reference,
          "lossy",
          {},
          {},
          "inverted CMYK (Adobe), no profile"},
         Compress(InvertedCmyk(rgb), cmyk)},
        {{"jpeg/icc-display-p3.jpg",
          rgb_reference,
          "lossy",
          {},
          {},
          "Display P3 colours with its profile"},
         Compress(StoredInColorSpace(rgb, QColorSpace(QColorSpace::DisplayP3)), display_p3)},
        {{"broken/jpeg-truncated.jpg",
          rgb_reference,
          "partial",
          "Premature",
          {},
          "cut in the image data: decodes in part, with a warning"},
         CutInImageData(baseline)},
        {{"broken/jpeg-corrupt.jpg", {}, {}, {}, "corrupt", "a start of image marker, then noise"},
         QByteArray("\xFF\xD8\xFF", 3) + QByteArray(200, '\x5A')},
        {{"broken/jpeg-huge.jpg", {}, {}, {}, "too_large", "the header says 50000 x 50000"},
         WithHugeSize(baseline)},
    };
    for (int orientation = 1; orientation <= 8; ++orientation) {
        items.append({{QStringLiteral("jpeg/orientation-%1.jpg").arg(orientation),
                       rgb_reference,
                       "lossy",
                       {},
                       {},
                       QStringLiteral("stored turned, with EXIF orientation %1").arg(orientation)},
                      WithExif(Compress(StoredForOrientation(rgb, orientation), {}),
                               ExifWithOrientation(orientation))});
    }
    for (const Item& item : items) {
        if (item.bytes.isEmpty() || !generator.Add(item.test_case, item.bytes)) {
            return false;
        }
    }
    return true;
}

}  // namespace tsuzuku::test_images
