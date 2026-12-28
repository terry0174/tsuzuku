#include "ui/ThumbnailDelegate.h"

#include <QEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QTextLayout>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <optional>

#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/Theme.h"
#include "ui/ThumbnailModel.h"

namespace tsuzuku {

namespace {

// The line in which a name is edited: see ThumbnailDelegate::createEditor().
class NameEdit : public QLineEdit {
public:
    using QLineEdit::QLineEdit;

    // How much of the name is selected when it gets the focus first.
    void SetSelectedLength(int length) { selected_length_ = length; }
    // Whether the name was put in (ThumbnailDelegate::setEditorData()).
    bool IsFilled() const { return filled_; }
    void SetFilled() { filled_ = true; }

protected:
    bool event(QEvent* event) override
    {
        if (event->type() == QEvent::ShortcutOverride) {
            event->accept();  // the key comes here, not to a shortcut
            return true;
        }
        return QLineEdit::event(event);
    }

    void focusInEvent(QFocusEvent* event) override
    {
        QLineEdit::focusInEvent(event);
        // After the view selected the whole text, as it does for a line edit.
        if (!selected_) {
            selected_ = true;
            setSelection(0, selected_length_);
        }
    }

private:
    int selected_length_ = 0;
    bool selected_ = false;
    bool filled_ = false;
};

constexpr int kPadding = 6;
constexpr int kGap = 4;
constexpr int kNameLines = 2;
// The hover and selection box: inside the cell, so that neighbouring boxes do
// not touch, with VS Code's corner radius.
constexpr double kBoxInset = 2.0;
constexpr double kBoxRadius = 4.0;
// A cut item, until it is pasted: its image half seen through, as in
// Explorer (docs/milestones/M6.5-file-management.md).
constexpr qreal kCutOpacity = 0.5;
// A system icon takes half of the square, within these limits.
constexpr int kSmallestIcon = 16;
constexpr int kLargestIcon = 128;
// The small icons take a quarter of the square, within these limits, in steps
// of this many pixels (the toolbar's: their 1.5-pixel lines stay sharp).
constexpr int kSmallestSmallIcon = 16;
constexpr int kLargestSmallIcon = 64;
constexpr int kSmallIconStep = 8;

// The bounds of the pixels of image that are not fully transparent; empty
// when there are none.
QRect ContentBounds(const QImage& image)
{
    const QImage argb = image.convertToFormat(QImage::Format_ARGB32);
    int left = argb.width();
    int top = argb.height();
    int right = -1;
    int bottom = -1;
    for (int y = 0; y < argb.height(); ++y) {
        const auto* line = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < argb.width(); ++x) {
            if (qAlpha(line[x]) != 0) {
                left = std::min(left, x);
                right = std::max(right, x);
                top = std::min(top, y);
                bottom = std::max(bottom, y);
            }
        }
    }
    return right < 0 ? QRect() : QRect(QPoint(left, top), QPoint(right, bottom));
}

// Draws a thumbnail centred in square, pixel for pixel: the image's size is in
// device pixels (made for the screen's scale) and its corner falls on a
// device pixel. A frame of one device pixel goes around it. An image larger
// than the square (made for another scale) is scaled down to fit. Returns
// where the image went, in logical pixels.
QRectF DrawThumbnail(QPainter* painter, const QRect& square, const QImage& image,
                     const QColor& frame)
{
    const QTransform to_device = painter->deviceTransform();
    const QTransform to_logical = to_device.inverted();
    const QRectF square_device = to_device.mapRect(QRectF(square));
    QSizeF size = image.size();
    const bool too_large =
        size.width() > square_device.width() || size.height() > square_device.height();
    if (too_large) {
        size.scale(square_device.size(), Qt::KeepAspectRatio);
    }
    const QRectF device(
        std::floor(square_device.left() + (square_device.width() - size.width()) / 2.0),
        std::floor(square_device.top() + (square_device.height() - size.height()) / 2.0),
        size.width(), size.height());

    painter->save();
    painter->setRenderHint(QPainter::Antialiasing, false);
    painter->setRenderHint(QPainter::SmoothPixmapTransform, too_large);
    const QRectF bars[] = {
        {device.left() - 1, device.top() - 1, device.width() + 2, 1},
        {device.left() - 1, device.bottom(), device.width() + 2, 1},
        {device.left() - 1, device.top(), 1, device.height()},
        {device.right(), device.top(), 1, device.height()},
    };
    for (const QRectF& bar : bars) {
        painter->fillRect(to_logical.mapRect(bar), frame);
    }
    const QRectF target = to_logical.mapRect(device);
    painter->drawImage(target, image);
    painter->restore();
    return target;
}

// A transparent image of size on a screen of scale.
QPixmap TransparentImage(QSize size, qreal scale)
{
    QPixmap image(size * scale);
    image.setDevicePixelRatio(scale);
    image.fill(Qt::transparent);
    return image;
}

// A small icon centred in square.
void DrawSmallIcon(QPainter* painter, const QRect& square, int side, const QIcon& icon,
                   QIcon::Mode mode)
{
    icon.paint(painter,
               QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, QSize(side, side), square),
               Qt::AlignCenter, mode);
}

