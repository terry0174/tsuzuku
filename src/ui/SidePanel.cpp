#include "ui/SidePanel.h"

#include <algorithm>
#include <utility>

#include <QAction>
#include <QHBoxLayout>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

#include "ui/ElidedLabel.h"
#include "ui/Icons.h"

namespace tsuzuku {

namespace {

// The title bar's room around its content: the title from the panel's left
// edge as far as the tree's first level, the pin near its right edge.
constexpr int kTitleLeft = 8;
constexpr int kTitleRight = 2;
constexpr int kTitleVertical = 2;
constexpr int kTitleGap = 6;       // between the title and the pin
constexpr int kButtonPadding = 4;  // around a title bar button's icon
constexpr int kDivider = 1;        // the right edge's line
constexpr int kSashWidth = 4;      // where the divider is dragged, inside the edge

}  // namespace

// The panel's right edge, over its content: dragged, it asks for another
// width (WidthDragged()).
class SidePanel::Sash : public QWidget {
public:
    explicit Sash(SidePanel* panel) : QWidget(panel), panel_(panel)
    {
        setObjectName(QStringLiteral("leftPanelSash"));
        setCursor(Qt::SizeHorCursor);
    }

protected:
    void mousePressEvent(QMouseEvent* event) override
    {
        if (event->button() != Qt::LeftButton) {
            event->ignore();
            return;
        }
        dragging_ = true;
        start_x_ = event->globalPosition().x();
        start_width_ = panel_->width();
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (dragging_) {
            emit panel_->WidthDragged(start_width_ +
                                      qRound(event->globalPosition().x() - start_x_));
        }
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (dragging_ && event->button() == Qt::LeftButton) {
            dragging_ = false;
            emit panel_->WidthDragFinished();
        }
    }

private:
    SidePanel* panel_;
    bool dragging_ = false;
    double start_x_ = 0;
    int start_width_ = 0;
};

SidePanel::SidePanel(const QString& title, QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("leftPanel"));
    // The style sheet's background and divider on a plain widget.
    setAttribute(Qt::WA_StyledBackground);
    layout_ = new QVBoxLayout(this);
    layout_->setContentsMargins(0, 0, kDivider, 0);
    layout_->setSpacing(0);

    title_bar_ = new QWidget(this);
    title_bar_->setObjectName(QStringLiteral("leftPanelTitleBar"));
    // Two rows (M28.5-12): the title has the room of the first, but the pin
    // at its right end; the other buttons under them, at the left as far as
    // the title (their icons under its text: a button has its padding) and
    // at the right. Each row a widget of its own, whose layout is told at
    // once when the title or a button asks for another size; a layout in
    // another is not until it is shown (code review: the panel closed, the
    // width of a long title shown before stayed).
    auto* rows = new QVBoxLayout(title_bar_);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->setSpacing(0);
    title_row_ = new QWidget(title_bar_);
    title_layout_ = new QHBoxLayout(title_row_);
    title_layout_->setContentsMargins(kTitleLeft, kTitleVertical, kTitleRight, 0);
    title_layout_->setSpacing(0);
    rows->addWidget(title_row_);
    buttons_row_ = new QWidget(title_bar_);
    buttons_layout_ = new QHBoxLayout(buttons_row_);
    buttons_layout_->setContentsMargins(kTitleLeft - kButtonPadding, 0, kTitleRight,
                                        kTitleVertical);
    buttons_layout_->setSpacing(0);
    buttons_layout_->addStretch();
    rows->addWidget(buttons_row_);
    title_ = new ElidedLabel(title_row_);
    title_->setObjectName(QStringLiteral("leftPanelTitle"));
    // Bold in the interface's font, whatever its size (as the bookmark
    // bubble's title).
    title_->setStyleSheet(QStringLiteral("font-weight: bold;"));
    own_title_ = title;
    title_->SetFullText(title);
    title_layout_->addWidget(title_, 1);
    title_layout_->addSpacing(kTitleGap);
    layout_->addWidget(title_bar_);

    // The pin at the right end of the title's row (設計重點 8.1).
    pin_ = new QAction(ThemedIcon(QStringLiteral("pin")), tr("Pin: the panel stays open"), this);
    pin_->setObjectName(QStringLiteral("actionPinPanel"));
    pin_->setCheckable(true);
    AddTitleButton(pin_, Side::Right);

    sash_ = new Sash(this);
}

void SidePanel::SetContent(QWidget* content)
{
    if (content_ != nullptr) {
        layout_->removeWidget(content_);
        content_->deleteLater();
    }
    content_ = content;
    content_->setParent(this);
    layout_->addWidget(content_, 1);
    sash_->raise();  // the edge over the content
}

QToolButton* SidePanel::AddTitleButton(QAction* action, Side side)
{
    const bool pin = side == Side::Right && (pin_ == nullptr || action == pin_);
    auto* button = new QToolButton(pin ? title_row_ : buttons_row_);
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);  // the keys stay where they are, as the toolbar's
    button->setObjectName(action->objectName() + QStringLiteral("Button"));
    if (!buttons_.isEmpty()) {
        button->setIconSize(buttons_.first()->iconSize());
    }
    if (side == Side::AfterTitle) {
        // Under the title, after the others there.
        buttons_layout_->insertWidget(after_title_, button);
        ++after_title_;
    } else if (pin) {
        title_layout_->addWidget(button);  // at the title's right end
    } else {
        // At the right under it, after the others there.
        buttons_layout_->addWidget(button);
    }
    buttons_.append(button);
    return button;
}

void SidePanel::SetIconSide(int side)
{
    for (QToolButton* button : std::as_const(buttons_)) {
        button->setIconSize(QSize(side, side));
    }
}

int SidePanel::GetMinimumWidth() const
{
    return title_bar_->minimumSizeHint().width() + kDivider;
}

void SidePanel::SetTitle(const QString& title, const QString& tool_tip)
{
    title_->SetFullText(title.isEmpty() ? own_title_ : title);
    title_->SetToolTipText(title.isEmpty() ? QString() : tool_tip);
}

int SidePanel::GetTitleBarWidth() const
{
    // The wider of its rows, the first with its own title.
    const int first = title_row_->sizeHint().width() - title_->sizeHint().width() +
                      title_->SizeHintFor(own_title_).width();
    return std::max(first, buttons_row_->sizeHint().width()) + kDivider;
}

void SidePanel::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    sash_->setGeometry(width() - kSashWidth, 0, kSashWidth, height());
    sash_->raise();
}

PanelShadow::PanelShadow(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("leftPanelShadow"));
    setAttribute(Qt::WA_TransparentForMouseEvents);
}

void PanelShadow::SetColor(const QColor& color)
{
    color_ = color;
    update();
}

void PanelShadow::paintEvent(QPaintEvent* /*event*/)
{
    QPainter painter(this);
    QLinearGradient gradient(0, 0, width(), 0);
    gradient.setColorAt(0, color_);
    QColor clear = color_;
    clear.setAlpha(0);
    gradient.setColorAt(1, clear);
    painter.fillRect(rect(), gradient);
}

}  // namespace tsuzuku
