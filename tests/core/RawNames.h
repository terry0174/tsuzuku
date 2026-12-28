#pragma once

// Items named by bytes that are not UTF-8, which Linux takes (unzip leaves the
// Shift-JIS names of a Japanese ZIP so): Qt cannot name them, so they are
// made, found and removed by their bytes (docs/milestones/M31-bug-fixes.md).
// Not on Windows, whose names are UTF-16, nor macOS, whose file systems refuse
// such names.

#include <QByteArray>
#include <QFile>
#include <QString>

#ifndef Q_OS_WIN
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace tsuzuku::test {

// テスト.jpg in Shift-JIS.
inline const QByteArray kShiftJisName("\x83\x65\x83\x58\x83\x67.jpg");

inline QByteArray RawPath(const QString& folder, const QByteArray& name)
{
    return QFile::encodeName(folder) + '/' + name;
}

// A file of three bytes.
inline bool MakeRawFile(const QString& folder, const QByteArray& name)
{
    const int descriptor =
        ::open(RawPath(folder, name).constData(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
    if (descriptor < 0) {
        return false;
    }
    const bool written = ::write(descriptor, "raw", 3) == 3;
    return ::close(descriptor) == 0 && written;
}

inline bool MakeRawFolder(const QString& folder, const QByteArray& name)
{
    return ::mkdir(RawPath(folder, name).constData(), 0755) == 0;
}

inline bool RawExists(const QString& folder, const QByteArray& name)
{
    struct stat status{};
    return ::lstat(RawPath(folder, name).constData(), &status) == 0;
}

// Removes the file or empty folder, which QTemporaryDir cannot (QDir does not
// list it), so that its folder goes too.
inline void RemoveRaw(const QString& folder, const QByteArray& name)
{
    const QByteArray path = RawPath(folder, name);
    if (::unlink(path.constData()) != 0) {
        ::rmdir(path.constData());
    }
}

}  // namespace tsuzuku::test
#endif
