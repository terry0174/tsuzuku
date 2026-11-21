#pragma once

#include <QByteArray>
#include <QString>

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

// Writes bytes to path; false, with why in error, when it cannot.
bool WriteFileTo(const QString& path, const QByteArray& bytes, QString* error);

}  // namespace tsuzuku::test_images
