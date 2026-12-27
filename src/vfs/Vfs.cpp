#include "vfs/Vfs.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QUrl>

#include <algorithm>
#include <exception>
#include <new>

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

VfsData Vfs::ReadHead(const VfsPath& path, qint64 size)
{
    if (!path.inner.isEmpty()) {
        if (archives_ == nullptr) {
            return VfsData{{}, VfsError{VfsError::Kind::Unsupported, path, QString()}};
        }
        return archives_->ReadHead(path, size);
    }
    return file_system_.ReadHead(path, size);
}

bool Vfs::IsOnlyInTheCloud(const VfsPath& path)
{
    // Inside an archive: the archive's file is what is read.
    return file_system_.IsOnlyInTheCloud(VfsPath{path.host, QString()});
}

std::optional<VfsNode> Vfs::HiddenItem(const VfsPath& path)
{
    if (!path.inner.isEmpty()) {
        return std::nullopt;  // archives list everything they hold
    }
    return file_system_.HiddenItem(path);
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
                                    .arg(container.ToDisplayString(),
                                         QString::number(listing.nodes.size()),
                                         QString::number(list_ms),
                                         QString::number(timer.elapsed() - list_ms));
    return listing;
}

VfsError Vfs::ThrownError(const VfsPath& path, const std::exception* exception)
{
    const bool memory = dynamic_cast<const std::bad_alloc*>(exception) != nullptr;
    VfsError error{memory ? VfsError::Kind::OutOfMemory : VfsError::Kind::Other, path,
                   exception != nullptr ? QString::fromLocal8Bit(exception->what())
                                        : QStringLiteral("unknown exception")};
    qCWarning(lcVfs).noquote() << QStringLiteral("Listing failed: %1").arg(error.ToLogString());
    return error;
}

VfsListing Vfs::Caught(const VfsPath& container, const std::function<VfsListing()>& list)
{
    try {
        return list();
    } catch (const std::exception& exception) {
        return VfsListing{{}, ThrownError(container, &exception)};
    } catch (...) {
        return VfsListing{{}, ThrownError(container, nullptr)};
    }
}

VfsListing Vfs::ListContainers(const VfsPath& container, const SortOptions& sort)
{
    QElapsedTimer timer;
    timer.start();
    VfsListing listing = ListUnsorted(container);
    if (listing.error) {
        qCInfo(lcVfs).noquote() << "Cannot list:" << listing.error->ToLogString();
        return listing;
    }
    const qint64 list_ms = timer.elapsed();
    const qsizetype items = listing.nodes.size();
    listing.nodes.removeIf([](const VfsNode& node) { return !node.IsContainer(); });
    SortNodes(listing.nodes, sort);
    qCDebug(lcVfs).noquote()
        << QStringLiteral(
               "Listed %1: %2 items in %3 ms, its %4 folders and archives sorted in %5 ms")
               .arg(container.ToDisplayString(), QString::number(items), QString::number(list_ms),
                    QString::number(listing.nodes.size()),
                    QString::number(timer.elapsed() - list_ms));
    return listing;
}

VfsListing Vfs::ListUnsorted(const VfsPath& container, bool names_only,
                             const IVfsBackend::StopRequested& stop)
{
    const auto list = [&container, names_only, &stop](IVfsBackend& backend) {
        return names_only ? backend.ListNames(container, stop) : backend.List(container);
    };
    if (!container.inner.isEmpty()) {
        if (archives_ == nullptr) {
            return VfsListing{{}, VfsError{VfsError::Kind::Unsupported, container, QString()}};
        }
        return list(*archives_);
    }
    if (archives_ != nullptr && HasArchiveExtension(container)) {
        VfsListing listing = list(*archives_);
        if (!listing.error || listing.error->kind != VfsError::Kind::NotAFile) {
            return listing;
        }
        // A folder with an archive's extension: listed as a folder.
    }
    VfsListing listing = list(file_system_);
    // Without the archive backend, an archive is a file that cannot be listed.
    if (listing.error && listing.error->kind == VfsError::Kind::NotAFolder &&
        HasArchiveExtension(container)) {
        listing.error->kind = VfsError::Kind::Unsupported;
    }
    return listing;
}

std::optional<VfsPath> Vfs::Parse(const QString& text) const
{
    // The spaces around it only tell whether it is blank: a name can end with
    // one (a full-width space, docs/milestones/M31-bug-fixes.md).
    if (text.trimmed().isEmpty()) {
        return std::nullopt;
    }
    QString path = text;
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

std::optional<VfsPath> Vfs::ParseTyped(const QString& text, const VfsPath& base) const
{
    // As typed (a name can end with a full-width space); not there, without
    // the spaces around it, as pasted with them (docs/milestones/
    // M31-bug-fixes.md).
    const std::optional<VfsPath> typed = ParseTypedAsGiven(text, base);
    if (typed && QFileInfo::exists(typed->host)) {
        return typed;
    }
    return ParseTypedAsGiven(text.trimmed(), base);  // blank: nothing
}

std::optional<VfsPath> Vfs::ParseTypedAsGiven(const QString& text, const VfsPath& base) const
{
    QString path = text;
    if (path.size() >= 2 && path.startsWith(u'"') && path.endsWith(u'"')) {
        path = path.mid(1, path.size() - 2);
    }
    if (path.trimmed().isEmpty()) {
        return std::nullopt;
    }
    if (path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive)) {
        return Parse(path);
    }
    path = QDir::fromNativeSeparators(path);
#ifdef Q_OS_WIN
    // D: and D:漫畫: from the root of the drive. \漫畫: from the root of
    // the drive shown (not \\server\share, a network path).
    if (path.size() >= 2 && path.at(1) == u':' && path.at(0).unicode() < 0x80 &&
        path.at(0).isLetter() && (path.size() == 2 || path.at(2) != u'/')) {
        path.insert(2, u'/');
    } else if (path.startsWith(u'/') && !path.startsWith(QStringLiteral("//")) &&
               base.host.size() >= 2 && base.host.at(1) == u':') {
        path.prepend(base.host.left(2));
    }
#endif
    if (QDir::isRelativePath(path) && !base.host.isEmpty()) {
        path = JoinPath(base.inner.isEmpty() ? base.host : JoinPath(base.host, base.inner), path);
    }
    return Parse(path);
}

