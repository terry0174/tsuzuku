#include "vfs/Vfs.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>

#include "diagnostics/LogCategories.h"
#include "utils/NaturalSort.h"

namespace tsuzuku {

namespace {

bool HasArchiveExtension(const VfsPath& path)
{
    return KindFromFileName(path.GetName()) == NodeKind::Archive;
}

}  // namespace

Vfs::Vfs(IVfsBackend& file_system) : file_system_(file_system) {}

Vfs::Vfs(IVfsBackend& file_system, IVfsBackend& archives)
    : file_system_(file_system), archives_(&archives)
{
}

VfsData Vfs::Read(const VfsPath& path, qint64 max_size)
{
    if (!path.inner.isEmpty()) {
        if (archives_ == nullptr) {
            return VfsData{{}, VfsError{VfsError::Kind::Unsupported, path, QString()}};
        }
        return archives_->Read(path, max_size);
    }
    return file_system_.Read(path, max_size);
}

VfsListing Vfs::List(const VfsPath& container, const SortOptions& sort)
{
    QElapsedTimer timer;
    timer.start();
    VfsListing listing = ListUnsorted(container);
    if (listing.error) {
        qCInfo(lcVfs).noquote() << "Cannot list:" << listing.error->ToLogString();
        return listing;
    }
    const qint64 list_ms = timer.elapsed();
    SortNodes(listing.nodes, sort);
    qCDebug(lcVfs).noquote() << QStringLiteral("Listed %1: %2 items in %3 ms, sorted in %4 ms")
                                    .arg(container.ToDisplayString())
                                    .arg(listing.nodes.size())
                                    .arg(list_ms)
                                    .arg(timer.elapsed() - list_ms);
    return listing;
}

VfsListing Vfs::ListUnsorted(const VfsPath& container)
{
    if (!container.inner.isEmpty()) {
        if (archives_ == nullptr) {
            return VfsListing{{}, VfsError{VfsError::Kind::Unsupported, container, QString()}};
        }
        return archives_->List(container);
    }
    if (archives_ != nullptr && HasArchiveExtension(container)) {
        VfsListing listing = archives_->List(container);
        if (!listing.error || listing.error->kind != VfsError::Kind::NotAFile) {
            return listing;
        }
        // A folder with an archive's extension: listed as a folder.
    }
    VfsListing listing = file_system_.List(container);
    // Without the archive backend, an archive is a file that cannot be listed.
    if (listing.error && listing.error->kind == VfsError::Kind::NotAFolder &&
        HasArchiveExtension(container)) {
        listing.error->kind = VfsError::Kind::Unsupported;
    }
    return listing;
}

std::optional<VfsPath> Vfs::Parse(const QString& text) const
{
    QString path = text.trimmed();
    if (path.isEmpty()) {
        return std::nullopt;
    }
    if (path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        path = QUrl(path).toLocalFile();
        if (path.isEmpty()) {
            return std::nullopt;  // not a local file URL
        }
    }
    path = QDir::cleanPath(QFileInfo(QDir::fromNativeSeparators(path)).absoluteFilePath());
    if (archives_ == nullptr || QFileInfo::exists(path)) {
        return VfsPath{path, QString()};
    }
    // Inside an archive, perhaps: from the left, the first file with an
    // archive's extension is the archive, the rest the path inside it.
    for (qsizetype slash = path.indexOf(u'/'); slash >= 0; slash = path.indexOf(u'/', slash + 1)) {
        const VfsPath prefix{path.left(slash), QString()};
        if (HasArchiveExtension(prefix) && QFileInfo(prefix.host).isFile()) {
            return VfsPath{prefix.host, path.mid(slash + 1)};
        }
    }
    return VfsPath{path, QString()};
}

std::optional<VfsPath> Vfs::Parent(const VfsPath& location) const
{
    return location.GetParent();
}

std::optional<VfsPath> Vfs::NextSibling(const VfsPath& location, const SortOptions& sort)
{
    return Sibling(location, sort, 1);
}

std::optional<VfsPath> Vfs::PreviousSibling(const VfsPath& location, const SortOptions& sort)
{
    return Sibling(location, sort, -1);
}

std::optional<VfsPath> Vfs::NearestFolderWithImages(const VfsPath& location, int step,
                                                    const SortOptions& sort,
                                                    const std::atomic<bool>* cancelled)
{
    const auto given_up = [cancelled] {
        return cancelled != nullptr && cancelled->load();
    };
    const std::optional<VfsPath> parent = location.GetParent();
    if (!parent || step == 0 || given_up()) {
        return std::nullopt;
    }
    const VfsListing listing = List(*parent, sort);
    const QList<VfsNode>& nodes = listing.nodes;
    qsizetype index = -1;
    for (qsizetype i = 0; i < nodes.size(); ++i) {
        if (IsSameLocation(nodes[i].path, location)) {
            index = i;
        }
    }
    if (index < 0) {
        return std::nullopt;
    }
    // The containers come first in the listing: going on past them meets
    // only files, which are passed.
    for (qsizetype i = index + step; i >= 0 && i < nodes.size(); i += step) {
        const VfsNode& node = nodes[i];
        if (!node.IsContainer()) {
            continue;
        }
        if (node.kind == NodeKind::Archive && archives_ == nullptr) {
            continue;  // archives cannot be read
        }
        if (given_up()) {
            return std::nullopt;
        }
        // Unsorted: only whether it has an image counts.
        const VfsListing content = ListUnsorted(node.path);
        if (content.error) {
            qCInfo(lcVfs).noquote() << "Passing, cannot list:" << content.error->ToLogString();
            continue;
        }
        const bool has_images =
            std::any_of(content.nodes.cbegin(), content.nodes.cend(),
                        [](const VfsNode& item) { return item.kind == NodeKind::Image; });
        if (has_images) {
            return node.path;
        }
        qCDebug(lcVfs).noquote() << "Passing, no images:" << node.path.ToDisplayString();
    }
    return std::nullopt;
}

std::optional<VfsPath> Vfs::FindCover(const VfsPath& folder, std::optional<VfsError>* error)
{
    // The first image and container by name, found in one pass over the
    // unsorted listing: a large folder is not sorted just for its cover.
    const NaturalCollator collator;
    VfsPath current = folder;
    for (int depth = 0; depth <= kCoverDepth; ++depth) {
        const VfsListing listing = ListUnsorted(current);
        if (listing.error) {
            qCDebug(lcVfs).noquote() << "No cover:" << listing.error->ToLogString();
            if (depth == 0 && error != nullptr) {
                *error = *listing.error;
            }
            return std::nullopt;
        }
        const VfsNode* image = nullptr;
        const VfsNode* container = nullptr;
        for (const VfsNode& node : listing.nodes) {
            const bool is_container = node.kind == NodeKind::Folder ||
                                      (node.kind == NodeKind::Archive && archives_ != nullptr);
            const VfsNode** first = node.kind == NodeKind::Image ? &image
                                    : is_container               ? &container
                                                                 : nullptr;
            if (first != nullptr &&
                (*first == nullptr || collator.Compare(node.name, (*first)->name) < 0)) {
                *first = &node;
            }
        }
        if (image != nullptr) {
            return image->path;
        }
        if (container == nullptr) {
            return std::nullopt;
        }
        current = container->path;
    }
    return std::nullopt;
}

std::optional<VfsPath> Vfs::Sibling(const VfsPath& location, const SortOptions& sort, int step)
{
    const std::optional<VfsPath> parent = location.GetParent();
    if (!parent) {
        return std::nullopt;
    }
    const VfsListing listing = List(*parent, sort);
    QList<VfsPath> containers;
    for (const VfsNode& node : listing.nodes) {
        if (node.IsContainer()) {
            containers.append(node.path);
        }
    }
    for (qsizetype i = 0; i < containers.size(); ++i) {
        if (IsSameLocation(containers[i], location)) {
            const qsizetype sibling = i + step;
            if (sibling < 0 || sibling >= containers.size()) {
                return std::nullopt;
            }
            return containers[sibling];
        }
    }
    return std::nullopt;
}

}  // namespace tsuzuku
