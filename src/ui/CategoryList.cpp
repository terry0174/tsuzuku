#include "ui/CategoryList.h"

#include <QEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QPainter>
#include <QShortcut>
#include <QStyledItemDelegate>

#include <algorithm>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

constexpr int kSeparatorRole = Qt::UserRole + 1;

// The names with their letter underlined (QListWidget draws the & as it
// is), a row two lines tall; a line for the separators. On the settings'
// sidebar (docs/milestones/M32.5-interface-structure.md, M32.5-02, the
// owner's R3): the list's own background not drawn, the category shown a
// soft fill with a bar of the accent at its left, not a block of the
// selection colour; the separator a line as the sidebar's edge.
class CategoryDelegate : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

    void paint(QPainter* painter, const QStyleOptionViewItem& option,
               const QModelIndex& index) const override
    {
        const ThemeColors& colors = CurrentTheme();
        if (index.data(kSeparatorRole).toBool()) {
            painter->save();
            painter->setPen(colors.input_border);
            const int y = option.rect.center().y();
            const int inset = Padding(option.fontMetrics);
            painter->drawLine(option.rect.left() + inset, y, option.rect.right() - inset, y);
            painter->restore();
            return;
        }
        painter->save();
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        if (selected) {
            painter->setRenderHint(QPainter::Antialiasing);
            const QRectF fill = QRectF(option.rect).adjusted(kInset, 3, -kInset, -3);
            painter->setPen(Qt::NoPen);
            painter->setBrush(colors.list_selection);
            painter->drawRoundedRect(fill, 4, 4);
            painter->setBrush(colors.accent);
            painter->drawRoundedRect(QRectF(fill.left(), fill.top() + 2, 3, fill.height() - 4), 1.5,
                                     1.5);
            // Where the keys are, framed in the accent: as the current item
            // of the lists in the light theme (docs/milestones/
            // M30-startup-history.md, M30-04); in the dark theme once the
            // keys have moved the focus, as Fusion's frame was.
            if (option.state.testFlag(QStyle::State_HasFocus) &&
                (!colors.dark || option.state.testFlag(QStyle::State_KeyboardFocusChange))) {
                painter->setPen(QPen(colors.accent, 1));
                painter->setBrush(Qt::NoBrush);
                painter->drawRoundedRect(fill.adjusted(0.5, 0.5, -0.5, -0.5), 4, 4);
            }
        }
        painter->setPen(selected ? colors.list_selection_text : colors.text);
        const int padding = Padding(option.fontMetrics);
        painter->drawText(option.rect.adjusted(padding + kInset, 0, -padding - kInset, 0),
                          Qt::AlignVCenter | Qt::AlignLeft | Qt::TextShowMnemonic,
                          index.data().toString());
        painter->restore();
    }

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const int line = option.fontMetrics.height();
        if (index.data(kSeparatorRole).toBool()) {
            return {line, line};
        }
        const auto* list = qobject_cast<const CategoryList*>(option.widget);
        return {TextWidth(option.fontMetrics, index.data().toString()) +
                    2 * (Padding(option.fontMetrics) + kInset),
                list != nullptr ? list->RowHeight() : line * 2};
    }

    // The fill of the category shown, in from the row's sides.
    static constexpr int kInset = 4;

    // Room on either side of a name.
    static int Padding(const QFontMetrics& metrics) { return metrics.height() * 2 / 3; }
    // The width of a name drawn: without the &, its letter underlined.
    static int TextWidth(const QFontMetrics& metrics, const QString& name)
    {
        return metrics.boundingRect(QRect(), Qt::TextShowMnemonic, name).width();
    }
};

}  // namespace

CategoryList::CategoryList(QWidget* parent) : QListWidget(parent)
{
    setItemDelegate(new CategoryDelegate(this));
    setSelectionMode(QAbstractItemView::SingleSelection);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setTextElideMode(Qt::ElideNone);
    setFrameShape(QFrame::NoFrame);
    viewport()->setAutoFillBackground(false);  // on the sidebar (CategoryDelegate)
    // As wide as its names (sizeHint()), as tall as the dialog lets it.
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);
    connect(this, &QListWidget::currentRowChanged, this, [this](int row) {
        if (const int category = CategoryOf(row); category >= 0) {
            emit CategoryChanged(category);
        }
    });
}

