#include "vfs/VfsPath.h"

#include <QDir>

namespace tsuzuku {

QString VfsPath::ToDisplayString() const
{
    QString text = QDir::toNativeSeparators(host);
    if (!inner.isEmpty()) {
        if (!text.endsWith(QDir::separator())) {
            text += QDir::separator();
        }
        text += QDir::toNativeSeparators(inner);
    }
    return text;
}

QString VfsPath::GetName() const
{
    if (inner.isEmpty() && IsRootPath(host)) {
        return host;
    }
    const QString& path = inner.isEmpty() ? host : inner;
    return path.mid(path.lastIndexOf(u'/') + 1);
}

std::optional<VfsPath> VfsPath::GetParent() const
{
    if (!inner.isEmpty()) {
        const qsizetype slash = inner.lastIndexOf(u'/');
        return VfsPath{host, slash < 0 ? QString() : inner.left(slash)};
    }
    if (host.isEmpty() || IsRootPath(host)) {
        return std::nullopt;
    }
    const qsizetype slash = host.lastIndexOf(u'/');
    if (slash < 0) {
        return std::nullopt;  // not an absolute path
    }
    QString parent = host.left(slash);
    // "/home" -> "/", "D:/漫畫" -> "D:/": a root keeps its separator.
    if (parent.isEmpty() || (parent.size() == 2 && parent[1] == u':')) {
        parent += u'/';
    }
    return VfsPath{parent, QString()};
}

QString JoinPath(const QString& base, const QString& name)
{
    if (base.isEmpty()) {
        return name;
    }
    if (base.endsWith(u'/')) {  // a root: "/" or "D:/"
        return base + name;
    }
    return base + u'/' + name;
}

bool IsSameLocation(const VfsPath& a, const VfsPath& b)
{
#ifdef Q_OS_WIN
    constexpr Qt::CaseSensitivity kHostCase = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity kHostCase = Qt::CaseSensitive;
#endif
    return a.inner == b.inner && a.host.compare(b.host, kHostCase) == 0;
}

VfsPath RenamedPath(const VfsPath& path, const QString& from, const QString& to)
{
#ifdef Q_OS_WIN
    constexpr Qt::CaseSensitivity kHostCase = Qt::CaseInsensitive;
#else
    constexpr Qt::CaseSensitivity kHostCase = Qt::CaseSensitive;
#endif
    if (from.isEmpty()) {
        return path;
    }
    if (path.host.compare(from, kHostCase) == 0) {
        return VfsPath{to, path.inner};
    }
    const QString folder = from.endsWith(u'/') ? from : from + u'/';  // a root ends with it
    if (path.host.startsWith(folder, kHostCase)) {
        return VfsPath{JoinPath(to, path.host.mid(folder.size())), path.inner};
    }
    return path;
}

bool IsAtOrIn(const VfsPath& path, const QString& host)
{
    return !host.isEmpty() && RenamedPath(path, host, QStringLiteral("?")) != path;
}

bool IsRootPath(const QString& path)
{
    if (path == u"/") {
        return true;
    }
    if (path.size() == 3 && path[0].isLetter() && path[1] == u':' && path[2] == u'/') {
        return true;
    }
    if (path.startsWith(u"//")) {
        // "//server" or "//server/share", with nothing after the share
        const qsizetype server_end = path.indexOf(u'/', 2);
        return server_end < 0 || path.indexOf(u'/', server_end + 1) < 0;
    }
    return false;
}

}  // namespace tsuzuku
