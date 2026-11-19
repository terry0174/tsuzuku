#include "archive/ArchiveFactory.h"

#include <QFile>
#include <QFileInfo>

#include "archive/ZipReader.h"

namespace tsuzuku {

ArchiveFormat SniffArchiveFormat(QByteArrayView header)
{
    // ZIP: a local file header, the end of an empty archive, or the marker of
    // a spanned archive.
    for (const QByteArrayView zip : {QByteArrayView("PK\x03\x04"), QByteArrayView("PK\x05\x06"),
                                     QByteArrayView("PK\x07\x08")}) {
        if (header.startsWith(zip)) {
            return ArchiveFormat::Zip;
        }
    }
    if (header.startsWith("Rar!\x1A\x07")) {  // RAR 1.5 to 4, and RAR 5
        return ArchiveFormat::Rar;
    }
    if (header.startsWith("7z\xBC\xAF\x27\x1C")) {
        return ArchiveFormat::SevenZip;
    }
    // TAR: "ustar" in the first header (POSIX and GNU).
    if (header.size() >= 262 && header.sliced(257, 5) == QByteArrayView("ustar")) {
        return ArchiveFormat::Tar;
    }
    return ArchiveFormat::Unknown;
}

QString ArchiveFormatName(ArchiveFormat format)
{
    switch (format) {
        case ArchiveFormat::Zip:
            return QStringLiteral("ZIP");
        case ArchiveFormat::Rar:
            return QStringLiteral("RAR");
        case ArchiveFormat::SevenZip:
            return QStringLiteral("7z");
        case ArchiveFormat::Tar:
            return QStringLiteral("TAR");
        case ArchiveFormat::Unknown:
            break;
    }
    return QString();
}

std::unique_ptr<ArchiveReader> ArchiveFactory::Open(const QString& path,
                                                    const ArchiveOptions& options, VfsError* error)
{
    *error = VfsError{VfsError::Kind::Other, VfsPath{path, QString()}, QString()};
    const QFileInfo info(path);
    if (!info.exists()) {
        error->kind = VfsError::Kind::NotFound;
        return nullptr;
    }
    if (info.isDir()) {
        error->kind = VfsError::Kind::NotAFile;
        return nullptr;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        error->kind = file.error() == QFileDevice::PermissionsError ? VfsError::Kind::AccessDenied
                                                                    : VfsError::Kind::Other;
        error->detail = file.errorString();
        return nullptr;
    }
    const ArchiveFormat format = SniffArchiveFormat(file.read(kArchiveHeaderSize));
    file.close();
    switch (format) {
        case ArchiveFormat::Rar:
        case ArchiveFormat::SevenZip:
        case ArchiveFormat::Tar:
            error->kind = VfsError::Kind::Unsupported;
            error->detail = ArchiveFormatName(format);
            return nullptr;
        case ArchiveFormat::Zip:
        case ArchiveFormat::Unknown:
            break;
    }
    return ZipReader::Open(path, options, error);
}

}  // namespace tsuzuku