void CategoryList::AddCategory(const QString& name)
{
    auto* item = new QListWidgetItem(name, this);
    QString plain = name;
    plain.remove(QLatin1Char('&'));
    item->setData(Qt::AccessibleTextRole, plain);  // read without the &
    const int category = int(rows_.size());
    rows_.append(row(item));
    // The letter from anywhere in the window, as a tab's (QTabBar grabs it
    // as a window shortcut too); to the list, as the tab bar took the focus.
    auto* shortcut = new QShortcut(QKeySequence::mnemonic(name), this);
    shortcut->setContext(Qt::WindowShortcut);
    connect(shortcut, &QShortcut::activated, this, [this, category] {
        SetCurrentCategory(category);
        setFocus(Qt::ShortcutFocusReason);
    });
    if (category == 0) {
        setCurrentRow(rows_.first());
    }
    updateGeometry();
}

void CategoryList::AddSeparator()
{
    auto* item = new QListWidgetItem(this);
    item->setFlags(Qt::NoItemFlags);  // not chosen, by the mouse or the arrows
    item->setData(kSeparatorRole, true);
}

int CategoryList::CategoryCount() const
{
    return int(rows_.size());
}

QString CategoryList::CategoryName(int category) const
{
    return category >= 0 && category < rows_.size() ? item(rows_[category])->text() : QString();
}

int CategoryList::CurrentCategory() const
{
    return CategoryOf(currentRow());
}

void CategoryList::SetCurrentCategory(int category)
{
    if (category >= 0 && category < rows_.size()) {
        setCurrentRow(rows_[category]);
    }
}

void CategoryList::Next()
{
    if (!rows_.isEmpty()) {
        SetCurrentCategory((CurrentCategory() + 1) % int(rows_.size()));
    }
}

void CategoryList::Previous()
{
    if (!rows_.isEmpty()) {
        const int count = int(rows_.size());
        SetCurrentCategory((CurrentCategory() - 1 + count) % count);
    }
}

QSize CategoryList::sizeHint() const
{
    int widest = 0;
    for (int category = 0; category < rows_.size(); ++category) {
        widest =
            std::max(widest, CategoryDelegate::TextWidth(fontMetrics(), CategoryName(category)));
    }
    const int width = widest +
                      2 * (CategoryDelegate::Padding(fontMetrics()) + CategoryDelegate::kInset) +
                      2 * frameWidth();
    return {std::max(width, width_at_least_), QListWidget::sizeHint().height()};
}

void CategoryList::SetWidthAtLeast(int width)
{
    if (width != width_at_least_) {
        width_at_least_ = width;
        updateGeometry();
    }
}

int CategoryList::RowHeight() const
{
    // docs/milestones/M32.5-interface-structure.md, 實作時的決定 3.
    const int line = fontMetrics().height();
    if (rows_.isEmpty()) {
        return line * 2;
    }
    const int separators = count() - int(rows_.size());
    const int room = viewport()->height() - separators * line;
    return std::clamp(room / int(rows_.size()), line * 5 / 4, line * 2);
}

void CategoryList::keyPressEvent(QKeyEvent* event)
{
    const bool page_key = event->key() == Qt::Key_PageUp || event->key() == Qt::Key_PageDown;
    if (page_key && event->modifiers().testFlag(Qt::ControlModifier)) {
        event->ignore();
        return;
    }
    QListWidget::keyPressEvent(event);
}

QModelIndex CategoryList::moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers)
{
    // Over the separators, the way the arrow went.
    const QModelIndex index = QListWidget::moveCursor(action, modifiers);
    if (!index.isValid() || !IsSeparator(index.row())) {
        return index;
    }
    const int step = index.row() >= currentRow() ? 1 : -1;
    int next = index.row() + step;
    while (next >= 0 && next < count() && IsSeparator(next)) {
        next += step;
    }
    return next >= 0 && next < count() ? model()->index(next, 0) : currentIndex();
}

void CategoryList::changeEvent(QEvent* event)
{
    QListWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        row_height_ = RowHeight();
        doItemsLayout();   // the rows' heights
        updateGeometry();  // the width (sizeHint())
    }
}

void CategoryList::resizeEvent(QResizeEvent* event)
{
    QListWidget::resizeEvent(event);
    if (const int height = RowHeight(); height != row_height_) {
        row_height_ = height;
        doItemsLayout();  // the rows' heights (CategoryDelegate::sizeHint())
    }
}

bool CategoryList::IsSeparator(int row) const
{
    const QListWidgetItem* at = item(row);
    return at != nullptr && at->data(kSeparatorRole).toBool();
}

int CategoryList::CategoryOf(int row) const
{
    return int(rows_.indexOf(row));
}

}  // namespace tsuzuku