// A mark on the bottom left corner of a cover (the folder's icon, or the
// archive's), standing out a little, but inside the square.
void DrawMarkOnCover(QPainter* painter, const QRect& square, const QRectF& cover, int side,
                     const QIcon& icon)
{
    const double overhang = side / 8.0;
    const double left = std::max<double>(square.left(), cover.left() - overhang);
    const double bottom = std::min<double>(square.bottom() + 1, cover.bottom() + overhang);
    icon.paint(painter, QRect(qRound(left), qRound(bottom) - side, side, side), Qt::AlignCenter,
               QIcon::Normal);
}

// The label of the book read last (docs/milestones/
// M10-progress-diagnostics.md, 圖 1): the page read to, in the colours of a
// button, at the top right of the cover. It grows with the thumbnails as the
// mark at the bottom left does (mark, its side): half as high, at least 14
// pixels, the text in proportion (M10-01). Where it does not fit (small
// thumbnails), the label alone, smaller: the tooltip has the page.
void DrawReadingLabel(QPainter* painter, const QRectF& cover, const QString& text, QFont font,
                      int mark, bool finished = false)
{
    constexpr int kSmallestHeight = 14;
    constexpr double kTextOfHeight = 0.6;
    constexpr double kSmallMargin = 2.0;
    const double height = std::max(kSmallestHeight, mark / 2);
    const double margin = std::max(3, mark / 8);  // from the cover's edges
    font.setBold(true);
    font.setPixelSize(std::max(1, qRound(height * kTextOfHeight)));
    const QFontMetricsF metrics(font);
    // Read to the end (docs/milestones/M30-startup-history.md, M30-15): a
    // disc with a check, as high as the label.
    const double width = finished ? height : std::ceil(metrics.horizontalAdvance(text) + height);
    const ThemeColors& colors = CurrentTheme();
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    painter->setPen(Qt::NoPen);
    // Read to the end: green, to stand out as done (M30-18).
    painter->setBrush(finished ? colors.finished_mark : colors.button);
    if (width + 2 * margin <= cover.width() && height + 2 * margin <= cover.height()) {
        const QRectF label(cover.right() - margin - width, cover.top() + margin, width, height);
        painter->drawRoundedRect(label, height / 2, height / 2);
        if (finished) {
            // The check, white: as the mock-up chosen (丙, M30-18).
            const double side = height * 0.62;
            const QRectF box(label.center().x() - side / 2, label.center().y() - side / 2, side,
                             side);
            QPainterPath check;
            check.moveTo(box.left() + box.width() * 0.10, box.top() + box.height() * 0.55);
            check.lineTo(box.left() + box.width() * 0.40, box.top() + box.height() * 0.82);
            check.lineTo(box.left() + box.width() * 0.92, box.top() + box.height() * 0.22);
            QPen pen(QColor(Qt::white), std::max(1.6, height / 9.0));
            pen.setCapStyle(Qt::RoundCap);
            pen.setJoinStyle(Qt::RoundJoin);
            painter->setPen(pen);
            painter->setBrush(Qt::NoBrush);
            painter->drawPath(check);
        } else {
            painter->setFont(font);
            painter->setPen(colors.button_text);
            painter->drawText(label, Qt::AlignCenter, text);
        }
    } else {
        const double small_width = std::clamp(cover.width() / 4.0, 6.0, 16.0);
        const double small_height = std::ceil(small_width / 2.0) + 1.0;
        const QRectF label(cover.right() - kSmallMargin - small_width, cover.top() + kSmallMargin,
                           small_width, small_height);
        painter->drawRoundedRect(label, small_height / 2, small_height / 2);
    }
    painter->restore();
}

