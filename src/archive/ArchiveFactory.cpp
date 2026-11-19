#include "archive/ArchiveFactory.h"

#include <QFileInfo>

#include "archive/SharedFile.h"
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
    return Open(QFileInfo(path), options, error);
}

std::unique_ptr<ArchiveReader> ArchiveFactory::Open(const QFileInfo& file,
                                                    const ArchiveOptions& options, VfsError* error)
{
    const QString path = file.filePath();
    *error = VfsError{VfsError::Kind::Other, VfsPath{path, QString()}, QString()};
    if (file.isDir()) {
        error->kind = VfsError::Kind::NotAFile;
        return nullptr;
    }
    const std::optional<QByteArray> header = ReadFileStart(path, kArchiveHeaderSize, error);
    if (!header) {
        return nullptr;  // not found, or no access
    }
    const ArchiveFormat format = SniffArchiveFormat(*header);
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
    return ZipReader::Open(file, options, error);
}

}  // namespace tsuzuku
