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
// them: going back to the items, closing, and Up, which does nothing in one
// line (the thumbnail view moves its selection with the arrows).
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
    field_->setPlaceholderText(tr("Search this folder"));
    field_->installEventFilter(this);
    // As typed: an input method's composition is not the text until chosen.
    connect(field_, &QLineEdit::textChanged, this, &SearchBar::TextChanged);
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
    layout->addWidget(close_);
    UpdateIconSize();
    hide();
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
    close_->setIconSize(QSize(side, side));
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
    return kPadding + frame + text + kPadding + close_->sizeHint().width() + kPadding;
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
