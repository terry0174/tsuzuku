#include "ui/TreeFindBar.h"

#include <QEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QStyle>
#include <QToolButton>

#include "ui/Icons.h"

namespace tsuzuku {

namespace {

// Around the row: the title bar's sides, nothing above (under the title),
// a little room under it before the tree.
constexpr int kSide = 6;
constexpr int kBottom = 6;
constexpr int kSpacing = 1;
// The count from the field's right edge: within its padding (the style
// sheet's QLineEdit).
constexpr int kCountInside = 6;

enum class BarKey { None, Next, Previous, Close };

// The keys the bar takes from the field before the window's shortcuts.
BarKey BarKeyOf(const QKeyEvent& key)
{
    const Qt::KeyboardModifiers held = key.modifiers() & ~Qt::KeypadModifier;
    const bool shift = held == Qt::ShiftModifier;
    if (held != Qt::NoModifier && !shift) {
        return BarKey::None;
    }
    switch (key.key()) {
        case Qt::Key_Return:
        case Qt::Key_Enter:
        case Qt::Key_F3:
            return shift ? BarKey::Previous : BarKey::Next;
        case Qt::Key_Down:
            return shift ? BarKey::None : BarKey::Next;
        case Qt::Key_Up:
            return shift ? BarKey::None : BarKey::Previous;
        case Qt::Key_Escape:
            return shift ? BarKey::None : BarKey::Close;
        default:
            return BarKey::None;
    }
}

}  // namespace

TreeFindBar::TreeFindBar(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("treeFindBar"));
    auto* row = new QHBoxLayout(this);
    row->setContentsMargins(kSide, 0, kSide, kBottom);
    row->setSpacing(kSpacing);
    field_ = new QLineEdit(this);
    field_->setObjectName(QStringLiteral("treeFindField"));
    field_->setToolTip(tr("Find a folder listed in the tree"));
    field_->installEventFilter(this);
    // The count in it, at its right (M29.5-03); a click there is the field's.
    count_ = new QLabel(field_);
    count_->setObjectName(QStringLiteral("treeFindCount"));
    count_->setAttribute(Qt::WA_TransparentForMouseEvents);
    count_->hide();
    // As typed: an input method's composition is not the text until chosen.
    connect(field_, &QLineEdit::textChanged, this, [this](const QString& text) {
        UpdateButtons();
        PlaceCount();
        emit TextChanged(text);
    });
    row->addWidget(field_, 1);
    const auto add = [this, row](const char* name, const char* icon, const QString& tip) {
        auto* button = new QToolButton(this);
        button->setObjectName(QLatin1String(name));
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);  // the keys stay in the field
        button->setIcon(ThemedIcon(QLatin1String(icon)));
        button->setToolTip(tip);
        row->addWidget(button);
        return button;
    };
    previous_ = add("treeFindPreviousButton", "find-previous", tr("Previous (Shift+Enter)"));
    next_ = add("treeFindNextButton", "find-next", tr("Next (Enter)"));
    close_ = add("treeFindCloseButton", "close", tr("Close (Esc)"));
    connect(previous_, &QToolButton::clicked, this, &TreeFindBar::PreviousRequested);
    connect(next_, &QToolButton::clicked, this, &TreeFindBar::NextRequested);
    connect(close_, &QToolButton::clicked, this, &TreeFindBar::CloseRequested);
    UpdateButtons();
    hide();
}

QString TreeFindBar::GetText() const
{
    return field_->text();
}

void TreeFindBar::Open()
{
    show();
    field_->setFocus(Qt::ShortcutFocusReason);
    field_->selectAll();
}

void TreeFindBar::Close()
{
    hide();
    const QSignalBlocker blocker(field_);
    field_->clear();
    counted_ = false;
    PlaceCount();
    SetNoMatch(false);
    UpdateButtons();
}

void TreeFindBar::SetCount(int current, int total)
{
    count_->setText(total <= 0    ? QStringLiteral("0/0")
                    : current > 0 ? QStringLiteral("%1/%2").arg(current).arg(total)
                                  : QStringLiteral("-/%1").arg(total));
    counted_ = true;
    PlaceCount();
}

QString TreeFindBar::GetCountText() const
{
    return count_->isHidden() ? QString() : count_->text();
}

void TreeFindBar::PlaceCount()
{
    const bool shown = counted_ && !field_->text().trimmed().isEmpty();
    count_->setVisible(shown);
    if (!shown) {
        field_->setTextMargins(0, 0, 0, 0);
        return;
    }
    count_->adjustSize();
    field_->setTextMargins(0, 0, count_->width() + kCountInside, 0);
    count_->move(field_->width() - count_->width() - kCountInside,
                 (field_->height() - count_->height()) / 2);
}

void TreeFindBar::SetNoMatch(bool no_match)
{
    if (no_match == no_match_) {
        return;
    }
    no_match_ = no_match;
    // Framed by the style sheet's QLineEdit[noMatch="true"].
    field_->setProperty("noMatch", no_match);
    field_->style()->unpolish(field_);
    field_->style()->polish(field_);
    field_->update();
    UpdateButtons();
}

void TreeFindBar::SetIconSide(int side)
{
    for (QToolButton* button : {previous_, next_, close_}) {
        button->setIconSize(QSize(side, side));
    }
}

void TreeFindBar::UpdateButtons()
{
    const bool can_go = !field_->text().trimmed().isEmpty() && !no_match_;
    previous_->setEnabled(can_go);
    next_->setEnabled(can_go);
}

bool TreeFindBar::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == field_ && event->type() == QEvent::Resize) {
        PlaceCount();  // at its right still
    }
    if (watched == field_ &&
        (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress)) {
        const BarKey key = BarKeyOf(*static_cast<QKeyEvent*>(event));
        if (key != BarKey::None) {
            if (event->type() == QEvent::ShortcutOverride) {
                event->accept();  // a key press follows: no shortcut
                return true;
            }
            switch (key) {
                case BarKey::Next:
                    emit NextRequested();
                    break;
                case BarKey::Previous:
                    emit PreviousRequested();
                    break;
                default:
                    emit CloseRequested();
                    break;
            }
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

}  // namespace tsuzuku
