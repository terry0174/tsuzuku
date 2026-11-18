#include "vfs/Vfs.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>

#include "diagnostics/LogCategories.h"
#include "utils/NaturalSort.h"

namespace tsuzuku {

Vfs::Vfs(IVfsBackend& file_system) : file_system_(file_system) {}

VfsData Vfs::Read(const VfsPath& path, qint64 max_size)
{
    if (!path.inner.isEmpty()) {
        // Reading inside archives comes with the archive backend (M9).
        return VfsData{{}, VfsError{VfsError::Kind::Unsupported, path, QString()}};
    }
    return file_system_.Read(path, max_size);
}

VfsListing Vfs::List(const VfsPath& container, const SortOptions& sort)
{
    if (!container.inner.isEmpty()) {
        // Paths inside archives come with the archive backend (M9).
        VfsListing listing;
        listing.error = VfsError{VfsError::Kind::Unsupported, container, QString()};
        qCInfo(lcVfs).noquote() << "Cannot list:" << listing.error->ToLogString();
        return listing;
    }
    QElapsedTimer timer;
    timer.start();
    VfsListing listing = file_system_.List(container);
    if (listing.error) {
        // Until archives are supported, the file system backend sees an
        // archive as a file.
        if (listing.error->kind == VfsError::Kind::NotAFolder &&
            KindFromFileName(container.GetName()) == NodeKind::Archive) {
            listing.error->kind = VfsError::Kind::Unsupported;
        }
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
                                                    const SortOptions& sort)
{
    const std::optional<VfsPath> parent = location.GetParent();
    if (!parent || step == 0) {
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
        if (nodes[i].kind != NodeKind::Folder) {
            continue;  // an archive (until M9), or a file
        }
        // Unsorted: only whether it has an image counts.
        const VfsListing content = file_system_.List(nodes[i].path);
        const bool has_images =
            std::any_of(content.nodes.cbegin(), content.nodes.cend(),
                        [](const VfsNode& node) { return node.kind == NodeKind::Image; });
        if (!content.error && has_images) {
            return nodes[i].path;
        }
    }
    return std::nullopt;
}

std::optional<VfsPath> Vfs::FindCover(const VfsPath& folder)
{
    // The first image and subfolder by name, found in one pass over the
    // unsorted listing: a large folder is not sorted just for its cover.
    const NaturalCollator collator;
    VfsPath current = folder;
    for (int depth = 0; depth <= kCoverDepth && current.inner.isEmpty(); ++depth) {
        const VfsListing listing = file_system_.List(current);
        if (listing.error) {
            qCDebug(lcVfs).noquote() << "No cover:" << listing.error->ToLogString();
            return std::nullopt;
        }
        const VfsNode* image = nullptr;
        const VfsNode* subfolder = nullptr;
        for (const VfsNode& node : listing.nodes) {
            const VfsNode** first = node.kind == NodeKind::Image    ? &image
                                    : node.kind == NodeKind::Folder ? &subfolder
                                                                    : nullptr;
            if (first != nullptr &&
                (*first == nullptr || collator.Compare(node.name, (*first)->name) < 0)) {
                *first = &node;
            }
        }
        if (image != nullptr) {
            return image->path;
        }
        if (subfolder == nullptr) {
            return std::nullopt;
        }
        current = subfolder->path;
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
