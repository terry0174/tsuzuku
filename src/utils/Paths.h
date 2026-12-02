#pragma once

#include <QDir>
#include <QFileInfo>
#include <QString>
#ifdef Q_OS_WIN
#include <string>
#endif

namespace tsuzuku {

// How paths of the file system compare: on Windows, names that differ in
// case only are the same item.
#ifdef Q_OS_WIN
inline constexpr Qt::CaseSensitivity kPathCase = Qt::CaseInsensitive;
#else
inline constexpr Qt::CaseSensitivity kPathCase = Qt::CaseSensitive;
#endif

// Whether there is an item at path, a link that leads nowhere included: its
// name is taken all the same.
inline bool ItemExists(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink() || info.isJunction();
}

#ifdef Q_OS_WIN
// path for the system's calls (CreateFileW(), MoveFileExW(),
// std::filesystem) as Qt gives its own: absolute, native separators and the
// prefix \\?\ (or \\?\UNC\ for a share). Without it Windows changes the
// path, drops a space or a dot at the end of a name (M22's review: the item
// of the name without it was renamed), and refuses it past MAX_PATH (260)
// characters unless long paths are turned on.
inline std::wstring WindowsPath(const QString& path)
{
    QString native = QDir::toNativeSeparators(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
    if (!native.startsWith(QStringLiteral("\\\\?\\")) &&
        !native.startsWith(QStringLiteral("\\\\.\\"))) {
        native = native.startsWith(QStringLiteral("\\\\"))
                     ? QStringLiteral("\\\\?\\UNC\\") + native.mid(2)
                     : QStringLiteral("\\\\?\\") + native;
    }
    return native.toStdWString();
}
#endif

}  // namespace tsuzuku
