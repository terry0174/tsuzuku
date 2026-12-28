#include "vfs/FileSystemBackend.h"

#include <QDir>
#include <QDirListing>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QTimeZone>

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

#include "archive/SharedFile.h"
#include "utils/Paths.h"

#ifdef Q_OS_WIN
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#endif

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
#ifdef Q_OS_WIN
    // As Qt lists it (M22's review: a folder whose name ends with a space,
    // or past 260 characters, was taken as another or as missing).
    const fs::path path(WindowsPath(container.host));
#else
    const fs::path path = QFileInfo(container.host).filesystemFilePath();
#endif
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

// Why an existing file could not be opened. QFile reports only a message, so
// the file is opened once more with the system's API to get the error code.
VfsError::Kind OpenFailureKind(const QString& path)
{
#ifdef Q_OS_WIN
    const std::wstring native = WindowsPath(path);  // as Qt opened it (M22's review)
    const HANDLE handle = CreateFileW(native.c_str(), GENERIC_READ,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                                      nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle != INVALID_HANDLE_VALUE) {
        CloseHandle(handle);
        return VfsError::Kind::Other;
    }
    return KindFromErrorCode(
        std::error_code(static_cast<int>(GetLastError()), std::system_category()));
#else
    const int descriptor = ::open(QFile::encodeName(path).constData(), O_RDONLY | O_CLOEXEC);
    if (descriptor >= 0) {
        ::close(descriptor);
        return VfsError::Kind::Other;
    }
    return KindFromErrorCode(std::error_code(errno, std::generic_category()));
#endif
}

// What macOS leaves on other file systems, never listed, also where it is
// not hidden (Windows): .DS_Store, and the ._ files of the resource forks
// (docs/milestones/M29-search-covers-sort.md, 設計重點 6).
bool IsNeverListed(const QString& name)
{
    return name == QLatin1String(".DS_Store") || name.startsWith(QLatin1String("._"));
}

// Whether an item is hidden, as the system marks it (system_hidden); on
// Unix also by its name starting with a dot. macOS's listing gives Qt the
// system's flag (UF_HIDDEN) only, which it then takes as all there is to know
// and never looks at the name (docs/milestones/M30-startup-history.md,
// M30-24). On Windows a dot is no mark of hidden.
bool IsHiddenItem([[maybe_unused]] const QString& name, bool system_hidden)
{
#ifdef Q_OS_WIN
    return system_hidden;
#else
    return system_hidden || name.startsWith(u'.');
#endif
}

#ifdef Q_OS_WIN
// A hidden item that is the system's too (desktop.ini, Thumbs.db, the
// recycle bin): not listed when the hidden ones are.
bool IsSystemItem(const QString& path)
{
    const DWORD attributes = GetFileAttributesW(WindowsPath(path).c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_SYSTEM) != 0;
}
#endif

// The items of container. With details, their sizes and dates too: on Linux
// that asks the file system about each item (stat), which is slow on network
// drives and WSL's /mnt/c; their names and kinds come with the listing
// (docs/milestones/M21-post-1.0-fixes.md). With hidden, the hidden items
// too, marked. stop is asked before each item.
VfsListing ListFolder(const VfsPath& container, bool details, bool hidden,
                      const IVfsBackend::StopRequested& stop)
{
    VfsListing listing;
    // Windows would list the folder of the name without the dot at its end
    // (docs/milestones/M31-bug-fixes.md).
    if (QtChangesPath(container.host)) {
        listing.error =
            VfsError{VfsError::Kind::Unsupported, container, kNameChangedByWindowsDetail};
        return listing;
    }
    // Hidden files only when asked for; "." and ".." never; ExcludeOther also
    // leaves out devices, pipes and sockets.
    QDirListing::IteratorFlags flags = QDirListing::IteratorFlag::ExcludeOther;
    if (hidden) {
        flags |= QDirListing::IteratorFlag::IncludeHidden;
    }
    for (const QDirListing::DirEntry& entry : QDirListing(container.host, flags)) {
        if (stop && stop()) {
            return listing;  // incomplete: the caller asks stop as well
        }
        VfsNode node;
        node.name = entry.fileName();
        if (IsNeverListed(node.name)) {
            continue;
        }
        node.path = VfsPath{JoinPath(container.host, node.name), QString()};
        node.hidden = hidden && IsHiddenItem(node.name, entry.isHidden());
#ifdef Q_OS_WIN
        if (node.hidden && IsSystemItem(node.path.host)) {
            continue;
        }
#endif
        if (entry.isDir()) {
            node.kind = NodeKind::Folder;
        } else {
            node.kind = KindFromFileName(node.name);
            if (details) {
                node.size = entry.size();
            }
        }
        if (details) {
            node.modified = entry.lastModified(QTimeZone::UTC);
        }
        listing.nodes.append(std::move(node));
    }
    if (listing.nodes.isEmpty()) {
        listing.error = DiagnoseEmptyListing(container);
    }
    return listing;
}

