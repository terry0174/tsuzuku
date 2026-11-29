#pragma once

#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QList>
#include <QSize>
#include <QString>

#include <array>

namespace tsuzuku::test_images {

class Generator;

// Each writes the images of one format into the set; false on failure.
bool AddJpegCases(Generator& generator);
bool AddPngCases(Generator& generator);
bool AddWebpCases(Generator& generator);
bool AddAvifCases(Generator& generator);
bool AddJxlCases(Generator& generator);  // after AddJpegCases: recompresses one of its files
bool AddQtCases(Generator& generator);   // GIF, BMP and TIFF
bool AddOtherCases(Generator& generator);

// The animations of the acceptance data (docs/milestones/M12-animation.md,
// 驗收清單), written into folder by main() (--animations); false on failure,
// with why in error. With measure, those to time decoding with instead
// (--measure-animations).
bool WriteGifAnimations(const QString& folder, bool measure, QString* error);
bool WriteWebpAnimations(const QString& folder, bool measure, QString* error);
bool WriteJxlAnimations(const QString& folder, QString* error);

// The double page's acceptance data (docs/milestones/M13-double-page.md,
// 驗收清單), written into folder by main() (--double-page): 21 pages; false
// on failure, with why in error.
bool WriteDoublePage(const QString& folder, QString* error);

// The large images of the memory measurements (docs/milestones/
// M18.5-memory.md, 量測工具), written into folder by main() (--memory):
// large-png/01.png to 12.png, 6000 x 9000, and webtoon/001.png, 800 x 80000;
// false on failure, with why in error.
bool WriteMemoryImages(const QString& folder, QString* error);

// The pages of the README's screenshots (scripts/make-screenshots.sh),
// written into folder by main() (--demo): fifteen volumes of a manga that
// does not exist, 01/001.jpg to 15/0nn.jpg, 20 to 28 pages each, the first a
// cover; false on failure, with why in error.
bool WriteDemo(const QString& folder, QString* error);

// The encoders it uses. A JPEG of upright (Format_RGB32), stored turned for
// an EXIF orientation, written with it unless 1; empty when it cannot be
// encoded. An animated GIF of frames in the colours of palette only (one of
// them transparent), each shown delay_cs hundredths of a second, looping. An
// animated WebP of lossless frames, each shown duration_ms, looping.
QByteArray JpegOf(const QImage& upright, int orientation);
QByteArray LoopingGif(QSize screen, const QList<QImage>& frames,
                      const std::array<QColor, 4>& palette, int delay_cs);
QByteArray LoopingWebp(QSize canvas, const QList<QImage>& frames, int duration_ms);

// Writes bytes to path; false, with why in error, when it cannot.
bool WriteFileTo(const QString& path, const QByteArray& bytes, QString* error);

}  // namespace tsuzuku::test_images