// The mark of a hidden item (docs/milestones/M29-search-covers-sort.md, 設計
// 重點 6) on the top left corner of its cover: as high as the label of the
// book read last at the other corner, in proportion to the mark at the
// bottom left (mark, its side).
void DrawHiddenMark(QPainter* painter, const QRectF& cover, int mark, const QIcon& icon)
{
    constexpr int kSmallestSide = 14;
    const int side = std::max(kSmallestSide, mark / 2);
    const double margin = std::max(3, mark / 8);  // from the cover's edges
    icon.paint(painter,
               QRect(qRound(cover.left() + margin), qRound(cover.top() + margin), side, side),
               Qt::AlignCenter, QIcon::Normal);
}

// Draws name centred in rect in at most kNameLines lines, wrapping at word
// boundaries (or anywhere, for long words and names without spaces) and
// cutting the last line with "…" when the name is longer. The lines drawn.
int DrawName(QPainter* painter, const QRect& rect, const QString& name, const QFont& font)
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
    return static_cast<int>(lines.size());
}

}  // namespace

ThumbnailDelegate::CellColors ThumbnailDelegate::ColorsFor(QStyle::State state,
                                                           const ThemeColors& colors)
{
    const bool selected = state.testFlag(QStyle::State_Selected);
    const bool focus = state.testFlag(QStyle::State_HasFocus);
    CellColors cell;
    cell.text = colors.text;
    if (selected && focus) {
        cell.background = colors.list_selection;
        cell.text = colors.list_selection_text;
    } else if (selected) {
        // The focus is elsewhere: the location field, or another window.
        cell.background = colors.list_inactive_selection;
        cell.text = colors.list_inactive_selection_text;
    } else if (state.testFlag(QStyle::State_MouseOver)) {
        cell.background = colors.list_hover;
    }
    if (focus) {
        cell.outline = colors.accent;
    }
    if (!state.testFlag(QStyle::State_Enabled)) {
        cell.text = BlendOver(colors.text_disabled, colors.content);
    }
    return cell;
}

ThumbnailDelegate::Layout ThumbnailDelegate::ComputeLayout(int thumbnail_size,
                                                           const QFontMetrics& metrics,
                                                           bool show_names, bool show_folders)
{
    Layout layout;
    layout.padding = kPadding;
    layout.thumbnail = thumbnail_size;
    layout.gap = show_names ? kGap : 0;
    const int lines = kNameLines + (show_folders ? 1 : 0);
    layout.name_height = show_names ? lines * metrics.lineSpacing() : 0;
    const int icon = std::clamp(thumbnail_size / 2, kSmallestIcon, kLargestIcon);
    layout.icon = QSize(icon, icon);
    layout.small_icon = std::clamp(thumbnail_size / 4, kSmallestSmallIcon, kLargestSmallIcon) /
                        kSmallIconStep * kSmallIconStep;
    layout.cell = QSize(thumbnail_size + 2 * kPadding,
                        kPadding + thumbnail_size + layout.gap + layout.name_height + kPadding);
    return layout;
}

