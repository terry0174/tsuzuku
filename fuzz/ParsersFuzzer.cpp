// The program's own parsers of untrusted data, which read headers before any
// library does: format sniffing, the EXIF orientation, and the structure of
// GIF, BMP and TIFF files.

#include "FuzzSupport.h"
#include "image/FormatSniffer.h"
#include "image/Orientation.h"
#include "image/decoders/FileStructure.h"

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    using namespace tsuzuku;
    const QByteArrayView input = FuzzInput(data, size);
    SniffFormat(input);
    ReadExifOrientation(input);
    ScanGif(input);
    BmpPixelsEnd(input);
    CountTiffPages(input);
    return 0;
}
