#include "ui/ErrorText.h"

#include <QCoreApplication>
#include <QStringList>

#include "archive/ArchiveFactory.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

// The format of an encrypted archive: the first word of the detail
// (VfsError::Kind::Encrypted), when it is a format's name. Empty otherwise,
// as for a library's message.
QString EncryptedFormat(const VfsError& error)
{
    const QString first = error.detail.section(u' ', 0, 0);
    for (const ArchiveFormat format :
         {ArchiveFormat::Zip, ArchiveFormat::Rar, ArchiveFormat::SevenZip, ArchiveFormat::Tar}) {
        if (first == ArchiveFormatName(format)) {
            return first;
        }
    }
    return QString();
}

QString Rar4SolidText()
{
    // libarchive cannot read them (docs/milestones/M17-rar-7z.md, 待確認問題 8).
    return QCoreApplication::translate("ErrorText",
                                       "Solid RAR archives older than RAR 5 are not supported");
}

// Whether the detail says no more than the reason: an encrypted RAR's or
// 7z's format, a solid RAR 4 (docs/milestones/M17-rar-7z.md, 實作時的決定 11).
bool DetailInReason(const VfsError& error)
{
    switch (error.kind) {
        case VfsError::Kind::Encrypted:
            return !error.detail.isEmpty() && error.detail == EncryptedFormat(error);
        case VfsError::Kind::Unsupported:
            return error.detail == kRar4SolidDetail;
        case VfsError::Kind::NotFound:
        case VfsError::Kind::AccessDenied:
        case VfsError::Kind::NotAFolder:
        case VfsError::Kind::NotAFile:
        case VfsError::Kind::TooLarge:
        case VfsError::Kind::OutOfMemory:
        case VfsError::Kind::Corrupt:
        case VfsError::Kind::DataCorrupt:
        case VfsError::Kind::UnsupportedMethod:
        case VfsError::Kind::Busy:
        case VfsError::Kind::Other:
            break;
    }
    return false;
}

}  // namespace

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
            case VfsError::Kind::OutOfMemory:
                return QCoreApplication::translate("ErrorText", "Out of memory");
            case VfsError::Kind::Unsupported:
                if (error.read_error->detail == kRar4SolidDetail) {
                    return Rar4SolidText();  // its pages, its cover
                }
                return QCoreApplication::translate("ErrorText", "Not supported yet");
            case VfsError::Kind::Corrupt:
                return QCoreApplication::translate("ErrorText", "Corrupt archive");
            case VfsError::Kind::DataCorrupt:
                return QCoreApplication::translate("ErrorText", "Corrupt data in the archive");
            case VfsError::Kind::Encrypted: {
                // Passwords are not supported (docs/milestones/M17-rar-7z.md,
                // 加密的 ZIP、RAR、7z).
                const QString format = EncryptedFormat(*error.read_error);
                if (format == ArchiveFormatName(ArchiveFormat::Zip)) {
                    return QCoreApplication::translate(
                        "ErrorText", "Encrypted: password-protected ZIP files are not supported");
                }
                if (!format.isEmpty()) {
                    return QCoreApplication::translate("ErrorText",
                                                       "Encrypted: %1 encryption is not supported")
                        .arg(format);
                }
                return QCoreApplication::translate("ErrorText", "Encrypted: not supported");
            }
            case VfsError::Kind::UnsupportedMethod:
                // The detail names the method, e.g. "Deflate64 (method 9)".
                return QCoreApplication::translate("ErrorText", "Compression method not supported");
            case VfsError::Kind::Busy:
                return QCoreApplication::translate("ErrorText", "In use by a file operation");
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
            return QCoreApplication::translate("ErrorText", "Larger than the image size limit");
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
    if (!error.read_error) {
        return error.message;
    }
    return DetailInReason(*error.read_error) ? QString() : error.read_error->detail;
}

QString ListingDetail(const VfsError& error)
{
    // ListingErrorText() names an unsupported archive's format.
    const bool in_reason = DetailInReason(error) || error.kind == VfsError::Kind::Unsupported;
    return in_reason ? QString() : error.detail;
}

bool IsUnsupported(const LoadError& error)
{
    if (error.read_error) {
        return IsUnsupported(*error.read_error);
    }
    switch (error.reason) {
        case LoadError::Reason::UnsupportedFormat:
            return true;
        // Not an image, or a damaged one; a limit of the settings.
        case LoadError::Reason::ReadFailed:
        case LoadError::Reason::UnknownFormat:
        case LoadError::Reason::TooLarge:
        case LoadError::Reason::Corrupt:
        case LoadError::Reason::OutOfMemory:
        case LoadError::Reason::Other:
            break;
    }
    return false;
}

