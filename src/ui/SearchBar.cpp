#include "ui/SearchBar.h"

#include <QBoxLayout>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFocusEvent>
#include <QFontMetrics>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPen>
#include <QToolButton>

#include <algorithm>

#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

constexpr qreal kRadius = 6;        // of the corners, as the toasts'
constexpr int kPadding = 4;         // around the field and the buttons, and between them
constexpr int kFieldChars = 20;     // the width of the field, in average characters
constexpr int kConditionsGap = 12;  // between the conditions on one line

// The keys the bar takes from the window's shortcuts while the field has
// them: going back to the items, closing, and Up and Down, which go through
// the history (the thumbnail view moves its selection with the arrows).
bool IsBarKey(const QKeyEvent& key)
{
    if ((key.modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier) {
        return false;
    }
    switch (key.key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_Escape:
        case Qt::Key_Down:
        case Qt::Key_Up:
            return true;
        default:
            return false;
    }
}

}  // namespace

SearchBar::SearchBar(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("searchBar"));
    field_ = new QLineEdit(this);
    field_->setObjectName(QStringLiteral("searchField"));
    field_->installEventFilter(this);
    // As typed: an input method's composition is not the text until chosen.
    connect(field_, &QLineEdit::textChanged, this, &SearchBar::TextChanged);
    // Typed: the history from the newest again.
    connect(field_, &QLineEdit::textEdited, this, [this] { history_index_ = -1; });
    // Lit (checked) while the conditions hidden are not as they start: not a
    // toggle of its own (UpdateConditions()).
    conditions_button_ = new QToolButton(this);
    conditions_button_->setObjectName(QStringLiteral("searchConditionsButton"));
    conditions_button_->setAutoRaise(true);
    conditions_button_->setCheckable(true);
    conditions_button_->setFocusPolicy(Qt::NoFocus);  // the keys stay in the field
    conditions_button_->setIcon(ThemedIcon(QStringLiteral("more")));
    connect(conditions_button_, &QToolButton::clicked, this, [this] {
        SetConditionsShown(!conditions_shown_);
        emit ConditionsShownChanged(conditions_shown_);
    });
    close_ = new QToolButton(this);
    close_->setObjectName(QStringLiteral("searchCloseButton"));
    close_->setAutoRaise(true);
    close_->setFocusPolicy(Qt::NoFocus);  // the keys stay in the field
    close_->setIcon(ThemedIcon(QStringLiteral("close")));
    close_->setToolTip(tr("Close (Esc)"));
    connect(close_, &QToolButton::clicked, this, &SearchBar::CloseRequested);

    // The conditions, the mouse's (the keys stay in the field); in the order
    // of 圖 1 of M29-01: the kind, the subfolders, the folders without images.
    conditions_ = new QWidget(this);
    conditions_->setObjectName(QStringLiteral("searchConditions"));
    kind_label_ = new QLabel(tr("Kind:"), conditions_);
    kind_ = new QComboBox(conditions_);
    kind_->setObjectName(QStringLiteral("searchKindCombo"));
    kind_->setFocusPolicy(Qt::NoFocus);
    // In the order of SearchKind.
    kind_->addItem(tr("All"));
    kind_->addItem(tr("Images"));
    kind_->addItem(tr("Folders and Archives"));
    kind_->installEventFilter(this);  // the wheel
    subfolders_ = new QCheckBox(tr("Include Subfolders"), conditions_);
    subfolders_->setObjectName(QStringLiteral("searchSubfoldersCheck"));
    exclude_ = new QCheckBox(tr("Exclude Folders Without Images"), conditions_);
    exclude_->setObjectName(QStringLiteral("searchExcludeCheck"));
    for (QCheckBox* check : {subfolders_, exclude_}) {
        check->setFocusPolicy(Qt::NoFocus);
    }
    connect(kind_, &QComboBox::currentIndexChanged, this, [this] {
        UpdateConditions();
        emit OptionsChanged();
    });
    connect(subfolders_, &QCheckBox::toggled, this, [this] {
        UpdatePrompt();
        UpdateConditions();
        emit OptionsChanged();
    });
    connect(exclude_, &QCheckBox::toggled, this, [this] {
        UpdateConditions();
        emit OptionsChanged();
    });
    auto* kind = new QHBoxLayout;
    kind->setContentsMargins(0, 0, 0, 0);
    kind->setSpacing(kPadding);
    kind->addWidget(kind_label_);
    kind->addWidget(kind_);
    conditions_layout_ = new QBoxLayout(QBoxLayout::LeftToRight, conditions_);
    conditions_layout_->setContentsMargins(0, 0, 0, 0);
    conditions_layout_->setSpacing(kConditionsGap);
    conditions_layout_->addLayout(kind);
    conditions_layout_->setAlignment(kind, Qt::AlignLeft);
    conditions_layout_->addWidget(subfolders_, 0, Qt::AlignLeft);
    conditions_layout_->addWidget(exclude_, 0, Qt::AlignLeft);
    conditions_layout_->addStretch();
    conditions_->hide();

    auto* row = new QHBoxLayout;
    row->setSpacing(kPadding);
    row->addWidget(field_, 1);
    row->addWidget(conditions_button_);
    row->addWidget(close_);
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(kPadding, kPadding, kPadding, kPadding);
    layout->setSpacing(kPadding);
    layout->addLayout(row);
    layout->addWidget(conditions_);
    UpdateIconSize();
    UpdatePrompt();
    UpdateConditions();
    hide();
}

