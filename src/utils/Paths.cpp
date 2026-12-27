#include "utils/Paths.h"

#include <QCoreApplication>

#ifdef Q_OS_WIN
#include <string>

#include <windows.h>
#endif

namespace tsuzuku {

namespace {

// GetFullPathName()'s path: what Windows makes of path; path itself when it
// cannot say, or on other systems.
QString FullPath(const QString& native)
{
#ifdef Q_OS_WIN
    const std::wstring given = native.toStdWString();
    const DWORD needed = GetFullPathNameW(given.c_str(), 0, nullptr, nullptr);
    if (needed == 0) {
        return native;
    }
    std::wstring full(needed, L'\0');
    const DWORD length = GetFullPathNameW(given.c_str(), needed, full.data(), nullptr);
    if (length == 0 || length >= needed) {
        return native;
    }
    full.resize(length);
    return QString::fromStdWString(full);
#else
    return native;
#endif
}

// path absolute, with native separators: QDir::cleanPath() keeps the dots
// and spaces at the end of names, which Windows drops.
QString NativeAbsolute(const QString& path)
{
    QString absolute = QDir::cleanPath(QDir::fromNativeSeparators(path));
    if (QDir::isRelativePath(absolute)) {
        absolute = QDir::cleanPath(QDir::currentPath() + u'/' + absolute);
    }
    return QDir::toNativeSeparators(absolute);
}

}  // namespace

bool WindowsChangesPath(const QString& path)
{
#ifdef Q_OS_WIN
    const QString native = NativeAbsolute(path);
    return FullPath(native).compare(native, Qt::CaseInsensitive) != 0;
#else
    Q_UNUSED(path);
    return false;
#endif
}

bool QtChangesPath(const QString& path)
{
#ifdef Q_OS_WIN
    const QString native = NativeAbsolute(path);
    QString full = FullPath(native);
    if (native.endsWith(u' ')) {
        full += u' ';  // as Qt does
    }
    return full.compare(native, Qt::CaseInsensitive) != 0;
#else
    Q_UNUSED(path);
    return false;
#endif
}

QString NameChangedByWindowsText()
{
    return QCoreApplication::translate("Paths",
                                       "Its name ends with a dot or a space, which Windows takes "
                                       "for another name: rename it first.");
}

}  // namespace tsuzuku
