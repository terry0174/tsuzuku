// The data files written as JSON (the bookmarks, the reading history, the
// search histories): the version of their format, and a copy back (docs/
// milestones/M31-bug-fixes.md).
#pragma once

#include <QFile>
#include <QJsonObject>
#include <QString>

namespace tsuzuku {

// The major version of the format this version writes ("1.0"): a file of a
// later one is read as far as it can be, but not written back, for a later
// version may keep what this one does not know.
inline constexpr int kDataFileMajorVersion = 1;

// Whether root's version (none: 1.0) is of a later major version.
inline bool IsOfALaterVersion(const QJsonObject& root)
{
    bool ok = false;
    const int major =
        root.value(QStringLiteral("version")).toString().section(u'.', 0, 0).toInt(&ok);
    return ok && major > kDataFileMajorVersion;
}

// Copies the file at path to path.bak, over the one there: the file as it was
// before this run wrote it. False when it cannot.
inline bool KeepAsBak(const QString& path)
{
    const QString bak = path + QStringLiteral(".bak");
    QFile::remove(bak);
    return QFile::copy(path, bak);
}

}  // namespace tsuzuku
