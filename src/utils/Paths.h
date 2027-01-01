#pragma once

#include <QDir>
#include <QFileInfo>
#include <QString>
#include <QStringList>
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
// A path read from a file of the program's (the bookmarks, the reading
// history) as a path typed is read (LB-06, M31.5): '/' between the names,
// none at the end (a drive's root keeps it), no "." or "..".
inline QString CleanedPath(const QString& path)
{
    return path.isEmpty() ? path : QDir::cleanPath(QDir::fromNativeSeparators(path));
}

inline bool ItemExists(const QString& path)
{
    const QFileInfo info(path);
    return info.exists() || info.isSymLink() || info.isJunction();
}

// path with "." and suffix when its name has none and no item of that name is
// there: a name typed without it in a save dialog that does not add it
// (Linux), so that the open dialog finds it; not replacing another file
// unasked (M31.5, R2-P27).
inline QString WithSuffix(const QString& path, const QString& suffix)
{
    if (!QFileInfo(path).suffix().isEmpty()) {
        return path;
    }
    const QString with = path + u'.' + suffix;
    return ItemExists(with) ? path : with;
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

// Whether Windows takes path for another one: it drops dots and spaces at the
// end of names (GetFullPathName()); the shell does as well, and so the trash.
// Such an item can be read and renamed (WindowsPath()), but deleting, copying,
// moving or listing it would work on the item of the name without them
// (docs/milestones/M31-bug-fixes.md). False on other systems.
bool WindowsChangesPath(const QString& path);

// The same for Qt's file classes, which give one space at the end of the path
// back (QFileSystemEngine::nativeAbsoluteFilePath()): a name ending in one
// space is the one Qt works on (M22).
bool QtChangesPath(const QString& path);

// Why the item at path is left as it is: rename it first.
QString NameChangedByWindowsText(const QString& path);

// The items of a folder whose names are not UTF-8, which Qt leaves out of its
// listings (QDirListing, QDir) on Unix: they are not shown, copied or deleted
// (docs/milestones/M31-bug-fixes.md).
struct NamesNotUtf8 {
    int count = 0;
    // Qt lists those that only end in part of a character by the rest of the
    // name (Latin-1's "Café" as "Caf"), which no item has, or another one:
    // these names, one for each such item
    QStringList cut;
};

// Those of folder; those starting with a dot only with hidden. Never devices,
// pipes and sockets, nor macOS's ._ files, which the listings leave out too.
// None on Windows, whose names are UTF-16, and when folder cannot be listed.
NamesNotUtf8 FindNamesNotUtf8(const QString& folder, bool hidden);

// Why a folder holding count such items is left with them: their names
// converted first.
QString NamesNotUtf8Text(int count);

}  // namespace tsuzuku
