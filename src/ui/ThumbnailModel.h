#pragma once

#include <QAbstractListModel>
#include <QFileIconProvider>
#include <QHash>
#include <QIcon>
#include <QList>

#include <memory>

#include "vfs/VfsNode.h"

namespace tsuzuku {

// The items of the current location for the thumbnail view: name, icon and
// tooltip (docs/project_plan.md, 縮圖模式). M3 shows the system's icons; M5
// adds the thumbnails and covers.
class ThumbnailModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        PathRole = Qt::UserRole + 1,  // VfsPath
        KindRole,                     // NodeKind, as an int
    };

    explicit ThumbnailModel(QObject* parent = nullptr);

    // Replaces the system's icon provider (for tests); forgets the icons.
    void SetIconProvider(std::unique_ptr<QAbstractFileIconProvider> provider);

    // Replaces all the items: a new location, or a new order.
    void SetNodes(QList<VfsNode> nodes);
    const QList<VfsNode>& GetNodes() const { return nodes_; }

    // The item at row; nullptr when out of range.
    const VfsNode* GetNode(int row) const;

    // The row of the item at path (see IsSameLocation); -1 when absent.
    int FindRow(const VfsPath& path) const;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    // The system's icon for the item, looked up once per kind and extension:
    // asking the system for every file would be slow in large folders.
    // Programs and shortcuts, whose icons differ, are looked up per file;
    // other files by type, without the file itself (no status marks).
    QIcon IconFor(const VfsNode& node) const;

    QList<VfsNode> nodes_;
    std::unique_ptr<QAbstractFileIconProvider> icon_provider_;
    mutable QHash<QString, QIcon> icons_;  // by lowercase extension or path; "/" for folders
};

}  // namespace tsuzuku
