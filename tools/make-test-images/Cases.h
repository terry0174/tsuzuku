#pragma once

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

}  // namespace tsuzuku::test_images