ThumbnailDelegate::ThumbnailDelegate(QObject* parent)
    : QStyledItemDelegate(parent),
      loading_icon_(ThemedIcon(QStringLiteral("image"))),
      error_icon_(ThemedIcon(QStringLiteral("image-error"))),
      unsupported_icon_(ThemedIcon(QStringLiteral("unsupported"))),
      too_large_icon_(ThemedIcon(QStringLiteral("too-large"))),
      archive_icon_(ThemedIcon(QStringLiteral("archive"))),
      cloud_icon_(ThemedIcon(QStringLiteral("cloud"))),
      hidden_icon_(ThemedIcon(QStringLiteral("hidden")))
{
    icon_images_.setMaxCost(kIconImagesBytes / 1024);
}

void ThumbnailDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option,
                              const QModelIndex& index) const
{
    QStyleOptionViewItem item = option;
    initStyleOption(&item, index);
    const ThemeColors& theme = CurrentTheme();
    CellColors colors = ColorsFor(item.state, theme);
    // Where a drag of items goes (M18.3): the hover's background, framed in
    // the accent, thicker than the focus's line.
    const bool drop_target = index.data(ThumbnailModel::DropTargetRole).toBool();
    if (drop_target) {
        if (!colors.background.isValid()) {
            colors.background = theme.list_hover;
        }
        colors.outline = theme.accent;
    }
    const QRect& cell = item.rect;

    // Hover, selection and focus: a rounded box a little inside the cell.
    painter->save();
    painter->setRenderHint(QPainter::Antialiasing);
    const QRectF box = QRectF(cell).adjusted(kBoxInset, kBoxInset, -kBoxInset, -kBoxInset);
    if (colors.background.isValid()) {
        painter->setPen(Qt::NoPen);
        painter->setBrush(colors.background);
        painter->drawRoundedRect(box, kBoxRadius, kBoxRadius);
    }
    if (colors.outline.isValid()) {
        // A line just inside the box: 1 pixel; 2 for where a drag goes.
        const qreal width = drop_target ? 2.0 : 1.0;
        const qreal inset = width / 2;
        painter->setPen(QPen(colors.outline, width));
        painter->setBrush(Qt::NoBrush);
        painter->drawRoundedRect(box.adjusted(inset, inset, -inset, -inset), kBoxRadius - inset,
                                 kBoxRadius - inset);
    }
    painter->restore();

    const QFont name_font = NameFont(item.font);
    const Layout layout = ComputeLayout(thumbnail_size_, QFontMetrics(name_font), show_names_);
    const QRect square(cell.left() + (cell.width() - layout.thumbnail) / 2,
                       cell.top() + layout.padding, layout.thumbnail, layout.thumbnail);
    using State = ThumbnailModel::ThumbnailState;
    const auto kind = NodeKind(index.data(ThumbnailModel::KindRole).toInt());
    const auto state = State(index.data(ThumbnailModel::ThumbnailStateRole).toInt());
    const QImage thumbnail = index.data(ThumbnailModel::ThumbnailRole).value<QImage>();
    painter->save();
    // Cut and not pasted yet, or hidden and shown (設計重點 6): faint, as File
    // Explorer draws both; a hidden one marked as well, below.
    const bool hidden = index.data(ThumbnailModel::HiddenRole).toBool();
    if (hidden || index.data(ThumbnailModel::CutRole).toBool()) {
        painter->setOpacity(kCutOpacity);
    }
    std::optional<QRectF> cover;  // the thumbnail drawn
    if (state == State::Ready && !thumbnail.isNull()) {
        const QRectF image =
            DrawThumbnail(painter, square, thumbnail, CurrentTheme().thumbnail_border);
        cover = image;
        if (kind == NodeKind::Folder) {
            DrawMarkOnCover(painter, square, image, layout.small_icon, item.icon);
        } else if (kind == NodeKind::Archive) {
            DrawMarkOnCover(painter, square, image, layout.small_icon, archive_icon_);
        }
    } else if (kind == NodeKind::Image && state == State::Loading) {
        DrawSmallIcon(painter, square, layout.small_icon, loading_icon_, QIcon::Disabled);
    } else if ((kind == NodeKind::Image && state == State::Failed) || state == State::CannotOpen) {
        // The error icon only for what was not expected (M25-02).
        const QIcon& icon = index.data(ThumbnailModel::UnsupportedRole).toBool() ? unsupported_icon_
                            : index.data(ThumbnailModel::TooLargeRole).toBool()  ? too_large_icon_
                                                                                 : error_icon_;
        DrawSmallIcon(painter, square, layout.small_icon, icon, QIcon::Normal);
    } else {
        const QRect icon =
            QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter, layout.icon, square);
        painter->drawPixmap(
            icon.topLeft(),
            SystemIconImage(item.icon, layout.icon, painter->device()->devicePixelRatioF()));
        if (state == State::OnlyInTheCloud) {
            // Not read: the item's icon, with the cloud's mark where a cover
            // has the folder's (docs/milestones/M25-fixes-and-release.md).
            DrawMarkOnCover(painter, square, QRectF(icon), layout.small_icon, cloud_icon_);
        }
    }
    const QString reading = index.data(ThumbnailModel::ReadingRole).toString();
    const bool read_to_the_end = index.data(ThumbnailModel::ReadToTheEndRole).toBool();
    if (!reading.isEmpty() || read_to_the_end) {
        // On the cover; without one (it failed), on the icon's place.
        DrawReadingLabel(painter,
                         cover.value_or(QRectF(QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter,
                                                                   layout.icon, square))),
                         reading, name_font, layout.small_icon, read_to_the_end);
    }
    painter->restore();
    if (hidden) {
        // Not faint: told from a cut item by it.
        DrawHiddenMark(painter,
                       cover.value_or(QRectF(QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter,
                                                                 layout.icon, square))),
                       layout.small_icon, hidden_icon_);
    }

    if (!show_names_) {
        return;  // the name is in the tooltip
    }
    const QRect name_rect(cell.left() + layout.padding, square.bottom() + 1 + layout.gap,
                          cell.width() - 2 * layout.padding, layout.name_height);
    painter->save();
    painter->setFont(name_font);
    painter->setPen(colors.text);
    const int lines = DrawName(painter, name_rect, item.text, name_font);
    // A result's folder right under its name (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.4), dim; cut in the middle, which
    // keeps where it starts and where it ends.
    if (const QString folder = index.data(ThumbnailModel::FolderRole).toString();
        show_folders_ && !folder.isEmpty()) {
        QColor dim = theme.text_secondary;
        if (item.state.testFlag(QStyle::State_Selected)) {
            dim = colors.text;
            dim.setAlphaF(0.7f);
        }
        const QFontMetrics metrics(name_font);
        painter->setPen(dim);
        painter->drawText(QRect(name_rect.left(), name_rect.top() + lines * metrics.lineSpacing(),
                                name_rect.width(), metrics.lineSpacing()),
                          Qt::AlignHCenter | Qt::AlignVCenter | Qt::TextSingleLine,
                          metrics.elidedText(folder, Qt::ElideMiddle, name_rect.width()));
    }
    painter->restore();
}

