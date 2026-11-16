#pragma once

#include <QSize>
#include <QStyledItemDelegate>

class QFontMetrics;

namespace tsuzuku {

// Draws an item of the thumbnail grid (docs/milestones/M3-file-browsing.md,
// figure 2): the icon centred in a square, the name below in at most two lines
// (cut with "…" when longer), and the whole cell highlighted when selected.
class ThumbnailDelegate : public QStyledItemDelegate {
    Q_OBJECT

public:
    // The geometry of a cell, in logical pixels.
    struct Layout {
        int padding = 0;      // around the content of the cell
        int thumbnail = 0;    // the side of the square for the image or icon
        int gap = 0;          // between the square and the name
        int name_height = 0;  // two lines of the font
        QSize icon;           // a system icon: smaller than the square, not stretched
        QSize cell;
    };

    // The layout for a thumbnail size and a font: the width depends on the
    // thumbnail size only, the height also on the font.
    static Layout ComputeLayout(int thumbnail_size, const QFontMetrics& metrics);

    explicit ThumbnailDelegate(QObject* parent = nullptr);

    void SetThumbnailSize(int size) { thumbnail_size_ = size; }

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override;
    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override;

private:
    int thumbnail_size_ = 200;
};

}  // namespace tsuzuku
