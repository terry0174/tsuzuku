#pragma once

#include <QByteArrayView>
#include <QImage>
#include <QSize>

#include <optional>

namespace tsuzuku {

// How a stored image must be turned to be upright, with the values of the EXIF
// orientation tag (0x0112). AVIF's rotation and mirroring map to these too.
enum class Orientation {
    Normal = 1,
    FlipHorizontal = 2,  // mirrored left to right
    Rotate180 = 3,
    FlipVertical = 4,  // mirrored top to bottom
    Transpose = 5,     // mirrored along the top-left to bottom-right diagonal
    Rotate90 = 6,      // turned 90 degrees clockwise to be upright
    Transverse = 7,    // mirrored along the other diagonal
    Rotate270 = 8,     // turned 270 degrees clockwise (90 anticlockwise)
};

// The upright image: image turned and mirrored as orientation says. The format
// stays the same.
QImage ApplyOrientation(const QImage& image, Orientation orientation);

// The size of a stored image of size once upright: width and height swap for
// the quarter turns.
QSize OrientedSize(QSize size, Orientation orientation);

// The orientation tag in EXIF data: TIFF-structured, starting with "II" or
// "MM", as in a JPEG APP1 segment after "Exif\0\0". Nothing when the data has
// no valid tag. The data is untrusted: every offset is checked, and an IFD
// that claims more entries than fit makes the whole IFD invalid.
std::optional<Orientation> ReadExifOrientation(QByteArrayView exif);

}  // namespace tsuzuku