QFont ThumbnailDelegate::NameFont(const QFont& view_font) const
{
    QFont font = view_font;
    if (name_font_size_ > 0) {
        font.setPointSize(name_font_size_);
    }
    return font;
}

QPixmap ThumbnailDelegate::SystemIconImage(const QIcon& icon, QSize size, qreal scale) const
{
    const QString key = QStringLiteral("%1/%2x%3/%4")
                            .arg(icon.cacheKey())
                            .arg(size.width())
                            .arg(size.height())
                            .arg(scale);
    if (const QPixmap* kept = icon_images_.object(key)) {
        return *kept;
    }
    const QRect area(QPoint(0, 0), size);
    QPixmap image = TransparentImage(size, scale);
    {
        // Always the normal icon: the selected mode tints it with the
        // highlight colour, and the box already shows the selection.
        QPainter painter(&image);
        icon.paint(&painter, area, Qt::AlignCenter, QIcon::Normal);
    }
    // All its pixels in the top-left quarter: a small image in the corner.
    const QRect content = ContentBounds(image.toImage());
    if (!content.isEmpty() && content.right() < image.width() / 2 &&
        content.bottom() < image.height() / 2) {
        // Cut from the largest image, so that it is not a scaled-down copy.
        QSize largest = size;
        for (const QSize& available : icon.availableSizes()) {
            if (available.width() > largest.width()) {
                largest = available;
            }
        }
        const QImage large = icon.pixmap(largest, 1.0).toImage();
        const QRect large_content = ContentBounds(large);
        if (!large_content.isEmpty()) {
            // In the middle, at the size of its image in logical pixels, as
            // the icon is drawn at 100 % (M3: system icons are not enlarged to
            // the square). On a high-DPI screen it is scaled with the screen,
            // as is any icon without a larger image.
            const QImage small_image = large.copy(large_content);
            image = TransparentImage(size, scale);
            QPainter painter(&image);
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(QStyle::alignedRect(Qt::LeftToRight, Qt::AlignCenter,
                                                  small_image.size().boundedTo(size), area),
                              small_image);
        }
    }
    const qint64 bytes = qint64(image.width()) * image.height() * image.depth() / 8;
    icon_images_.insert(key, new QPixmap(image), std::max<qint64>(1, bytes / 1024));
    return image;
}

