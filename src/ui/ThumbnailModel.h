#pragma once

#include <QAbstractListModel>
#include <QFileIconProvider>
#include <QHash>
#include <QIcon>
#include <QList>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QStringList>

#include <memory>
#include <optional>

#include "image/ThumbnailService.h"
#include "library/ReadingHistory.h"
#include "vfs/VfsNode.h"

class QMimeData;

namespace tsuzuku {

// The items of the current location for the thumbnail view: name, icon,
// thumbnail and tooltip (docs/project_plan.md, 縮圖模式). Images show their
// thumbnails and folders their covers, from a ThumbnailService; without one,
// and for archives and other files, the system's icons (as in M3). The model
// only reads the thumbnails: asking for them is up to the view
// (docs/milestones/M5-thumbnails.md, 延遲載入與取消).
class ThumbnailModel : public QAbstractListModel {
    Q_OBJECT

public:
    enum Role {
        PathRole = Qt::UserRole + 1,  // VfsPath
        KindRole,                     // NodeKind, as an int
        ThumbnailRole,                // QImage: the thumbnail or cover once made; null otherwise
        ThumbnailStateRole,           // ThumbnailState, as an int
        CutRole,                      // bool: cut to be moved, and not pasted yet
        // QString: the page read to of the book read last (SetLastRead()),
        // e.g. "45 / 180"; empty for the other items, and when it was read
        // to the end (ReadToTheEndRole).
        ReadingRole,
        // bool: the book read last, read to the end (docs/milestones/
        // M30-startup-history.md, M30-15): a check in place of its page.
        ReadToTheEndRole,
        // bool: the thumbnail failed (Failed, CannotOpen) on what is not
        // supported (IsUnsupported()), drawn with its own icon, not the error
        // icon (docs/milestones/M17-rar-7z.md, M17-02).
        UnsupportedRole,
        // bool: the thumbnail failed (Failed, CannotOpen) on a limit
        // (IsTooLarge()): an image of more pixels than the settings allow,
        // an archive larger than is read. Drawn with its own icon, not the
        // error icon (docs/milestones/M25-fixes-and-release.md, M25-02).
        TooLargeRole,
        // bool: the folder where items dragged would go (SetDropTargetRow(),
        // M18.3), drawn framed.
        DropTargetRole,
        // bool: a hidden item, shown (VfsNode::hidden; docs/milestones/
        // M29-search-covers-sort.md, 設計重點 6): drawn faint and marked.
        HiddenRole,
        // QString: a result of a search of the subfolders, where it is (設計
        // 重點 2.4: relative to the location searched, its name for those in
        // it); empty otherwise. Its tooltip says the whole path.
        FolderRole,
    };

    // The items dragged (M18.3): their paths, as this format, and back. With
    // the process: another Tsuzuku running takes none of them (as the
    // bookmarks' drags).
    static constexpr char kMimeType[] = "application/x-tsuzuku-items";
    static QMimeData* MimeOf(const QList<VfsPath>& paths);
    static QList<VfsPath> PathsOf(const QMimeData* data);
    // Items that are only bookmarked, not moved (the folder tree's drives,
    // the location and the folders holding it, docs/milestones/
    // M28.5-left-bar.md, M28.5-19): so marked, as a format of its own beside
    // their paths; every folder refuses them.
    static constexpr char kNotMovableMimeType[] = "application/x-tsuzuku-not-movable";
    static void MarkNotMovable(QMimeData* data);
    static bool IsMovable(const QMimeData* data);

    enum class ThumbnailState {
        None,        // no thumbnail: other files, or no service
        Loading,     // not made yet; a folder's or archive's cover not found yet
        Ready,       // ThumbnailRole has it
        Failed,      // the image, or a folder's or archive's cover, could not be loaded: see the
                     // tooltip
        NoCover,     // a folder or archive without images
        CannotOpen,  // an archive that cannot be opened: see the tooltip
        // Not read: the item, or what its cover is in, is only in the cloud
        // (docs/milestones/M25-fixes-and-release.md); see the tooltip
        OnlyInTheCloud,
    };

    explicit ThumbnailModel(QObject* parent = nullptr);

    // Replaces the system's icon provider (for tests); forgets the icons.
    void SetIconProvider(std::unique_ptr<QAbstractFileIconProvider> provider);

    // Where the thumbnails come from; null for the system's icons only.
    void SetThumbnailService(ThumbnailService* service);

    // The box, in pixels, of the thumbnails to show: the thumbnail size times
    // the screen's scale. Every row changes when it does.
    void SetThumbnailBox(QSize box);
    QSize GetThumbnailBox() const { return box_; }

    // Replaces all the items: a new location, or a new order.
    // folders: FolderRole of each node, for the results of a search of the
    // subfolders; none otherwise.
    void SetNodes(QList<VfsNode> nodes, QStringList folders = {});
    const QList<VfsNode>& GetNodes() const { return nodes_; }
    const QStringList& GetFolders() const { return folders_; }  // SetNodes()'s

    // The item at row; nullptr when out of range.
    const VfsNode* GetNode(int row) const;

    // The row of the item at path (see IsSameLocation); -1 when absent.
    int FindRow(const VfsPath& path) const;

    // The book read last, the first entry of the reading history
    // (docs/milestones/M10-progress-diagnostics.md, 縮圖上的標示): its item,
    // when listed, has the page read to (ReadingRole) and a line in its
    // tooltip; the items it is in have none. None: no item has.
    void SetLastRead(std::optional<ReadingHistory::Entry> entry);

    // The items cut to be moved (docs/milestones/M6.5-file-management.md),
    // from the clipboard: their paths in the file system. They stay marked
    // while other folders are listed.
    void SetCutPaths(const QStringList& paths);
    // The row of DropTargetRole; -1: none. Forgotten with the items.
    void SetDropTargetRow(int row);

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    // The names can be edited in the view (rename, M6-05). Editing does not
    // change the item here: NameEdited() asks for the rename, and the folder
    // is listed again once it is done.
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;

signals:
    // The name of the item at row was edited to name (confirmed in the view).
    void NameEdited(int row, const QString& name);

private:
    // The system's icon for the item, looked up once per kind and extension:
    // asking the system for every file would be slow in large folders.
    // Programs and shortcuts, whose icons differ, are looked up per file;
    // other files by type, without the file itself (no status marks).
    QIcon IconFor(const VfsNode& node) const;

    // The thumbnail of node, if made; null without a service or for kinds
    // that have none. Valid until the service changes its cache.
    const Thumbnail* ThumbnailOf(const VfsNode& node) const;
    ThumbnailState StateOf(const VfsNode& node, const Thumbnail* thumbnail) const;
    // Whether node is the book read last (SetLastRead()).
    bool IsLastRead(const VfsNode& node) const;
    // The name, then why the thumbnail failed or what its warnings are.
    QString ToolTipOf(const VfsNode& node, const Thumbnail* thumbnail,
                      bool with_location = false) const;
    void OnThumbnailChanged(const VfsPath& path);

    QList<VfsNode> nodes_;
    QStringList folders_;       // SetNodes(): FolderRole
    QHash<VfsPath, int> rows_;  // by path, for FindRow() and OnThumbnailChanged()
    std::unique_ptr<QAbstractFileIconProvider> icon_provider_;
    mutable QHash<QString, QIcon> icons_;  // by lowercase extension or path; "/" for folders
    QPointer<ThumbnailService> service_;
    QSize box_;
    QSet<QString> cut_;  // the cut items, by CutKey() of their paths
    int drop_target_row_ = -1;
    std::optional<ReadingHistory::Entry> last_read_;
};

}  // namespace tsuzuku
