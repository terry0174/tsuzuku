#include "archive/SharedFile.h"

#include <QDir>
#include <QFile>
#include "utils/Paths.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <fcntl.h>
#include <io.h>
#include <windows.h>

#include <cstdint>
#include <string>
#endif

namespace tsuzuku {

#ifdef Q_OS_WIN

std::optional<void*> OpenSharedFile(const QString& path, VfsError* error)
{
    const HANDLE handle = CreateFileW(WindowsPath(path).c_str(), GENERIC_READ,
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

bool OpenSharedForReading(QFile& file, const QString& path, VfsError* error)
{
    const std::optional<void*> handle = OpenSharedFile(path, error);
    if (!handle) {
        return false;
    }
    // QFile takes a descriptor of the C runtime: made from the handle, which
    // closing the descriptor closes too.
    const int descriptor = _open_osfhandle(reinterpret_cast<std::intptr_t>(*handle), _O_RDONLY);
    if (descriptor == -1) {
        CloseHandle(*handle);
        error->kind = VfsError::Kind::Other;
        error->detail = QStringLiteral("No descriptor for the file's handle");
        return false;
    }
    if (!file.open(descriptor, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        error->kind = VfsError::Kind::Other;
        error->detail = file.errorString();
        _close(descriptor);
        return false;
    }
    return true;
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

bool OpenSharedForReading(QFile& file, const QString& path, VfsError* error)
{
    file.setFileName(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error->kind = !file.exists()                                  ? VfsError::Kind::NotFound
                      : file.error() == QFileDevice::PermissionsError ? VfsError::Kind::AccessDenied
                                                                      : VfsError::Kind::Other;
        error->detail = file.errorString();
        return false;
    }
    return true;
}

#endif

}  // namespace tsuzuku