QWidget* ThumbnailDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem& option,
                                         const QModelIndex& /*index*/) const
{
    auto* editor = new NameEdit(parent);
    editor->setObjectName(QStringLiteral("nameEdit"));
    editor->setFont(NameFont(option.font));
    editor->setAlignment(Qt::AlignHCenter);  // as the names are drawn
    return editor;
}

void ThumbnailDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    // Once, as the editing starts: Qt sets it again when the row changes
    // (its thumbnail made, the cut mark), which put the name back in place of
    // what was typed (M23).
    auto* name_edit = static_cast<NameEdit*>(editor);
    if (name_edit->IsFilled()) {
        return;
    }
    name_edit->SetFilled();
    QStyledItemDelegate::setEditorData(editor, index);  // the name
    const QString name = name_edit->text();
    const int dot = name.lastIndexOf(u'.');
    const bool folder = NodeKind(index.data(ThumbnailModel::KindRole).toInt()) == NodeKind::Folder;
    name_edit->SetSelectedLength(!folder && dot > 0 ? dot : int(name.size()));
}

void ThumbnailDelegate::updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                                             const QModelIndex& /*index*/) const
{
    const Layout layout =
        ComputeLayout(thumbnail_size_, QFontMetrics(NameFont(option.font)), show_names_);
    const QRect& cell = option.rect;
    const int height = editor->sizeHint().height();
    const int below_square = cell.top() + layout.padding + layout.thumbnail;
    const int top = show_names_ ? below_square + layout.gap : below_square - height;
    editor->setGeometry(cell.left() + layout.padding, top, cell.width() - 2 * layout.padding,
                        height);
}

bool ThumbnailDelegate::eventFilter(QObject* object, QEvent* event)
{
    // Qt goes on to edit the next item's name, whose editor the listing
    // again after a rename closed at once (kept, the name unchanged).
    if (event->type() == QEvent::KeyPress) {
        const int key = static_cast<QKeyEvent*>(event)->key();
        auto* editor = qobject_cast<QWidget*>(object);
        if ((key == Qt::Key_Tab || key == Qt::Key_Backtab) && editor != nullptr) {
            emit commitData(editor);
            emit closeEditor(editor, QAbstractItemDelegate::SubmitModelCache);
            return true;
        }
    }
    return QStyledItemDelegate::eventFilter(object, event);
}

QSize ThumbnailDelegate::sizeHint(const QStyleOptionViewItem& option,
                                  const QModelIndex& /*index*/) const
{
    return ComputeLayout(thumbnail_size_, QFontMetrics(NameFont(option.font)), show_names_,
                         show_folders_)
        .cell;
}

}  // namespace tsuzuku
