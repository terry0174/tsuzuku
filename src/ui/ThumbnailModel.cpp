#include "ui/ThumbnailModel.h"

#include <QFileInfo>

namespace tsuzuku {

namespace {

const QString kFolderIconKey = QStringLiteral("/");

}  // namespace

ThumbnailModel::ThumbnailModel(QObject* parent) : QAbstractListModel(parent) {}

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
    const QString key = folder ? kFolderIconKey : QFileInfo(node.name).suffix().toLower();
    const auto cached = icons_.constFind(key);
    if (cached != icons_.cend()) {
        return *cached;
    }
    QIcon icon = folder ? icon_provider_.icon(QAbstractFileIconProvider::Folder)
                        : icon_provider_.icon(QFileInfo(node.path.host));
    if (icon.isNull()) {
        icon = icon_provider_.icon(QAbstractFileIconProvider::File);
    }
    icons_.insert(key, icon);
    return icon;
}

}  // namespace tsuzuku
