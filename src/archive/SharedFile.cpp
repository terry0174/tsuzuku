#include "archive/SharedFile.h"

#include <QDir>
#include <QFile>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <string>
#endif

namespace tsuzuku {

#ifdef Q_OS_WIN

namespace {

// The path for CreateFileW(): native separators, and the prefix for long
// paths, which Windows otherwise refuses past MAX_PATH characters.
std::wstring NativePath(const QString& path)
{
    QString native = QDir::toNativeSeparators(path);
    if (native.size() >= MAX_PATH - 12) {
        native = native.startsWith(QStringLiteral("\\\\"))
                     ? QStringLiteral("\\\\?\\UNC\\") + native.mid(2)
                     : QStringLiteral("\\\\?\\") + native;
    }
    return native.toStdWString();
}

}  // namespace

std::optional<void*> OpenSharedFile(const QString& path, VfsError* error)
{
    const HANDLE handle = CreateFileW(NativePath(path).c_str(), GENERIC_READ,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) {
        const DWORD code = GetLastError();
        error->kind = code == ERROR_FILE_NOT_FOUND || code == ERROR_PATH_NOT_FOUND
                          ? VfsError::Kind::NotFound
                      : code == ERROR_ACCESS_DENIED ? VfsError::Kind::AccessDenied
                                                    : VfsError::Kind::Other;
        error->detail = qt_error_string(static_cast<int>(code));
        return std::nullopt;
    }
    return handle;
}

std::optional<QByteArray> ReadFileStart(const QString& path, qint64 max_size, VfsError* error)
{
    const std::optional<void*> handle = OpenSharedFile(path, error);
    if (!handle) {
        return std::nullopt;
    }
    QByteArray bytes(max_size, Qt::Uninitialized);
    DWORD read = 0;
    const BOOL ok = ReadFile(*handle, bytes.data(), static_cast<DWORD>(max_size), &read, nullptr);
    const DWORD code = GetLastError();
    CloseHandle(*handle);
    if (!ok) {
        error->kind = VfsError::Kind::Other;
        error->detail = qt_error_string(static_cast<int>(code));
        return std::nullopt;
    }
    bytes.truncate(static_cast<qsizetype>(read));
    return bytes;
}

#else

std::optional<QByteArray> ReadFileStart(const QString& path, qint64 max_size, VfsError* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error->kind = !file.exists()                                  ? VfsError::Kind::NotFound
                      : file.error() == QFileDevice::PermissionsError ? VfsError::Kind::AccessDenied
                                                                      : VfsError::Kind::Other;
        error->detail = file.errorString();
        return std::nullopt;
    }
    return file.read(max_size);
}

#endif

}  // namespace tsuzuku