void SearchBar::UpdatePrompt()
{
    field_->setPlaceholderText(subfolders_->isChecked()
                                   ? tr("Search this folder and its subfolders")
                                   : tr("Search this folder"));
}

SearchOptions SearchBar::GetOptions() const
{
    SearchOptions options;
    options.subfolders = subfolders_->isChecked();
    options.kind = static_cast<SearchKind>(std::clamp(kind_->currentIndex(), 0, 2));
    options.exclude_folders_without_images = exclude_->isChecked();
    return options;
}

void SearchBar::SetOptions(const SearchOptions& options)
{
    {
        const QSignalBlocker kind_blocker(kind_);
        const QSignalBlocker subfolders_blocker(subfolders_);
        const QSignalBlocker exclude_blocker(exclude_);
        kind_->setCurrentIndex(int(options.kind));
        subfolders_->setChecked(options.subfolders);
        exclude_->setChecked(options.exclude_folders_without_images);
    }
    UpdatePrompt();
    UpdateConditions();
}

void SearchBar::SetConditionsShown(bool shown)
{
    conditions_shown_ = shown;
    conditions_->setVisible(shown);
    UpdateConditions();
}

void SearchBar::UpdateConditions()
{
    // The images only find no folders to leave out: kept for the other kinds.
    exclude_->setEnabled(kind_->currentIndex() != int(SearchKind::Images));
    const SearchOptions options = GetOptions();
    const bool lit = !conditions_shown_ && options != SearchOptions{};
    {
        const QSignalBlocker blocker(conditions_button_);
        conditions_button_->setChecked(lit);
    }
    QStringList tip{tr("Search Conditions")};
    if (lit) {
        if (options.kind != SearchKind::All) {
            tip << tr("Kind: %1").arg(kind_->currentText());
        }
        if (options.subfolders) {
            tip << subfolders_->text();
        }
        if (options.exclude_folders_without_images && exclude_->isEnabled()) {
            tip << exclude_->text();
        }
    }
    conditions_button_->setToolTip(tip.join(QLatin1Char('\n')));
}

int SearchBar::GetConditionsLineWidth() const
{
    return kind_label_->sizeHint().width() + kPadding + kind_->sizeHint().width() + kConditionsGap +
           subfolders_->sizeHint().width() + kConditionsGap + exclude_->sizeHint().width();
}

void SearchBar::FitWidth(int width)
{
    const bool stacked =
        conditions_shown_ && width < kPadding + GetConditionsLineWidth() + kPadding;
    const QBoxLayout::Direction direction =
        stacked ? QBoxLayout::TopToBottom : QBoxLayout::LeftToRight;
    if (direction == conditions_layout_->direction()) {
        return;
    }
    conditions_layout_->setDirection(direction);
    conditions_layout_->setSpacing(stacked ? kPadding : kConditionsGap);
    // The bar's layout asks the row's size again: sizeHint() says it at once.
    conditions_->updateGeometry();
}

