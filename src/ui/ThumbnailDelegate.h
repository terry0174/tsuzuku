#pragma once

#include <QColor>
#include <QSize>
#include <QStyle>
#include <QStyledItemDelegate>

class QFontMetrics;

namespace tsuzuku {

struct ThemeColors;

// Draws an item of the thumbnail grid (docs/milestones/M3-file-browsing.md,
// figure 2): the icon centred in a square, the name below in at most two lines
// (cut with "…" when longer). Hover, selection and focus are drawn as in the
// lists of VS Code (docs/milestones/M3.5-appearance.md, 質感): a rounded box
// a little inside the cell, with an outline where the focus is.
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
