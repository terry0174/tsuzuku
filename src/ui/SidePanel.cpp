#include "ui/SidePanel.h"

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
constexpr int kTitleGap = 6;   // between the title and the buttons after it
constexpr int kDivider = 1;    // the right edge's line
constexpr int kSashWidth = 4;  // where the divider is dragged, inside the edge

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
    title_layout_ = new QHBoxLayout(title_bar_);
    title_layout_->setContentsMargins(kTitleLeft, kTitleVertical, kTitleRight, kTitleVertical);
    title_layout_->setSpacing(0);
    title_ = new ElidedLabel(title_bar_);
    title_->setObjectName(QStringLiteral("leftPanelTitle"));
    // Bold in the interface's font, whatever its size (as the bookmark
    // bubble's title).
    title_->setStyleSheet(QStringLiteral("font-weight: bold;"));
    own_title_ = title;
    title_->SetFullText(title);
    title_layout_->addWidget(title_);
    title_layout_->addSpacing(kTitleGap);
    title_layout_->addStretch();
    layout_->addWidget(title_bar_);

    // The pin at the right end (設計重點 8.1).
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
    auto* button = new QToolButton(title_bar_);
    button->setDefaultAction(action);
    button->setAutoRaise(true);
    button->setFocusPolicy(Qt::NoFocus);  // the keys stay where they are, as the toolbar's
    button->setObjectName(action->objectName() + QStringLiteral("Button"));
    if (!buttons_.isEmpty()) {
        button->setIconSize(buttons_.first()->iconSize());
    }
    if (side == Side::AfterTitle) {
        // After the title, its gap and the others after it.
        title_layout_->insertWidget(2 + after_title_, button);
        ++after_title_;
    } else if (pin_ == nullptr || action == pin_) {
        title_layout_->addWidget(button);  // the pin, last
    } else {
        // Before the pin, after the others at the right.
        title_layout_->insertWidget(title_layout_->count() - 1, button);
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
    return title_bar_->sizeHint().width() - title_->sizeHint().width() +
           title_->SizeHintFor(own_title_).width() + kDivider;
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
