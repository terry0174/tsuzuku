#include "ui/ThumbnailModel.h"

#include <QDir>
#include <QFileInfo>

namespace tsuzuku {

namespace {

const QString kFolderIconKey = QStringLiteral("/");

// Types whose icon differs from file to file (programs, shortcuts, icon
// files): looked up for each file instead of once per extension.
bool HasOwnIcon(const QString& extension)
{
    return extension == u"exe" || extension == u"lnk" || extension == u"ico" || extension == u"url";
}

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

void ThumbnailModel::SetNodes(QList<VfsNode> nodes)
{
    beginResetModel();
    nodes_ = std::move(nodes);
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

QVariant ThumbnailModel::data(const QModelIndex& index, int role) const
{
    const VfsNode* node = index.isValid() ? GetNode(index.row()) : nullptr;
    if (node == nullptr) {
        return {};
    }
    switch (role) {
        case Qt::DisplayRole:
        case Qt::ToolTipRole:  // the view shortens long names
            return node->name;
        case Qt::DecorationRole:
            return IconFor(*node);
        case PathRole:
            return QVariant::fromValue(node->path);
        case KindRole:
            return int(node->kind);
        default:
            return {};
    }
}

QIcon ThumbnailModel::IconFor(const VfsNode& node) const
{
    const bool folder = node.kind == NodeKind::Folder;
    QString key = kFolderIconKey;
    QString lookup;  // the file the system is asked about
    if (!folder) {
        const QString extension = QFileInfo(node.name).suffix().toLower();
        if (HasOwnIcon(extension)) {
            key = node.path.host;  // a path: never equal to an extension
            lookup = node.path.host;
        } else {
            // By type, through a file name that does not exist: a real file
            // may get the marks that version control or cloud storage tools
            // add (TortoiseGit, OneDrive), drawn at the wrong size when the
            // icon is enlarged.
            key = extension;
            lookup = QDir::temp().filePath(QStringLiteral("tsuzuku-file-type") +
                                           (extension.isEmpty() ? QString() : u'.' + extension));
        }
    }
    const auto cached = icons_.constFind(key);
    if (cached != icons_.cend()) {
        return *cached;
    }
    QIcon icon = folder ? icon_provider_->icon(QAbstractFileIconProvider::Folder)
                        : icon_provider_->icon(QFileInfo(lookup));
    if (icon.isNull()) {
        icon = icon_provider_->icon(QAbstractFileIconProvider::File);
    }
    icons_.insert(key, icon);
    return icon;
}

}  // namespace tsuzuku
