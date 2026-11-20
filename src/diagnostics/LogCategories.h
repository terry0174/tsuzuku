#pragma once

#include <QLoggingCategory>

namespace tsuzuku {

// Logging categories (docs/project_plan.md, 錯誤處理與診斷). Debug messages are
// written only when the log level is debug (--verbose or diagnostics.log_level).
Q_DECLARE_LOGGING_CATEGORY(lcApp)      // tsuzuku.app: startup and general messages
Q_DECLARE_LOGGING_CATEGORY(lcVfs)      // tsuzuku.vfs
Q_DECLARE_LOGGING_CATEGORY(lcImage)    // tsuzuku.image
Q_DECLARE_LOGGING_CATEGORY(lcArchive)  // tsuzuku.archive
Q_DECLARE_LOGGING_CATEGORY(lcCache)    // tsuzuku.cache
Q_DECLARE_LOGGING_CATEGORY(lcLibrary)  // tsuzuku.library: the reading history
Q_DECLARE_LOGGING_CATEGORY(lcUi)       // tsuzuku.ui

}  // namespace tsuzuku
