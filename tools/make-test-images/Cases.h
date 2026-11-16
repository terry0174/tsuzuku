#pragma once

namespace tsuzuku::test_images {

class Generator;

// Each writes the images of one format into the set; false on failure.
bool AddJpegCases(Generator& generator);
bool AddPngCases(Generator& generator);
bool AddWebpCases(Generator& generator);
bool AddAvifCases(Generator& generator);

}  // namespace tsuzuku::test_images