// Qt names an item whose name only ends in part of a character by the rest of
// its name (NamesNotUtf8::cut): those nodes go, one for each such item. The
// item that has that name, if any, stays: the node of its kind.
void DropCutNames(const QString& folder, const QStringList& cut, QList<VfsNode>& nodes)
{
    QHash<QString, int> counts;
    for (const QString& name : cut) {
        ++counts[name];
    }
    for (auto it = counts.cbegin(); it != counts.cend(); ++it) {
        const QString& name = it.key();
        int left = it.value();
        const QFileInfo item(JoinPath(folder, name));
        bool keep = !name.isEmpty() && (item.exists() || item.isSymLink());
        const bool is_folder = item.isDir();
        nodes.removeIf([&](const VfsNode& node) {
            if (node.name != name) {
                return false;
            }
            if (keep && (node.kind == NodeKind::Folder) == is_folder) {
                keep = false;
                return false;
            }
            return left-- > 0;
        });
    }
}

}  // namespace

VfsData FileSystemBackend::Read(const VfsPath& path, qint64 max_size)
{
    const QFileInfo info(path.host);
    if (info.isDir()) {
        return VfsData{{}, VfsError{VfsError::Kind::NotAFile, path, QString()}};
    }
    // Others may still rename, move and delete it while it is read (docs/
    // milestones/M29-search-covers-sort.md, 設計重點 7).
    QFile file;
    VfsError error;
    if (!OpenSharedForReading(file, path.host, &error)) {
        const VfsError::Kind kind =
            info.exists() ? OpenFailureKind(path.host) : VfsError::Kind::NotFound;
        return VfsData{{}, VfsError{kind, path, error.detail}};
    }
    const qint64 size = file.size();
    if (size > max_size) {
        return VfsData{{},
                       VfsError{VfsError::Kind::TooLarge, path,
                                QStringLiteral("%1 bytes, more than %2").arg(size).arg(max_size)}};
    }
    QByteArray bytes = file.readAll();
    if (file.error() != QFileDevice::NoError) {
        return VfsData{{}, VfsError{VfsError::Kind::Other, path, file.errorString()}};
    }
    return VfsData{std::move(bytes), std::nullopt};
}

VfsData FileSystemBackend::ReadHead(const VfsPath& path, qint64 size)
{
    const QFileInfo info(path.host);
    if (info.isDir()) {
        return VfsData{{}, VfsError{VfsError::Kind::NotAFile, path, QString()}};
    }
    QFile file;  // as Read() opens it
    VfsError error;
    if (!OpenSharedForReading(file, path.host, &error)) {
        const VfsError::Kind kind =
            info.exists() ? OpenFailureKind(path.host) : VfsError::Kind::NotFound;
        return VfsData{{}, VfsError{kind, path, error.detail}};
    }
    QByteArray bytes = file.read(std::max<qint64>(size, 0));
    if (file.error() != QFileDevice::NoError) {
        return VfsData{{}, VfsError{VfsError::Kind::Other, path, file.errorString()}};
    }
    return VfsData{std::move(bytes), std::nullopt};
}

VfsListing FileSystemBackend::List(const VfsPath& container)
{
    const bool hidden = show_hidden_;
    VfsListing listing = ListFolder(container, true, hidden, {});
    if (!listing.error) {
        // Left out by Qt or listed by another name, told to the user (docs/
        // milestones/M31-bug-fixes.md); not for ListNames(), which the folder
        // tree and the covers ask often.
        const NamesNotUtf8 names = FindNamesNotUtf8(container.host, hidden);
        listing.names_not_utf8 = names.count;
        DropCutNames(container.host, names.cut, listing.nodes);
    }
    return listing;
}

VfsListing FileSystemBackend::ListNames(const VfsPath& container, const StopRequested& stop)
{
    return ListFolder(container, false, show_hidden_, stop);
}

std::optional<VfsNode> FileSystemBackend::HiddenItem(const VfsPath& path)
{
    if (show_hidden_ || !path.inner.isEmpty()) {
        return std::nullopt;  // listed as the others, or not on the disk
    }
    const QFileInfo info(path.host);
    if (!info.exists() || !IsHiddenItem(info.fileName(), info.isHidden()) ||
        IsNeverListed(info.fileName())) {
        return std::nullopt;
    }
#ifdef Q_OS_WIN
    if (IsSystemItem(path.host)) {
        return std::nullopt;
    }
#endif
    VfsNode node;
    node.path = VfsPath{path.host, QString()};
    node.name = info.fileName();
    node.hidden = true;
    if (info.isDir()) {
        node.kind = NodeKind::Folder;
    } else {
        node.kind = KindFromFileName(node.name);
        node.size = info.size();
    }
    node.modified = info.lastModified(QTimeZone::UTC);
    return node;
}

bool FileSystemBackend::IsOnlyInTheCloud(const VfsPath& path)
{
#ifdef Q_OS_WIN
    // OneDrive's placeholders are RECALL_ON_DATA_ACCESS (docs/milestones/
    // M25-fixes-and-release.md, measured). Not RECALL_ON_OPEN: it has the
    // value of FILE_ATTRIBUTE_EA, which files with extended attributes have.
    constexpr DWORD kInTheCloud = FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS | FILE_ATTRIBUTE_OFFLINE;
    const DWORD attributes = GetFileAttributesW(WindowsPath(path.host).c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & kInTheCloud) != 0;
#else
    static_cast<void>(path);
    return false;
#endif
}

}  // namespace tsuzuku
