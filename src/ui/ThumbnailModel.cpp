#include "ui/ThumbnailModel.h"
#include "ui/PlainText.h"

#include <QCoreApplication>
#include <QDataStream>
#include <QDir>
#include <QFileInfo>
#include <QImage>
#include <QMimeData>
#include <QStringList>

#include "ui/ErrorText.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

const QString kFolderIconKey = QStringLiteral("/");

// Types whose icon differs from file to file (programs, shortcuts, icon
// files): looked up for each file instead of once per extension.
bool HasOwnIcon(const QString& extension)
{
    return extension == u"exe" || extension == u"lnk" || extension == u"ico" || extension == u"url";
}

// How a cut item is looked up: as the file system compares paths.
QString CutKey(const QString& path)
{
    const QString clean = QDir::cleanPath(path);
    return kPathCase == Qt::CaseInsensitive ? clean.toCaseFolded() : clean;
}

// What changes in a row when its thumbnail does.
const QList<int> kThumbnailRoles{ThumbnailModel::ThumbnailRole, ThumbnailModel::ThumbnailStateRole,
                                 ThumbnailModel::UnsupportedRole, ThumbnailModel::TooLargeRole,
                                 Qt::ToolTipRole};

}  // namespace

ThumbnailModel::ThumbnailModel(QObject* parent)
    : QAbstractListModel(parent), icon_provider_(std::make_unique<QFileIconProvider>())
{
}

void ThumbnailModel::SetIconProvider(std::unique_ptr<QAbstractFileIconProvider> provider)
{
    icon_provider_ = std::move(provider);
    icons_.clear();
}

void ThumbnailModel::SetThumbnailService(ThumbnailService* service)
{
    if (service_ == service) {
        return;
    }
    if (service_) {
        disconnect(service_, nullptr, this, nullptr);
    }
    service_ = service;
    if (service_) {
        connect(service_, &ThumbnailService::ThumbnailChanged, this,
                &ThumbnailModel::OnThumbnailChanged);
    }
    if (!nodes_.isEmpty()) {
        emit dataChanged(index(0), index(int(nodes_.size()) - 1), kThumbnailRoles);
    }
}

void ThumbnailModel::SetThumbnailBox(QSize box)
{
    if (box_ == box) {
        return;
    }
    box_ = box;
    if (!nodes_.isEmpty()) {
        emit dataChanged(index(0), index(int(nodes_.size()) - 1), kThumbnailRoles);
    }
}

QMimeData* ThumbnailModel::MimeOf(const QList<VfsPath>& paths)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream << qint64(QCoreApplication::applicationPid()) << qint32(paths.size());
    for (const VfsPath& path : paths) {
        stream << path.host << path.inner;
    }
    auto* data = new QMimeData;
    data->setData(QString::fromLatin1(kMimeType), bytes);
    return data;
}

void ThumbnailModel::MarkNotMovable(QMimeData* data)
{
    data->setData(QString::fromLatin1(kNotMovableMimeType), QByteArrayLiteral("1"));
}

bool ThumbnailModel::IsMovable(const QMimeData* data)
{
    return data != nullptr && !data->hasFormat(QString::fromLatin1(kNotMovableMimeType));
}

QList<VfsPath> ThumbnailModel::PathsOf(const QMimeData* data)
{
    if (data == nullptr || !data->hasFormat(QString::fromLatin1(kMimeType))) {
        return {};
    }
    const QByteArray bytes = data->data(QString::fromLatin1(kMimeType));
    QDataStream stream(bytes);
    qint64 process = 0;
    qint32 count = 0;
    stream >> process >> count;
    if (stream.status() != QDataStream::Ok || process != QCoreApplication::applicationPid() ||
        count < 0) {
        return {};  // another program's
    }
    QList<VfsPath> paths;
    for (qint32 i = 0; i < count; ++i) {
        VfsPath path;
        stream >> path.host >> path.inner;
        if (stream.status() != QDataStream::Ok) {
            return {};
        }
        paths << path;
    }
    return paths;
}

void ThumbnailModel::SetNodes(QList<VfsNode> nodes, QStringList folders)
{
    beginResetModel();
    nodes_ = std::move(nodes);
    folders_ = std::move(folders);
    drop_target_row_ = -1;
    rows_.clear();
    rows_.reserve(nodes_.size());
    for (qsizetype row = 0; row < nodes_.size(); ++row) {
        rows_.insert(nodes_[row].path, int(row));
    }
    endResetModel();
}

const VfsNode* ThumbnailModel::GetNode(int row) const
{
    if (row < 0 || row >= nodes_.size()) {
        return nullptr;
    }
    return &nodes_[row];
}

int ThumbnailModel::FindRow(const VfsPath& path) const
{
    // The same path as listed is found at once; one typed by the user (another
    // case on Windows) by going through the items.
    if (const int row = rows_.value(path, -1); row >= 0) {
        return row;
    }
    for (qsizetype row = 0; row < nodes_.size(); ++row) {
        if (IsSameLocation(nodes_[row].path, path)) {
            return int(row);
        }
    }
    return -1;
}

int ThumbnailModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : int(nodes_.size());
}

void ThumbnailModel::SetLastRead(std::optional<ReadingHistory::Entry> entry)
{
    const int before = last_read_ ? FindRow(last_read_->location) : -1;
    last_read_ = std::move(entry);
    const int after = last_read_ ? FindRow(last_read_->location) : -1;
    for (const int row : {before, after}) {
        if (row >= 0) {
            emit dataChanged(index(row), index(row),
                             {ReadingRole, ReadToTheEndRole, Qt::ToolTipRole});
        }
    }
}

bool ThumbnailModel::IsLastRead(const VfsNode& node) const
{
    return last_read_ && IsSameLocation(node.path, last_read_->location);
}

void ThumbnailModel::SetCutPaths(const QStringList& paths)
{
    QSet<QString> cut;
    for (const QString& path : paths) {
        cut.insert(CutKey(path));
    }
    if (cut == cut_) {
        return;
    }
    cut_ = std::move(cut);
    if (!nodes_.isEmpty()) {
        emit dataChanged(index(0), index(static_cast<int>(nodes_.size()) - 1), {CutRole});
    }
}

void ThumbnailModel::SetDropTargetRow(int row)
{
    if (row < 0 || row >= nodes_.size()) {
        row = -1;
    }
    if (row == drop_target_row_) {
        return;
    }
    const int before = drop_target_row_;
    drop_target_row_ = row;
    for (const int changed : {before, row}) {
        if (changed >= 0) {
            emit dataChanged(index(changed), index(changed), {DropTargetRole});
        }
    }
}

QVariant ThumbnailModel::data(const QModelIndex& index, int role) const
{
    const VfsNode* node = index.isValid() ? GetNode(index.row()) : nullptr;
    if (node == nullptr) {
        return {};
    }
    switch (role) {
        case Qt::DisplayRole:
        case Qt::EditRole:
            return node->name;
        case ReadingRole:
            return IsLastRead(*node) && !last_read_->finished ? QStringLiteral("%1 / %2")
                                                                    .arg(last_read_->page_index + 1)
                                                                    .arg(last_read_->page_count)
                                                              : QString();
        case ReadToTheEndRole:
            return IsLastRead(*node) && last_read_->finished;
        case DropTargetRole:
            return index.row() == drop_target_row_;
        case HiddenRole:
            return node->hidden;
        case FolderRole:
            return folders_.value(index.row());
        case CutRole:  // items in the file system only (not inside archives)
            return node->path.inner.isEmpty() && !cut_.isEmpty() &&
                   cut_.contains(CutKey(node->path.host));
        case Qt::ToolTipRole:  // the view shortens long names; and why a thumbnail failed
            return PlainToolTip(
                ToolTipOf(*node, ThumbnailOf(*node), !folders_.value(index.row()).isEmpty()));
        case Qt::DecorationRole:
            return IconFor(*node);
        case PathRole:
            return QVariant::fromValue(node->path);
        case KindRole:
            return int(node->kind);
        case ThumbnailRole: {
            const Thumbnail* thumbnail = ThumbnailOf(*node);
            return thumbnail != nullptr ? thumbnail->image : QImage();
        }
        case ThumbnailStateRole:
            return int(StateOf(*node, ThumbnailOf(*node)));
        case UnsupportedRole: {
            const Thumbnail* thumbnail = ThumbnailOf(*node);
            return thumbnail != nullptr && thumbnail->error && IsUnsupported(*thumbnail->error);
        }
        case TooLargeRole: {
            const Thumbnail* thumbnail = ThumbnailOf(*node);
            return thumbnail != nullptr && thumbnail->error && IsTooLarge(*thumbnail->error);
        }
        default:
            return {};
    }
}

Qt::ItemFlags ThumbnailModel::flags(const QModelIndex& index) const
{
    const Qt::ItemFlags flags = QAbstractListModel::flags(index);
    return index.isValid() ? flags | Qt::ItemIsEditable : flags;
}

bool ThumbnailModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role == Qt::EditRole && GetNode(index.row()) != nullptr) {
        emit NameEdited(index.row(), value.toString());
    }
    return false;  // unchanged until the folder is listed again
}

