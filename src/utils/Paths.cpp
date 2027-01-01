#include "utils/Paths.h"

#include <QByteArrayView>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QStringDecoder>
#include <QStringList>

#include <algorithm>

#ifdef Q_OS_WIN
#include <string>

#include <windows.h>
#else
#include <dirent.h>

#include <cstring>
#endif

namespace tsuzuku {

#ifdef Q_OS_WIN
namespace {

// GetFullPathName()'s path: what Windows makes of path; path itself when it
// cannot say.
QString FullPath(const QString& native)
{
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
#endif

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

namespace {

// Whether name is one Windows keeps for a device, with an extension too:
// Windows 10 takes aux.jpg for \\.\aux (docs/milestones/
// M33-interface-languages.md, R4-U47). The names of Microsoft's "Naming
// Files, Paths, and Namespaces", and the console's.
bool IsWindowsDeviceName(const QString& name)
{
    QString base = name.section(u'.', 0, 0);
    while (base.endsWith(u' ')) {
        base.chop(1);  // "aux .jpg" too
    }
    base = base.toUpper();
    static const QStringList kDevices = [] {
        QStringList devices{QStringLiteral("CON"),    QStringLiteral("PRN"),
                            QStringLiteral("AUX"),    QStringLiteral("NUL"),
                            QStringLiteral("CONIN$"), QStringLiteral("CONOUT$")};
        for (const QString& port : {QStringLiteral("COM"), QStringLiteral("LPT")}) {
            for (const QChar digit : QStringLiteral("0123456789\u00B9\u00B2\u00B3")) {
                devices << port + digit;
            }
        }
        return devices;
    }();
    return kDevices.contains(base);
}

}  // namespace

QString NameChangedByWindowsText(const QString& path)
{
    // A name of the path that Windows keeps for a device; or else, as M31
    // found, a name ending with a dot or a space. Told by the names, with
    // either separator: Windows keeps a space at the end of a folder's name
    // inside a path, and its check (QtChangesPath()) does not say which name
    // it changed (code review).
    const QStringList names = QString(path).replace(u'\\', u'/').split(u'/', Qt::SkipEmptyParts);
    if (std::any_of(names.cbegin(), names.cend(), IsWindowsDeviceName)) {
        return QCoreApplication::translate(
            "Paths",
            "Its name is reserved by Windows for a device (such as CON or AUX): rename "
            "it first.");
    }
    return QCoreApplication::translate("Paths",
                                       "Its name ends with a dot or a space, which Windows takes "
                                       "for another name: rename it first.");
}

NamesNotUtf8 FindNamesNotUtf8(const QString& folder, bool hidden)
{
    NamesNotUtf8 names;
#ifdef Q_OS_WIN
    Q_UNUSED(folder);
    Q_UNUSED(hidden);
#else
    DIR* dir = ::opendir(QFile::encodeName(folder).constData());
    if (dir == nullptr) {
        return names;
    }
    while (const dirent* entry = ::readdir(dir)) {
        // POSIX lets d_name go past the end of its array: its length by
        // strlen(), as Qt's QFileSystemIterator takes it.
        const QByteArrayView name(entry->d_name, qsizetype(std::strlen(entry->d_name)));
        if (name == QByteArrayView(".") || name == QByteArrayView("..") ||
            name.startsWith(QByteArrayView("._")) || (!hidden && name.startsWith('.'))) {
            continue;
        }
#ifdef DT_SOCK
        if (entry->d_type == DT_CHR || entry->d_type == DT_BLK || entry->d_type == DT_FIFO ||
            entry->d_type == DT_SOCK) {
            continue;  // left out of the listings (QDirListing::IteratorFlag::ExcludeOther)
        }
#endif
        if (name.isValidUtf8()) {
            continue;
        }
        ++names.count;
        // As QFileSystemIterator decodes it: part of a character at the end is
        // kept back for more bytes, no error.
        QStringDecoder decoder(QStringDecoder::Utf8);
        const QString decoded = decoder(name);
        if (!decoder.hasError()) {
            names.cut << decoded;
        }
    }
    ::closedir(dir);
#endif
    return names;
}

QString NamesNotUtf8Text(int count)
{
    return count == 1 ? QCoreApplication::translate("Paths",
                                                    "It holds an item whose name is not UTF-8: "
                                                    "convert its name first (the User Guide "
                                                    "tells how).")
                      : QCoreApplication::translate("Paths",
                                                    "It holds %1 items whose names are not UTF-8: "
                                                    "convert their names first (the User Guide "
                                                    "tells how).")
                            .arg(QString::number(count));
}

}  // namespace tsuzuku
