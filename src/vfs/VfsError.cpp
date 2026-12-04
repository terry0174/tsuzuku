#include "vfs/VfsError.h"

namespace tsuzuku {

QString VfsError::KindName(Kind kind)
{
    switch (kind) {
        case VfsError::Kind::NotFound:
            return QStringLiteral("Not found");
        case VfsError::Kind::AccessDenied:
            return QStringLiteral("Access denied");
        case VfsError::Kind::NotAFolder:
            return QStringLiteral("Not a folder");
        case VfsError::Kind::NotAFile:
            return QStringLiteral("Not a file");
        case VfsError::Kind::TooLarge:
            return QStringLiteral("Too large");
        case VfsError::Kind::OutOfMemory:
            return QStringLiteral("Out of memory");
        case VfsError::Kind::Unsupported:
            return QStringLiteral("Not supported");
        case VfsError::Kind::Corrupt:
            return QStringLiteral("Corrupt archive");
        case VfsError::Kind::DataCorrupt:
            return QStringLiteral("Corrupt data");
        case VfsError::Kind::Encrypted:
            return QStringLiteral("Encrypted");
        case VfsError::Kind::UnsupportedMethod:
            return QStringLiteral("Compression method not supported");
        case VfsError::Kind::Busy:
            return QStringLiteral("In use by a file operation");
        case VfsError::Kind::Other:
            break;
    }
    return QStringLiteral("Cannot read");
}

QString VfsError::ToLogString() const
{
    QString text = QStringLiteral("%1: %2").arg(KindName(kind), path.ToDisplayString());
    if (!detail.isEmpty()) {
        text += QStringLiteral(" (%1)").arg(detail);
    }
    return text;
}

}  // namespace tsuzuku
