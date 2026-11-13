#include "vfs/FileSystemBackend.h"

#include <QDirListing>
#include <QFileInfo>
#include <QTimeZone>

#include <filesystem>
#include <system_error>

namespace tsuzuku {

namespace {

VfsError::Kind KindFromErrorCode(const std::error_code& code)
{
    if (code == std::errc::no_such_file_or_directory || code == std::errc::not_a_directory) {
        return VfsError::Kind::NotFound;
    }
    if (code == std::errc::permission_denied || code == std::errc::operation_not_permitted) {
        return VfsError::Kind::AccessDenied;
    }
    return VfsError::Kind::Other;
}

VfsError MakeError(const VfsPath& path, const std::error_code& code)
{
    // The message is in the system's language and code page.
    return VfsError{KindFromErrorCode(code), path, QString::fromLocal8Bit(code.message())};
}

// QDirListing does not report errors, so a folder that cannot be read looks
// empty. This tells a really empty folder from a missing one, a file, or one
// without permission.
std::optional<VfsError> DiagnoseEmptyListing(const VfsPath& container)
{
    namespace fs = std::filesystem;
    const fs::path path = QFileInfo(container.host).filesystemFilePath();
    std::error_code code;
    const fs::file_status status = fs::status(path, code);
    if (code) {
        return MakeError(container, code);
    }
    if (!fs::exists(status)) {
        return VfsError{VfsError::Kind::NotFound, container, QString()};
    }
    if (!fs::is_directory(status)) {
        return VfsError{VfsError::Kind::NotAFolder, container, QString()};
    }
    const fs::directory_iterator entries(path, code);
    if (code) {
        return MakeError(container, code);
    }
    return std::nullopt;
}

}  // namespace

VfsListing FileSystemBackend::List(const VfsPath& container)
{
    VfsListing listing;
    // Hidden files and "." and ".." are left out by default; ExcludeOther also
    // leaves out devices, pipes and sockets.
    for (const QDirListing::DirEntry& entry :
         QDirListing(container.host, QDirListing::IteratorFlag::ExcludeOther)) {
        VfsNode node;
        node.name = entry.fileName();
        node.path = VfsPath{JoinPath(container.host, node.name), QString()};
        if (entry.isDir()) {
            node.kind = NodeKind::Folder;
        } else {
            node.kind = KindFromFileName(node.name);
            node.size = entry.size();
        }
        node.modified = entry.lastModified(QTimeZone::UTC);
        listing.nodes.append(std::move(node));
    }
    if (listing.nodes.isEmpty()) {
        listing.error = DiagnoseEmptyListing(container);
    }
    return listing;
}

}  // namespace tsuzuku
