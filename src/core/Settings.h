#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "core/ThemePreference.h"
#include "diagnostics/LogLevel.h"
#include "vfs/VfsNode.h"
#include "vfs/VfsPath.h"

namespace tsuzuku {

// The settings in settings.json (docs/project_plan.md, 設定項目).
//
// The whole JSON document is kept, so keys this version does not know, written
// by an older or newer version, survive a save. Each known key is checked when
// loading; a missing or invalid value falls back to its default. Only the keys
// in use have accessors so far; later milestones add the rest.
class Settings {
public:
    // What Load() found. The caller reports it: at startup the logger is not
    // running yet when the settings are loaded.
    struct LoadResult {
        bool file_existed = false;
        QString backup_file;   // where an unreadable file was moved; empty if none
        QStringList warnings;  // problems found, in English (for the log)
    };

    explicit Settings(QString file_path);

    // Reads the file. A missing file means all defaults. A file that cannot be
    // parsed is renamed to settings.json.bad-<date>-<time> and the defaults are used.
    LoadResult Load();

    // Writes every known key and the unknown ones atomically (QSaveFile), creating
    // the folder if needed. Refused before Load(), and after a file could not be
    // read or moved aside, so that the file is not replaced.
    bool Save(QString* error = nullptr);

    QString GetFilePath() const { return file_path_; }

    // ui.language: "zh-TW" (default) or "en"
    QString GetLanguage() const;
    void SetLanguage(const QString& language);

    // ui.window_geometry: QWidget::saveGeometry() data, empty by default
    QByteArray GetWindowGeometry() const;
    void SetWindowGeometry(const QByteArray& geometry);

    // diagnostics.log_level: "debug", "info" (default) or "warning"
    LogLevel GetLogLevel() const;

    // diagnostics.max_log_files: 1-100, default 10
    int GetMaxLogFiles() const;

    // ui.font_size: the size of the whole UI in points, 8-32; 0 (the
    // default) keeps the system's size
    int GetFontSize() const;

    // ui.theme: "dark" (default), "light" or "system" (follows the operating
    // system)
    ThemePreference GetTheme() const;

    // viewer.sort: key "name" (default), "modified" or "size"; descending
    SortOptions GetSortOptions() const;
    void SetSortOptions(const SortOptions& sort);

    // viewer.last_location: where the program was when it closed (host and
    // inner apart); an empty host when there is none
    VfsPath GetLastLocation() const;
    void SetLastLocation(const VfsPath& location);

    // viewer.thumbnail_mode.thumbnail_size: 64-512 logical pixels, default 200
    int GetThumbnailSize() const;

    // performance.max_image_megapixels: images with more pixels (in millions)
    // are not decoded; 10-1000, default 100 (about 10,000 x 10,000, 400 MB
    // decoded)
    int GetMaxImageMegapixels() const;

    // performance.thread_count: the threads that decode images, 1-64; 0 (the
    // default) for one per processor
    int GetThreadCount() const;

    // keyboard_shortcuts: the shortcuts the user changed, by context and
    // action; KeyboardShortcutManager checks the entries
    QJsonObject GetKeyboardShortcuts() const;

private:
    QString file_path_;
    QJsonObject root_;
    bool save_refused_ = false;
    bool loaded_ = false;  // Save() before Load() would replace the file with defaults
};

}  // namespace tsuzuku
