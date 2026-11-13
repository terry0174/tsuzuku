#pragma once

#include <QString>
#include <QStringList>

namespace tsuzuku {

// Where settings, data, cache and logs are stored (docs/project_plan.md, 資料位置).
// Other modules take their locations from here instead of calling QStandardPaths.
//
// A portable.ini file next to the executable enables portable mode: everything
// goes to the data folder beside the executable. When that folder cannot be
// created or written (for example under Program Files), the standard locations
// are used and the reason is kept for the log and the About dialog.
class AppPaths {
public:
    enum class Mode { Standard, Portable };

    // app_dir: the folder that contains the executable.
    static AppPaths Resolve(const QString& app_dir);

    Mode GetMode() const { return mode_; }
    QString GetConfigDir() const { return config_dir_; }
    QString GetDataDir() const { return data_dir_; }    // library, bookmarks, reading progress
    QString GetCacheDir() const { return cache_dir_; }  // thumbnail cache
    QString GetLogDir() const { return log_dir_; }
    QString GetSettingsFile() const;

    // Why portable.ini was found but portable mode could not be used; empty otherwise.
    QString GetPortableFallbackReason() const { return portable_fallback_reason_; }

    // The mode and the locations, one per line, in English (for the log).
    QStringList Describe() const;

private:
    Mode mode_ = Mode::Standard;
    QString config_dir_;
    QString data_dir_;
    QString cache_dir_;
    QString log_dir_;
    QString portable_fallback_reason_;
};

}  // namespace tsuzuku
