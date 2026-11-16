#pragma once

#include <QByteArray>
#include <QImage>

namespace tsuzuku::test_images {

// The image a camera would store for an EXIF orientation value (1-8): turned
// so that a viewer applying the orientation shows upright. Written here from
// the EXIF definitions, independently of the program's own code.
QImage StoredForOrientation(const QImage& upright, int orientation);

// TIFF-structured EXIF data with only the orientation tag, little-endian.
QByteArray ExifWithOrientation(int orientation);

// The image converted to another colour space, as an encoder would store it;
// the result has no colour space attached.
QImage StoredInColorSpace(const QImage& srgb, const class QColorSpace& space);

}  // namespace tsuzuku::test_images
