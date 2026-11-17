#pragma once

#include <QString>

#include "diagnostics/LoadError.h"

namespace tsuzuku {

// What the user reads about a failed load (docs/milestones/M5-thumbnails.md,
// 錯誤與提示): the thumbnails' tooltips now, the error placeholder (M7) and
// the error list (M10) later.

// Why it failed, in the language of the interface: chosen from the reason, and
// for the read stage from what the file system said, e.g. "Access denied".
QString ReasonText(const LoadError& error);

// The format found in the header and the decoder, e.g.
// "JPEG · libjpeg-turbo 3.2.1"; empty when neither is known.
QString FormatAndDecoder(const LoadError& error);

// The library's message, or the system's when the file could not be read, in
// English as in the log; empty when there is none.
QString Detail(const LoadError& error);

}  // namespace tsuzuku
