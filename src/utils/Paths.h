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
// An absolute path for the system's calls (CreateFileW(), MoveFileExW()):
// native separators, and the prefix for long paths, which Windows otherwise
// refuses past MAX_PATH (260) characters (12 less for a folder).
inline std::wstring WindowsPath(const QString& path)
{
    QString native = QDir::toNativeSeparators(path);
    if (native.size() >= 260 - 12) {
        native = native.startsWith(QStringLiteral("\\\\"))
                     ? QStringLiteral("\\\\?\\UNC\\") + native.mid(2)
                     : QStringLiteral("\\\\?\\") + native;
    }
    return native.toStdWString();
}
#endif

}  // namespace tsuzuku
