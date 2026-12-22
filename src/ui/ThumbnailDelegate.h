#pragma once

#include <QCache>
#include <QColor>
#include <QFont>
#include <QIcon>
#include <QPixmap>
#include <QSize>
#include <QString>
#include <QStyle>
#include <QStyledItemDelegate>

class QFontMetrics;

namespace tsuzuku {

struct ThemeColors;

// Draws an item of the thumbnail grid (docs/milestones/M3-file-browsing.md,
// figure 2): the thumbnail or icon centred in a square, the name below in at
// most two lines (cut with "…" when longer). Hover, selection and focus are
// drawn as in the lists of VS Code (docs/milestones/M3.5-appearance.md, 質感):
// a rounded box a little inside the cell, with an outline where the focus is.
//
// In the square (docs/milestones/M5-thumbnails.md, 畫面): an image's thumbnail
// pixel for pixel in a 1-pixel frame, a faint image icon while it loads, an
// error icon when it failed (an icon of its own when on what is not
// supported, M17-02); a folder's cover with the folder's icon on its
// bottom left corner, or the folder's icon alone; the system's icon for the
// rest (ThumbnailModel's roles).
class ThumbnailDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    // The colours of a cell; an invalid colour is not drawn.
    struct CellColors {
        QColor background;
        QColor outline;
        QColor text;
    };

    // The colours for the state of an item: selected, hovered, and whether
    // the list has the focus (QStyle::State_HasFocus, given to the current
    // item while the list has the focus in the active window). Without
    // QStyle::State_Enabled, the name is dimmed.
    static CellColors ColorsFor(QStyle::State state, const ThemeColors& colors);

    // The geometry of a cell, in logical pixels.
    struct Layout {
        int padding = 0;      // around the content of the cell
        int thumbnail = 0;    // the side of the square for the image or icon
        int gap = 0;          // between the square and the name
        int name_height = 0;  // two lines of the font
        QSize icon;           // a system icon: smaller than the square, not stretched
        // The loading and error icons, and the folder's icon on a cover: a
        // quarter of the square in steps of 8, so that their lines stay sharp.
        int small_icon = 0;
        QSize cell;
    };

    // The layout for a thumbnail size and a font: the width depends on the
    // thumbnail size only, the height also on the font. Without the names
    // (viewer.thumbnail_mode.show_filenames), a cell is the square and its
    // padding only.
    // With show_folders, a line more under the names, for the folder of a
    // result of a search of the subfolders (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.4).
    static Layout ComputeLayout(int thumbnail_size, const QFontMetrics& metrics,
                                bool show_names = true, bool show_folders = false);

    // How much the images of the system icons drawn for the cells may take
    // (SystemIconImage()): at the thumbnail size 200 (an icon area of 100 x
    // 100 pixels), about 400 images on a screen of scale 1, 100 of scale 2;
    // 64 at the largest area on a screen of scale 2.
    static constexpr qint64 kIconImagesBytes = 16 * 1024 * 1024;

    explicit ThumbnailDelegate(QObject* parent = nullptr);

    void SetThumbnailSize(int size) { thumbnail_size_ = size; }
    void SetShowNames(bool show) { show_names_ = show; }
    // The folders of the results of a search of the subfolders under the
    // names (ThumbnailModel::FolderRole), dim, cut in the middle when long.
    void SetShowFolders(bool show) { show_folders_ = show; }
    // The width of a cell when the width of a row is shared among its cells
    // (ThumbnailPanel::FitCellsToWidth()): sizeHint() as wide, the thumbnail
    // and the name centred in it. 0, or less than ComputeLayout()'s: that.
    void SetCellWidth(int width) { cell_width_ = width; }
    // The size of the names in points (viewer.thumbnail_mode.filename_font_size);
    // 0: the view's font, which is the interface's.
    void SetNameFontSize(int point_size) { name_font_size_ = point_size; }
    // The font of the names, from the view's.
    QFont NameFont(const QFont& view_font) const;

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

    // Renaming in the cell (M6-05): a line over the name (over the bottom of
    // the square when the names are hidden), in the font of the names, that
    // takes every key while it has the focus, so that Enter confirms instead
    // of opening the item and no shortcut acts on the selection meanwhile.
    // The name without its extension is selected, the whole name of a folder.
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option,
                          const QModelIndex& index) const override;
    void setEditorData(QWidget* editor, const QModelIndex& index) const override;
    void updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                              const QModelIndex& index) const override;

private:
    // A system icon drawn in an icon area of size on a screen of scale: an
    // image of the area, to be drawn pixel for pixel, made once per icon,
    // size and scale (M16.6-R1). Drawing the icon asks the system each time
    // (on Windows, Qt keeps no copy of the icon of a file name that does not
    // exist, which ThumbnailModel asks for) and scales its largest image
    // down, about 5 ms a cell. In the image, the icon as QIcon::paint() draws
    // it; but Windows gives the large image of an icon that has none as its
    // small image in the top-left corner of an otherwise transparent image
    // (M5-01): then that small image, cut from the icon's largest image.
    // Kept up to kIconImagesBytes, the one not drawn for the longest let go
    // first.
    QPixmap SystemIconImage(const QIcon& icon, QSize size, qreal scale) const;

    int thumbnail_size_ = 200;
    bool show_names_ = true;
    bool show_folders_ = false;  // SetShowFolders()
    int cell_width_ = 0;         // SetCellWidth()
    int name_font_size_ = 0;
    mutable QCache<QString, QPixmap> icon_images_;  // costs in KiB
    QIcon loading_icon_;
    QIcon error_icon_;
    QIcon unsupported_icon_;  // failed on what is not supported (M17-02)
    QIcon too_large_icon_;    // failed on a limit (M25-02)
    QIcon archive_icon_;      // on an archive's cover
    QIcon cloud_icon_;        // on the icon of an item only in the cloud (M25)
    QIcon hidden_icon_;       // on a hidden item's cover or icon (M29)
};

}  // namespace tsuzuku
