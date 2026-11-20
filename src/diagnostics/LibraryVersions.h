#pragma once

#include <QString>

namespace tsuzuku {

// The versions of the image and archive libraries, as they report them at run
// time, e.g. "3.2.1". Shown in the About dialog and with every decoded image.
// TurboJPEG has no function for it: libjpeg-turbo's is the version of the
// headers built against (the DLL comes from the same vcpkg build).
QString LibjpegTurboVersion();
QString LibpngVersion();
QString LibwebpVersion();
QString LibavifVersion();  // with its AV1 codecs, e.g. "1.4.2 (dav1d [dec]:1.5.4)"
QString LibjxlVersion();
QString LibzipVersion();
QString LibarchiveVersion();  // with its compression libraries
// The version of the header compiled in (third_party/stb_image_resize2), e.g.
// "2.51": major.minor.
QString StbImageResizeVersion();

}  // namespace tsuzuku
