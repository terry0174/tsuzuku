#include "Transforms.h"

#include <QColorSpace>
#include <QTransform>

namespace tsuzuku::test_images {

namespace {

// What a viewer does to a stored image with this EXIF orientation.
QImage Apply(const QImage& image, int orientation)
{
    const QImage quarter = image.transformed(QTransform().rotate(90));
    switch (orientation) {
        case 2:
            return image.flipped(Qt::Horizontal);
        case 3:
            return image.flipped(Qt::Horizontal | Qt::Vertical);
        case 4:
            return image.flipped(Qt::Vertical);
        case 5:  // transpose: the stored row 0 is the left column
            return quarter.flipped(Qt::Horizontal);
        case 6:  // the stored row 0 is the right column
            return quarter;
        case 7:  // transverse
            return quarter.flipped(Qt::Vertical);
        case 8:  // the stored row 0 is the left column, bottom to top
            return image.transformed(QTransform().rotate(270));
        default:
            return image;
    }
}

}  // namespace

QImage StoredForOrientation(const QImage& upright, int orientation)
{
    // The quarter turns undo each other; the other transforms undo themselves.
    const int inverse = orientation == 6 ? 8 : orientation == 8 ? 6 : orientation;
    return Apply(upright, inverse);
}

QByteArray ExifWithOrientation(int orientation)
{
    QByteArray exif("II*\0\x08\0\0\0", 8);       // little-endian TIFF header, IFD at 8
    exif.append("\x01\0", 2);                    // one entry
    exif.append("\x12\x01\x03\0\x01\0\0\0", 8);  // tag 0x0112, SHORT, count 1
    exif.append(char(orientation)).append("\0\0\0", 3);
    exif.append("\0\0\0\0", 4);  // no next IFD
    return exif;
}

QImage StoredInColorSpace(const QImage& srgb, const QColorSpace& space)
{
    QImage image =
        srgb.convertToFormat(srgb.hasAlphaChannel() ? QImage::Format_ARGB32 : QImage::Format_RGB32);
    image.setColorSpace(QColorSpace::SRgb);
    image.convertToColorSpace(space);
    image.setColorSpace(QColorSpace());
    return image;
}

}  // namespace tsuzuku::test_images
