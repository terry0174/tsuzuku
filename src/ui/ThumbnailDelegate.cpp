#include "ui/ThumbnailDelegate.h"

#include <QApplication>
#include <QFontMetrics>
#include <QPainter>
#include <QTextLayout>

#include <algorithm>

namespace tsuzuku {

namespace {

constexpr int kPadding = 6;
constexpr int kGap = 4;
constexpr int kNameLines = 2;
// A system icon takes half of the square, within these limits.
constexpr int kSmallestIcon = 16;
constexpr int kLargestIcon = 128;

// Draws name centred in rect in at most kNameLines lines, wrapping at word
// boundaries (or anywhere, for long words and names without spaces) and
// cutting the last line with "…" when the name is longer.
void DrawName(QPainter* painter, const QRect& rect, const QString& name, const QFont& font)
{
    const QFontMetrics metrics(font);
    QTextLayout text_layout(name, font);
    QTextOption text_option;
    text_option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
    text_layout.setTextOption(text_option);

    struct Range {
        int start;
        int length;
    };
    QList<Range> lines;
    text_layout.beginLayout();
    while (lines.size() < kNameLines) {
        QTextLine line = text_layout.createLine();
        if (!line.isValid()) {
            break;
        }
        line.setLineWidth(rect.width());
        lines.append(Range{line.textStart(), line.textLength()});
    }
    text_layout.endLayout();

    const int line_height = metrics.lineSpacing();
    for (qsizetype i = 0; i < lines.size(); ++i) {
        const Range& range = lines[i];
        QString text = name.mid(range.start, range.length);
        const bool more = range.start + range.length < name.size();
        if (i == lines.size() - 1 && more) {
            text = metrics.elidedText(name.mid(range.start), Qt::ElideRight, rect.width());
        }
        const QRect line_rect(rect.left(), rect.top() + int(i) * line_height, rect.width(),
                              line_height);
        painter->drawText(line_rect, Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine,
                          text.trimmed());
    }
}

}  // namespace

ThumbnailDelegate::Layout ThumbnailDelegate::ComputeLayout(int thumbnail_size,
                                                           const QFontMetrics& metrics)
{
    Layout layout;
    layout.padding = kPadding;
    layout.thumbnail = thumbnail_size;
    layout.gap = kGap;
    layout.name_height = kNameLines * metrics.lineSpacing();
    const int icon = std::clamp(thumbnail_size / 2, kSmallestIcon, kLargestIcon);
    layout.icon = QSize(icon, icon);
    layout.cell = QSize(thumbnail_size + 2 * kPadding,
                        kPadding + thumbnail_size + kGap + layout.name_height + kPadding);
    return layout;
}

ThumbnailDelegate::ThumbnailDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

void ThumbnailDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                              const QModelIndex& index) const
{
    QStyleOptionViewItem item = option;
    initStyleOption(&item, index);
    const QWidget* widget = item.widget;
    QStyle* style = widget != nullptr ? widget->style() : QApplication::style();

    // The background of the whole cell: selection and hover.
    QStyleOptionViewItem background = item;
    background.text.clear();
    background.icon = QIcon();
    background.showDecorationSelected = true;
    style->drawPrimitive(QStyle::PE_PanelItemViewItem, &background, painter, widget);

    const Layout layout = ComputeLayout(thumbnail_size_, item.fontMetrics);
    const QRect& cell = item.rect;
    const QRect square(cell.left() + (cell.width() - layout.thumbnail) / 2,
                       cell.top() + layout.padding, layout.thumbnail, layout.thumbnail);
    const bool selected = item.state.testFlag(QStyle::State_Selected);
    // Always the normal icon: the selected mode tints it with the highlight
    // colour, and the cell background already shows the selection.
    item.icon.paint(painter,
                    QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, layout.icon, square),
                    Qt::AlignCenter, QIcon::Normal);

    QPalette::ColorGroup group = QPalette::Disabled;
    if (item.state.testFlag(QStyle::State_Enabled)) {
        group = item.state.testFlag(QStyle::State_Active) ? QPalette::Normal : QPalette::Inactive;
    }
    const QRect name_rect(cell.left() + layout.padding, square.bottom() + 1 + layout.gap,
                          cell.width() - 2 * layout.padding, layout.name_height);
    painter->save();
    painter->setFont(item.font);
    painter->setPen(
        item.palette.color(group, selected ? QPalette::HighlightedText : QPalette::Text));
    DrawName(painter, name_rect, item.text, item.font);
    painter->restore();
}

QSize ThumbnailDelegate::sizeHint(const QStyleOptionViewItem& option,
                                  const QModelIndex& /*index*/) const
{
    return ComputeLayout(thumbnail_size_, option.fontMetrics).cell;
}

}  // namespace tsuzuku
