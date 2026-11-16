#include "vfs/VfsError.h"

namespace tsuzuku {

namespace {

QString KindText(VfsError::Kind kind)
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
        case VfsError::Kind::Unsupported:
            return QStringLiteral("Not supported");
        case VfsError::Kind::Other:
            break;
    }
    return QStringLiteral("Cannot read");
}

}  // namespace

QString VfsError::ToLogString() const
{
    QString text = QStringLiteral("%1: %2").arg(KindText(kind), path.ToDisplayString());
    if (!detail.isEmpty()) {
        text += QStringLiteral(" (%1)").arg(detail);
    }
    return text;
}

}  // namespace tsuzuku
