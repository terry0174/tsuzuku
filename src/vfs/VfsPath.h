#pragma once

#include <QHashFunctions>
#include <QString>

#include <optional>

namespace tsuzuku {

// A location in the virtual file system (docs/project_plan.md, 虛擬檔案系統):
// a path on the file system (a folder, a file or an archive) plus a path inside
// the archive. Both use '/' as the separator, as Qt does. The host is absolute
// and clean: no "." or "..", and no trailing '/' except in a root such as "D:/"
// or "/". Archives count as folders when navigating: {archive, ""} is both the
// archive and its root folder.
struct VfsPath {
    QString host;   // the folder, file or archive on the file system
    QString inner;  // the path inside the archive at host; empty outside archives

    // The path for the user, in the platform's notation, for example
    // D:\漫畫\作品A\第01卷.zip\第1話\001.jpg on Windows.
    QString ToDisplayString() const;

    // The last part of the path (a file or folder name); a root as it is.
    QString GetName() const;

    // One level up: the parent folder inside an archive; for an archive (or its
    // root folder), the folder it is in; nothing for a root.
    std::optional<VfsPath> GetParent() const;

    friend bool operator==(const VfsPath&, const VfsPath&) = default;

    // For QHash and QSet: the same path exactly, as operator== (not
    // IsSameLocation(), which ignores the case on Windows).
    friend size_t qHash(const VfsPath& path, size_t seed = 0) noexcept
    {
        return qHashMulti(seed, path.host, path.inner);
    }
};

// Joins a folder path and a name with a single '/'. base may be a root ("D:/",
// "/") or empty, which stands for the root inside an archive.
QString JoinPath(const QString& base, const QString& name);

// Whether path is the root of a file system: "/", "D:/", or a network share
// such as "//server/share".
bool IsRootPath(const QString& path);

// Whether a and b are the same location. On Windows, where file names ignore
// case, the hosts are compared ignoring case: a path typed by the user may
// differ in case from the one listed. Paths inside archives keep their case.
bool IsSameLocation(const VfsPath& a, const VfsPath& b);
// path after the folder or file from was renamed to (docs/milestones/
// M28.5-left-bar.md, 設計重點 9.3): its host from, or in it, is to and what
// follows; path as it is otherwise. Compared as IsSameLocation() compares.
VfsPath RenamedPath(const VfsPath& path, const QString& from, const QString& to);
// Whether path's host is host, or in it (a file, a folder or an archive
// there). Compared as IsSameLocation() compares.
bool IsAtOrIn(const VfsPath& path, const QString& host);

}  // namespace tsuzuku