void SearchBar::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::FontChange) {
        UpdateIconSize();
    }
    QWidget::changeEvent(event);
}

void SearchBar::UpdateIconSize()
{
    const int side = ToolBarIconSide(font());
    for (QToolButton* button : {conditions_button_, close_}) {
        button->setIconSize(QSize(side, side));
    }
}

QString SearchBar::GetText() const
{
    return field_->text();
}

void SearchBar::SetText(const QString& text)
{
    const QSignalBlocker blocker(field_);
    field_->setText(text);
}

void SearchBar::SetHistory(const QStringList& entries)
{
    history_ = entries;
    history_index_ = -1;
}

void SearchBar::StepHistory(int steps)
{
    // An entry as the text shown is passed by (M29-19, as VS Code's find):
    // the text typed is often the newest, kept as typing paused (M29-06).
    // Compared without the spaces around, as kept.
    const QString shown = field_->text().trimmed();
    const QString typed = history_index_ == -1 ? field_->text() : typed_;
    int index = history_index_;
    do {
        index += steps;
        if (index < -1 || index >= int(history_.size())) {
            return;  // past the oldest; or the text typed already
        }
    } while ((index == -1 ? typed.trimmed() : history_.at(index)) == shown);
    if (history_index_ == -1) {
        typed_ = field_->text();
    }
    history_index_ = index;
    field_->setText(index == -1 ? typed_ : history_.at(index));  // TextChanged()
    emit HistoryStepped();
}

void SearchBar::Open()
{
    // A search begins: ↑ from the newest entry, as the folder tree's find bar
    // (R2-B12); open already (Ctrl+F again), where it is.
    if (isHidden()) {
        history_index_ = -1;
        typed_.clear();
    }
    show();
    raise();  // over the thumbnails, or the message in their place
    field_->setFocus(Qt::ShortcutFocusReason);
    field_->selectAll();
}

void SearchBar::Close()
{
    SetText(QString());
    history_index_ = -1;
    typed_.clear();
    hide();
}

int SearchBar::GetPreferredWidth() const
{
    // The field's frame and margins beside its text: its width for no text.
    const int frame = field_->minimumSizeHint().width();
    const int text = QFontMetrics(field_->font()).averageCharWidth() * kFieldChars;
    int buttons = 0;
    for (const QToolButton* button : {conditions_button_, close_}) {
        buttons += button->sizeHint().width() + kPadding;
    }
    const int width = kPadding + frame + text + kPadding + buttons;
    if (!conditions_shown_) {
        return width;
    }
    return std::max(width, kPadding + GetConditionsLineWidth() + kPadding);
}

bool SearchBar::eventFilter(QObject* watched, QEvent* event)
{
    // A turn of the wheel over the bar, scrolling the thumbnails under it, is
    // no choice of the kind.
    if (watched == kind_ && event->type() == QEvent::Wheel) {
        return true;
    }
    if (watched == field_ && event->type() == QEvent::FocusOut) {
        const Qt::FocusReason reason = static_cast<QFocusEvent*>(event)->reason();
        if (reason != Qt::PopupFocusReason && reason != Qt::ActiveWindowFocusReason) {
            emit FocusLeft();
        }
    }
    if (watched == field_ &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (IsBarKey(*key)) {
            if (event->type() == QEvent::ShortcutOverride) {
                event->accept();  // a key press follows: no shortcut
                return true;
            }
            switch (key->key()) {
                case Qt::Key_Escape:
                    emit CloseRequested();
                    break;
                case Qt::Key_Up:
                    StepHistory(1);
                    break;
                case Qt::Key_Down:
                    StepHistory(-1);
                    break;
                default:
                    emit Accepted();
                    break;
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void SearchBar::paintEvent(QPaintEvent* /*event*/)
{
    // As the toasts and the loading indicator: the colours of a tooltip.
    const ThemeColors& colors = CurrentTheme();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(colors.tooltip_border, 1));
    painter.setBrush(colors.tooltip_background);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
}

}  // namespace tsuzuku
