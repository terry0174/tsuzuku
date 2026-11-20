#include "diagnostics/LogCategories.h"

namespace tsuzuku {

// Info and above by default; the log level turns debug messages on.
Q_LOGGING_CATEGORY(lcApp, "tsuzuku.app", QtInfoMsg)
Q_LOGGING_CATEGORY(lcVfs, "tsuzuku.vfs", QtInfoMsg)
Q_LOGGING_CATEGORY(lcImage, "tsuzuku.image", QtInfoMsg)
Q_LOGGING_CATEGORY(lcArchive, "tsuzuku.archive", QtInfoMsg)
Q_LOGGING_CATEGORY(lcCache, "tsuzuku.cache", QtInfoMsg)
Q_LOGGING_CATEGORY(lcLibrary, "tsuzuku.library", QtInfoMsg)
Q_LOGGING_CATEGORY(lcUi, "tsuzuku.ui", QtInfoMsg)

}  // namespace tsuzuku
