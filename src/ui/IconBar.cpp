#include "ui/IconBar.h"

#include <utility>

#include <QAction>
#include <QToolButton>
#include <QVBoxLayout>

namespace tsuzuku {

namespace {

// Around the buttons, the toolbar's padding turned on its side (the style
// sheet's QToolBar: 3 by 6 pixels), so that its buttons look as the
// toolbar's; the divider on the right edge, one pixel more there.
constexpr int kSideMargin = 6;
constexpr int kEndMargin = 3;
constexpr int kDivider = 1;
constexpr int kSpacing = 2;  // the toolbar's

}  // namespace

IconBar::IconBar(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("iconBar"));
    // The style sheet's background and divider on a plain widget.
    setAttribute(Qt::WA_StyledBackground);
    layout_ = new QVBoxLayout(this);
    layout_->setContentsMargins(kSideMargin, kEndMargin, kSideMargin + kDivider, kEndMargin);
    layout_->setSpacing(kSpacing);
    layout_->addStretch();  // the buttons at the top
}

QToolButton* IconBar::AddButton(QAction* action)
{
    auto* button = new QToolButton(this);
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);  // the keys stay with the page, as the toolbar's
    button->setObjectName(action->objectName() + QStringLiteral("Button"));
    layout_->insertWidget(layout_->count() - 1, button);
    buttons_.append(button);
    return button;
}

void IconBar::SetIconSide(int side)
{
    for (QToolButton* button : std::as_const(buttons_)) {
        button->setIconSize(QSize(side, side));
    }
}

}  // namespace tsuzuku