QIcon ThumbnailModel::IconFor(const VfsNode& node) const
{
    const bool folder = node.kind == NodeKind::Folder;
    const QString extension = folder ? QString() : QFileInfo(node.name).suffix().toLower();
    const bool own_icon = !folder && HasOwnIcon(extension) && node.path.inner.isEmpty();
    // A path: never equal to an extension.
    const QString key = folder ? kFolderIconKey : (own_icon ? node.path.host : extension);
    // Looked up first: the item views ask for every item each time they
    // draw it, and the name below takes about 0.3 ms to make (QDir::temp()
    // reads the long name of the temporary folder from the disk, M19.5).
    const auto cached = icons_.constFind(key);
    if (cached != icons_.cend()) {
        return *cached;
    }
    QIcon icon;
    if (folder) {
        icon = icon_provider_->icon(QAbstractFileIconProvider::Folder);
    } else if (own_icon) {
        icon = icon_provider_->icon(QFileInfo(node.path.host));
    } else {
        // By type, through a file name that does not exist: a real file may
        // get the marks that version control or cloud storage tools add
        // (TortoiseGit, OneDrive), drawn at the wrong size when the icon is
        // enlarged. An item in an archive has no file of its own (the host
        // is the archive).
        icon = icon_provider_->icon(
            QFileInfo(QDir::temp().filePath(QStringLiteral("tsuzuku-file-type") +
                                            (extension.isEmpty() ? QString() : u'.' + extension))));
    }
    if (icon.isNull()) {
        icon = icon_provider_->icon(QAbstractFileIconProvider::File);
    }
    icons_.insert(key, icon);
    return icon;
}

const Thumbnail* ThumbnailModel::ThumbnailOf(const VfsNode& node) const
{
    if (!service_ || !ThumbnailService::HasThumbnail(node)) {
        return nullptr;
    }
    return service_->Find(node, box_);
}

ThumbnailModel::ThumbnailState ThumbnailModel::StateOf(const VfsNode& node,
                                                       const Thumbnail* thumbnail) const
{
    if (!service_ || !ThumbnailService::HasThumbnail(node)) {
        return ThumbnailState::None;
    }
    if (thumbnail == nullptr) {
        return ThumbnailState::Loading;
    }
    if (!thumbnail->image.isNull()) {
        return ThumbnailState::Ready;
    }
    if (thumbnail->only_in_the_cloud) {
        return ThumbnailState::OnlyInTheCloud;
    }
    if (!thumbnail->error) {
        return ThumbnailState::NoCover;
    }
    // The archive itself, not its cover.
    return node.kind == NodeKind::Archive && thumbnail->error->path == node.path
               ? ThumbnailState::CannotOpen
               : ThumbnailState::Failed;
}

QString ThumbnailModel::ToolTipOf(const VfsNode& node, const Thumbnail* thumbnail,
                                  bool with_location) const
{
    QStringList lines{node.name};
    if (const std::optional<VfsPath> folder = node.path.GetParent(); with_location && folder) {
        // A result of a search of the subfolders: where it is, whole.
        lines << tr("Location: %1").arg(folder->ToDisplayString());
    }
    if (node.hidden) {
        lines << tr("Hidden item");  // what its mark says (設計重點 6)
    }
    if (IsLastRead(node)) {
        lines << (last_read_->finished
                      ? tr("Read to the end (%1 pages)").arg(last_read_->page_count)
                      : tr("Last read to page %1 of %2")
                            .arg(last_read_->page_index + 1)
                            .arg(last_read_->page_count));
    }
    if (node.name_unreadable) {
        // A name in an archive that could not be read at all (M31.5, ARC-06).
        lines << tr("The name cannot be read: listed by its place in the archive");
    }
    if (!node.undecoded_name.isEmpty()) {
        // A name in an archive with bytes that could not be decoded: they
        // are U+FFFD in the name; the bytes as stored, to look into
        // (docs/milestones/M9-zip-cbz.md, 檔名的編碼).
        lines << tr("The name cannot be decoded as %1: %2")
                     .arg(node.name_encoding,
                          QString::fromLatin1(node.undecoded_name.toHex(' ').toUpper()));
    }
    if (thumbnail != nullptr && thumbnail->error) {
        const LoadError& error = *thumbnail->error;
        if (node.IsContainer() && error.path != node.path) {
            lines
                << tr("Cannot read the cover %1: %2").arg(error.path.GetName(), ReasonText(error));
        } else if (node.kind == NodeKind::Archive) {
            lines << tr("Cannot open: %1").arg(ReasonText(error));
        } else {
            lines << tr("Cannot read: %1").arg(ReasonText(error));
        }
        for (const QString& line : {FormatAndDecoder(error), Detail(error)}) {
            if (!line.isEmpty()) {
                lines << line;
            }
        }
    } else if (thumbnail != nullptr && !thumbnail->warnings.isEmpty()) {
        lines << tr("Warnings:") << thumbnail->warnings;
    } else if (thumbnail != nullptr && thumbnail->only_in_the_cloud) {
        lines << tr("Only in the cloud: downloaded when opened");
    }
    return lines.join(u'\n');
}

void ThumbnailModel::OnThumbnailChanged(const VfsPath& path)
{
    const int row = rows_.value(path, -1);
    if (row >= 0) {
        emit dataChanged(index(row), index(row), kThumbnailRoles);
    }
}

}  // namespace tsuzuku