std::optional<VfsPath> Vfs::Parent(const VfsPath& location) const
{
    return location.GetParent();
}

SiblingResult Vfs::NextSibling(const VfsPath& location, const SortOptions& sort)
{
    return Sibling(location, sort, 1);
}

SiblingResult Vfs::PreviousSibling(const VfsPath& location, const SortOptions& sort)
{
    return Sibling(location, sort, -1);
}

std::optional<VfsPath> Vfs::FindCover(const VfsPath& folder, std::optional<VfsError>* error,
                                      const IVfsBackend::StopRequested& stop,
                                      bool* only_in_the_cloud, bool numbers_by_value)
{
    // The first image and container by name, found in one pass over the
    // unsorted listing: a large folder is not sorted just for its cover. Names
    // and kinds are enough (M20-R3, docs/milestones/M21-post-1.0-fixes.md).
    const NaturalCollator collator(numbers_by_value);
    VfsPath current = folder;
    for (int depth = 0; depth <= kCoverDepth; ++depth) {
        const VfsListing listing = ListUnsorted(current, true, stop);
        if (stop && stop()) {
            return std::nullopt;  // no longer wanted; the listing may be incomplete
        }
        if (listing.error) {
            qCDebug(lcVfs).noquote() << "No cover:" << listing.error->ToLogString();
            // Held off, a level down too: not "no cover" (M24-R5).
            if ((depth == 0 || listing.error->kind == VfsError::Kind::Busy) && error != nullptr) {
                *error = *listing.error;
            }
            return std::nullopt;
        }
        const VfsNode* cover = nullptr;         // an image named cover
        const VfsNode* folder_image = nullptr;  // one named folder
        const VfsNode* image = nullptr;
        const VfsNode* container = nullptr;
        for (const VfsNode& node : listing.nodes) {
            if (node.hidden) {
                continue;  // the same covers whether they are shown or not (設計重點 3.4)
            }
            const bool is_container = node.kind == NodeKind::Folder ||
                                      (node.kind == NodeKind::Archive && archives_ != nullptr);
            const bool is_image = node.kind == NodeKind::Image;
            const VfsNode** first = !is_image ? (is_container ? &container : nullptr)
                                    : HasBaseName(node.name, QLatin1StringView("cover")) ? &cover
                                    : HasBaseName(node.name, QLatin1StringView("folder"))
                                        ? &folder_image
                                        : &image;
            if (first != nullptr &&
                (*first == nullptr || collator.Compare(node.name, (*first)->name) < 0)) {
                *first = &node;
            }
        }
        for (const VfsNode* taken : {cover, folder_image, image}) {
            if (taken != nullptr) {
                return taken->path;
            }
        }
        if (container == nullptr) {
            return std::nullopt;
        }
        if (container->kind == NodeKind::Archive && container->path.inner.isEmpty() &&
            IsOnlyInTheCloud(container->path)) {
            qCDebug(lcVfs).noquote()
                << "No cover: only in the cloud:" << QDir::toNativeSeparators(container->path.host);
            if (only_in_the_cloud != nullptr) {
                *only_in_the_cloud = true;
            }
            return std::nullopt;
        }
        current = container->path;
    }
    return std::nullopt;
}

std::optional<bool> Vfs::HoldsImages(const VfsPath& folder, const IVfsBackend::StopRequested& stop)
{
    const VfsListing listing = ListUnsorted(folder, true, stop);
    if (stop && stop()) {
        return std::nullopt;  // no longer wanted; the listing may be incomplete
    }
    if (listing.error) {
        qCDebug(lcVfs).noquote() << "No images looked for:" << listing.error->ToLogString();
        return false;
    }
    return HasOwnImages(listing.nodes);
}

SiblingResult Vfs::Sibling(const VfsPath& location, const SortOptions& sort, int step)
{
    SiblingResult result;
    const std::optional<VfsPath> parent = location.GetParent();
    if (!parent) {
        result.failure = SiblingFailure::AtRoot;
        return result;
    }
    const VfsListing listing = List(*parent, sort);
    if (listing.error) {
        result.failure = SiblingFailure::ParentNotListed;
        result.error = listing.error;
        return result;
    }
    QList<VfsPath> containers;
    for (const VfsNode& node : listing.nodes) {
        if (node.IsContainer()) {
            containers.append(node.path);
        }
    }
    for (qsizetype i = 0; i < containers.size(); ++i) {
        if (IsSameLocation(containers[i], location)) {
            const qsizetype sibling = i + step;
            if (sibling >= 0 && sibling < containers.size()) {
                result.folder = containers[sibling];
            }
            return result;  // or at the end
        }
    }
    result.failure = SiblingFailure::NotInParent;
    return result;
}

}  // namespace tsuzuku
