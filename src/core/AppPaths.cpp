#include "core/AppPaths.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>
#include <QTemporaryFile>

namespace tsuzuku {

namespace {

// Creates the folder if needed and checks that a file can be written in it.
bool EnsureWritableFolder(const QString& path, QString* error)
{
    if (!QDir().mkpath(path)) {
        *error = QStringLiteral("the folder cannot be created");
        return false;
    }
    QTemporaryFile probe(QDir(path).filePath(QStringLiteral("write-test-XXXXXX.tmp")));
    if (!probe.open()) {
        *error = QStringLiteral("files cannot be written (%1)").arg(probe.errorString());
        return false;
    }
    return true;
}

}  // namespace

AppPaths AppPaths::Resolve(const QString& app_dir)
{
    const QDir dir(app_dir);
    AppPaths paths;

    if (QFileInfo::exists(dir.filePath(QStringLiteral("portable.ini")))) {
        const QString data = dir.filePath(QStringLiteral("data"));
        QString error;
        if (EnsureWritableFolder(data, &error)) {
            paths.mode_ = Mode::Portable;
            paths.config_dir_ = data;
            paths.data_dir_ = data;
            paths.cache_dir_ = data + QStringLiteral("/cache");
            paths.log_dir_ = data + QStringLiteral("/logs");
            return paths;
        }
        paths.portable_fallback_reason_ =
            QStringLiteral("cannot use %1: %2").arg(QDir::toNativeSeparators(data), error);
    }

    paths.mode_ = Mode::Standard;
    paths.config_dir_ = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
    paths.data_dir_ = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    paths.cache_dir_ = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    paths.log_dir_ = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) +
                     QStringLiteral("/logs");
    return paths;
}

QString AppPaths::GetSettingsFile() const
{
    return config_dir_ + QStringLiteral("/settings.json");
}

QStringList AppPaths::Describe() const
{
    QString mode;
    if (mode_ == Mode::Portable) {
        mode = QStringLiteral("portable");
    } else if (portable_fallback_reason_.isEmpty()) {
        mode = QStringLiteral("standard");
    } else {
        mode =
            QStringLiteral("standard (portable.ini found, but %1)").arg(portable_fallback_reason_);
    }
    return {
        QStringLiteral("Mode: %1").arg(mode),
        QStringLiteral("Settings file: %1").arg(QDir::toNativeSeparators(GetSettingsFile())),
        QStringLiteral("Data folder: %1").arg(QDir::toNativeSeparators(data_dir_)),
        QStringLiteral("Cache folder: %1").arg(QDir::toNativeSeparators(cache_dir_)),
        QStringLiteral("Log folder: %1").arg(QDir::toNativeSeparators(log_dir_)),
    };
}

}  // namespace tsuzuku