bool IsUnsupported(const VfsError& error)
{
    switch (error.kind) {
        case VfsError::Kind::Encrypted:  // passwords are not supported
        case VfsError::Kind::Unsupported:
        case VfsError::Kind::UnsupportedMethod:
            return true;
        case VfsError::Kind::NotFound:
        case VfsError::Kind::AccessDenied:
        case VfsError::Kind::NotAFolder:
        case VfsError::Kind::NotAFile:
        case VfsError::Kind::TooLarge:
        case VfsError::Kind::OutOfMemory:
        case VfsError::Kind::Corrupt:
        case VfsError::Kind::DataCorrupt:
        case VfsError::Kind::Busy:
        case VfsError::Kind::Other:
            break;
    }
    return false;
}

bool IsTooLarge(const LoadError& error)
{
    if (error.read_error) {
        return IsTooLarge(*error.read_error);
    }
    switch (error.reason) {
        case LoadError::Reason::TooLarge:  // the pixel limit of the settings
            return true;
        // Errors; memory running out is not a limit of the settings.
        case LoadError::Reason::ReadFailed:
        case LoadError::Reason::UnknownFormat:
        case LoadError::Reason::UnsupportedFormat:
        case LoadError::Reason::Corrupt:
        case LoadError::Reason::OutOfMemory:
        case LoadError::Reason::Other:
            break;
    }
    return false;
}

bool IsTooLarge(const VfsError& error)
{
    switch (error.kind) {
        case VfsError::Kind::TooLarge:
            return true;
        case VfsError::Kind::NotFound:
        case VfsError::Kind::AccessDenied:
        case VfsError::Kind::NotAFolder:
        case VfsError::Kind::NotAFile:
        case VfsError::Kind::OutOfMemory:
        case VfsError::Kind::Unsupported:
        case VfsError::Kind::Corrupt:
        case VfsError::Kind::DataCorrupt:
        case VfsError::Kind::Encrypted:
        case VfsError::Kind::UnsupportedMethod:
        case VfsError::Kind::Busy:
        case VfsError::Kind::Other:
            break;
    }
    return false;
}

QString FailureIconName(const LoadError& error)
{
    if (error.read_error) {
        return FailureIconName(*error.read_error);
    }
    if (IsUnsupported(error)) {
        return QStringLiteral("unsupported");
    }
    return IsTooLarge(error) ? QStringLiteral("too-large") : QStringLiteral("image-error");
}

QString FailureIconName(const VfsError& error)
{
    if (error.kind == VfsError::Kind::Busy) {
        return QStringLiteral("image");  // to be opened once the operation ends
    }
    if (IsUnsupported(error)) {
        return QStringLiteral("unsupported");
    }
    return IsTooLarge(error) ? QStringLiteral("too-large") : QStringLiteral("image-error");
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
            // The detail is the archive's format, or a solid RAR 4; or a folder
            // whose name Windows changes.
            if (error.detail == kNameChangedByWindowsDetail) {
                return NameChangedByWindowsText(error.path.host);
            }
            if (error.detail == kRar4SolidDetail) {
                return Rar4SolidText();
            }
            return error.detail.isEmpty()
                       ? QCoreApplication::translate("ErrorText", "Not supported yet")
                       : QCoreApplication::translate("ErrorText",
                                                     "Archive format not supported (%1)")
                             .arg(error.detail);
        case VfsError::Kind::Corrupt:
            return QCoreApplication::translate("ErrorText", "Corrupt archive");
        case VfsError::Kind::TooLarge:
            return QCoreApplication::translate("ErrorText", "Too large");
        case VfsError::Kind::OutOfMemory:
            return QCoreApplication::translate("ErrorText", "Out of memory");
        case VfsError::Kind::Encrypted: {
            // The names encrypted too (RAR, 7z): the archive cannot be listed.
            const QString format = EncryptedFormat(error);
            if (format == ArchiveFormatName(ArchiveFormat::Zip)) {
                return QCoreApplication::translate(
                    "ErrorText", "Password-protected ZIP files are not supported");
            }
            if (!format.isEmpty()) {
                return QCoreApplication::translate("ErrorText",
                                                   "Encrypted %1 archives are not supported")
                    .arg(format);
            }
            return QCoreApplication::translate("ErrorText", "Encrypted archives are not supported");
        }
        case VfsError::Kind::Busy:
            return QCoreApplication::translate("ErrorText", "In use by a file operation");
        case VfsError::Kind::NotAFile:  // not from listing
        case VfsError::Kind::DataCorrupt:
        case VfsError::Kind::UnsupportedMethod:
        case VfsError::Kind::Other:
            break;
    }
    return QCoreApplication::translate("ErrorText", "Cannot read");
}

QString SiblingNotFoundText(int step, const SiblingResult& result)
{
    if (result.in_results) {
        // At the ends of the search results browsed (docs/milestones/
        // M29-search-covers-sort.md, M29-02).
        return step > 0
                   ? QCoreApplication::translate("ErrorText", "This is the last search result")
                   : QCoreApplication::translate("ErrorText", "This is the first search result");
    }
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
