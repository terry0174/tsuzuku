#include "ui/ErrorText.h"

#include <QCoreApplication>
#include <QStringList>

namespace tsuzuku {

QString ReasonText(const LoadError& error)
{
    if (error.read_error) {
        switch (error.read_error->kind) {
            case VfsError::Kind::NotFound:
                return QCoreApplication::translate("ErrorText", "File not found");
            case VfsError::Kind::AccessDenied:
                return QCoreApplication::translate("ErrorText", "Access denied");
            case VfsError::Kind::NotAFile:
                return QCoreApplication::translate("ErrorText", "Not a file");
            case VfsError::Kind::TooLarge:
                return QCoreApplication::translate("ErrorText", "The file is too large");
            case VfsError::Kind::Unsupported:
                return QCoreApplication::translate("ErrorText", "Not supported yet");
            case VfsError::Kind::Corrupt:
                return QCoreApplication::translate("ErrorText", "Corrupt archive");
            case VfsError::Kind::DataCorrupt:
                return QCoreApplication::translate("ErrorText", "Corrupt data in the archive");
            case VfsError::Kind::Encrypted:
                // Passwords come in M17.
                return QCoreApplication::translate("ErrorText",
                                                   "Encrypted: passwords are not supported yet");
            case VfsError::Kind::UnsupportedMethod:
                // The detail names the method, e.g. "Deflate64 (method 9)".
                return QCoreApplication::translate("ErrorText", "Compression method not supported");
            case VfsError::Kind::NotAFolder:
            case VfsError::Kind::Other:
                break;
        }
        return QCoreApplication::translate("ErrorText", "Cannot read the file");
    }
    switch (error.reason) {
        case LoadError::Reason::ReadFailed:
            return QCoreApplication::translate("ErrorText", "Cannot read the file");
        case LoadError::Reason::UnknownFormat:
            return QCoreApplication::translate("ErrorText", "Unknown format");
        case LoadError::Reason::UnsupportedFormat:
            return QCoreApplication::translate("ErrorText", "Format not supported");
        case LoadError::Reason::TooLarge:
            return QCoreApplication::translate("ErrorText", "More pixels than the limit");
        case LoadError::Reason::Corrupt:
            return QCoreApplication::translate("ErrorText", "Corrupt file");
        case LoadError::Reason::OutOfMemory:
            return QCoreApplication::translate("ErrorText", "Out of memory");
        case LoadError::Reason::Other:
            break;
    }
    return QCoreApplication::translate("ErrorText", "Other error");
}

QString FormatAndDecoder(const LoadError& error)
{
    QStringList parts;
    for (const QString& part : {error.detected_format, error.decoder}) {
        if (!part.isEmpty()) {
            parts << part;
        }
    }
    return parts.join(QStringLiteral(" · "));
}

QString Detail(const LoadError& error)
{
    return error.read_error ? error.read_error->detail : error.message;
}

QString StageText(LoadError::Stage stage)
{
    switch (stage) {
        case LoadError::Stage::Read:
            return QCoreApplication::translate("ErrorText", "Reading");
        case LoadError::Stage::Decode:
            return QCoreApplication::translate("ErrorText", "Decoding");
        case LoadError::Stage::Scale:
            return QCoreApplication::translate("ErrorText", "Scaling");
    }
    return QString();
}

QString ListingErrorText(const VfsError& error)
{
    switch (error.kind) {
        case VfsError::Kind::NotFound:
            return QCoreApplication::translate("ErrorText", "Not found");
        case VfsError::Kind::AccessDenied:
            return QCoreApplication::translate("ErrorText", "Access denied");
        case VfsError::Kind::NotAFolder:
            return QCoreApplication::translate("ErrorText", "Not a folder");
        case VfsError::Kind::Unsupported:
            // The detail is the archive's format (RAR, 7z, TAR: M17).
            return error.detail.isEmpty()
                       ? QCoreApplication::translate("ErrorText", "Not supported yet")
                       : QCoreApplication::translate("ErrorText",
                                                     "Archive format not supported (%1)")
                             .arg(error.detail);
        case VfsError::Kind::Corrupt:
            return QCoreApplication::translate("ErrorText", "Corrupt archive");
        case VfsError::Kind::TooLarge:
            return QCoreApplication::translate("ErrorText", "Too large");
        case VfsError::Kind::NotAFile:  // not from listing
        case VfsError::Kind::DataCorrupt:
        case VfsError::Kind::Encrypted:
        case VfsError::Kind::UnsupportedMethod:
        case VfsError::Kind::Other:
            break;
    }
    return QCoreApplication::translate("ErrorText", "Cannot read");
}

QString SiblingNotFoundText(int step, const SiblingResult& result)
{
    switch (result.failure) {
        case SiblingFailure::AtEnd:
            break;
        case SiblingFailure::AtRoot:
            return QCoreApplication::translate(
                "ErrorText", "This is the top level: there are no folders beside it");
        case SiblingFailure::ParentNotListed:
            return QCoreApplication::translate("ErrorText", "Cannot list the folder above: %1")
                .arg(result.error ? ListingErrorText(*result.error)
                                  : QCoreApplication::translate("ErrorText", "Cannot read"));
        case SiblingFailure::NotInParent:
            return QCoreApplication::translate("ErrorText",
                                               "This folder is no longer in the folder above");
    }
    return step > 0 ? QCoreApplication::translate("ErrorText", "This is the last folder")
                    : QCoreApplication::translate("ErrorText", "This is the first folder");
}

}  // namespace tsuzuku
