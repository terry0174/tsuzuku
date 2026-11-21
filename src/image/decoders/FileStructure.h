#pragma once

#include <QByteArrayView>
#include <QList>

#include <optional>

namespace tsuzuku {

// What Qt's GIF, BMP and TIFF readers do not tell, read from the structure of
// the files (docs/milestones/M4-image-decoding.md, 實作時的決定). Qt decodes
// truncated GIF and BMP files as far as they go, leaving the rest black,
// without an error; and its TIFF reader counts pages unreliably. Every offset
// and length is checked against the data: these read untrusted files.

struct GifStructure {
    int frames = 0;        // image blocks
    int whole_frames = 0;  // image blocks whose data is whole (M12)
    // How long each whole frame is shown, in milliseconds, as its graphic
    // control extension says (0 without one).
    QList<int> delays;
    bool truncated = false;  // the data ends inside a block
    // The count of the NETSCAPE2.0 (or ANIMEXTS1.0) extension: the repeats
    // after the first time, 0 for forever; none without it (played once).
    std::optional<int> loops;
};

// Walks the blocks of a GIF file up to the trailer. A file that ends between
// blocks without the trailer is complete; a block that is not one stops the
// walk (damage that Qt reports or not).
GifStructure ScanGif(QByteArrayView data);

// Where the pixels of an uncompressed BMP file end, from its header; nothing
// when the header does not tell (compressed pixels, unusual headers).
std::optional<qint64> BmpPixelsEnd(QByteArrayView data);

// The pages of a TIFF file: its chain of image file directories, at least 1.
// Classic TIFF (BigTIFF counts as 1); the chain stops at a damaged link or one
// already followed.
int CountTiffPages(QByteArrayView data);

}  // namespace tsuzuku
