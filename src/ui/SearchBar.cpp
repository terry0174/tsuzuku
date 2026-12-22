#include "ui/SearchBar.h"

#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPainter>
#include <QPen>
#include <QToolButton>

#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

constexpr qreal kRadius = 6;     // of the corners, as the toasts'
constexpr int kPadding = 4;      // around the field and the button, and between them
constexpr int kFieldChars = 20;  // the width of the field, in average characters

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
    subfolders_ = AddToggle("searchSubfoldersButton", QStringLiteral("folder-tree"),
                            tr("Include Subfolders"));
    images_ = AddToggle("searchImagesButton", QStringLiteral("image"), tr("Images Only"));
    folders_ =
        AddToggle("searchFoldersButton", QStringLiteral("folder"), tr("Folders and Archives Only"));
    connect(subfolders_, &QToolButton::toggled, this, [this] {
        UpdatePrompt();
        emit OptionsChanged();
    });
    // At most one kind: the other one off first, without a change of its own.
    for (QToolButton* kind : {images_, folders_}) {
        QToolButton* other = kind == images_ ? folders_ : images_;
        connect(kind, &QToolButton::toggled, this, [this, other](bool on) {
            if (on && other->isChecked()) {
                const QSignalBlocker blocker(other);
                other->setChecked(false);
            }
            emit OptionsChanged();
        });
    }
    close_ = new QToolButton(this);
    close_->setObjectName(QStringLiteral("searchCloseButton"));
    close_->setAutoRaise(true);
    close_->setFocusPolicy(Qt::NoFocus);  // the keys stay in the field
    close_->setIcon(ThemedIcon(QStringLiteral("close")));
    close_->setToolTip(tr("Close (Esc)"));
    connect(close_, &QToolButton::clicked, this, &SearchBar::CloseRequested);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(kPadding, kPadding, kPadding, kPadding);
    layout->setSpacing(kPadding);
    layout->addWidget(field_, 1);
    for (QToolButton* toggle : {subfolders_, images_, folders_}) {
        layout->addWidget(toggle);
    }
    layout->addWidget(close_);
    UpdateIconSize();
    UpdatePrompt();
    hide();
}

QToolButton* SearchBar::AddToggle(const char* name, const QString& icon, const QString& tip)
{
    auto* toggle = new QToolButton(this);
    toggle->setObjectName(QLatin1String(name));
    toggle->setAutoRaise(true);
    toggle->setCheckable(true);
    toggle->setFocusPolicy(Qt::NoFocus);  // the keys stay in the field
    toggle->setIcon(ThemedIcon(icon));
    toggle->setToolTip(tip);
    return toggle;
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
    if (images_->isChecked()) {
        options.kind = SearchKind::Images;
    } else if (folders_->isChecked()) {
        options.kind = SearchKind::FoldersAndArchives;
    }
    return options;
}

void SearchBar::SetOptions(const SearchOptions& options)
{
    for (QToolButton* toggle : {subfolders_, images_, folders_}) {
        const QSignalBlocker blocker(toggle);
        toggle->setChecked(toggle == subfolders_ ? options.subfolders
                           : toggle == images_   ? options.kind == SearchKind::Images
                                                 : options.kind == SearchKind::FoldersAndArchives);
    }
    UpdatePrompt();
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
    for (QToolButton* button : {subfolders_, images_, folders_, close_}) {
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
    const int index = history_index_ + steps;
    if (index < -1 || index >= int(history_.size())) {
        return;  // past the oldest; or the text typed already
    }
    if (history_index_ == -1) {
        typed_ = field_->text();
    }
    history_index_ = index;
    field_->setText(index == -1 ? typed_ : history_.at(index));  // TextChanged()
}

void SearchBar::Open()
{
    show();
    raise();  // over the thumbnails, or the message in their place
    field_->setFocus(Qt::ShortcutFocusReason);
    field_->selectAll();
}

void SearchBar::Close()
{
    SetText(QString());
    hide();
}

int SearchBar::GetPreferredWidth() const
{
    // The field's frame and margins beside its text: its width for no text.
    const int frame = field_->minimumSizeHint().width();
    const int text = QFontMetrics(field_->font()).averageCharWidth() * kFieldChars;
    int buttons = 0;
    for (const QToolButton* button : {subfolders_, images_, folders_, close_}) {
        buttons += button->sizeHint().width() + kPadding;
    }
    return kPadding + frame + text + kPadding + buttons;
}

bool SearchBar::eventFilter(QObject* watched, QEvent* event)
{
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
