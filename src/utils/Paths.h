#pragma once

#include <QFileInfo>
#include <QString>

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

}  // namespace tsuzuku
