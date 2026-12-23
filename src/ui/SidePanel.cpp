#include "ui/SidePanel.h"

#include <QAction>
#include <QHBoxLayout>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>

#include "ui/Appearance.h"
#include "ui/ElidedLabel.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// The title bar's room around its content: the title's text from the panel's
// left edge as far as the tree's first level, the pin near its right edge.
constexpr int kTitleLeft = 8;
constexpr int kTitleRight = 2;
constexpr int kTitleVertical = 2;
constexpr int kTitleGap = 6;  // between the title and the pin
// Around the title's text, lit under the mouse as a button's background
// (the style sheet's QToolButton: its padding, its corners).
constexpr int kTitlePadding = 4;
constexpr qreal kTitleCorner = 5;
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

// The title (設計重點 8.1): shortened in the middle as an ElidedLabel; while
// it can be clicked, lit under the mouse and pressed in the toolbar's
// buttons' colours, a click its panel's TitleClicked() (M28.5-16).
class SidePanel::Title : public ElidedLabel {
public:
    Title(SidePanel* panel, QWidget* parent) : ElidedLabel(parent), panel_(panel) {}

    void SetClickable(bool clickable)
    {
        if (clickable_ != clickable) {
            clickable_ = clickable;
            pressed_ = false;
            update();
        }
    }
    bool IsClickable() const { return clickable_; }

protected:
    void enterEvent(QEnterEvent* event) override
    {
        ElidedLabel::enterEvent(event);
        update();
    }
    void leaveEvent(QEvent* event) override
    {
        ElidedLabel::leaveEvent(event);
        update();
    }
    void mousePressEvent(QMouseEvent* event) override
    {
        if (clickable_ && event->button() == Qt::LeftButton) {
            pressed_ = true;
            update();
            event->accept();
            return;
        }
        ElidedLabel::mousePressEvent(event);
    }
    void mouseReleaseEvent(QMouseEvent* event) override
    {
        if (pressed_ && event->button() == Qt::LeftButton) {
            pressed_ = false;
            update();
            event->accept();
            // Let go on it, as a button's click.
            if (clickable_ && rect().contains(event->position().toPoint())) {
                emit panel_->TitleClicked();
            }
            return;
        }
        ElidedLabel::mouseReleaseEvent(event);
    }
    void paintEvent(QPaintEvent* event) override
    {
        if (clickable_ && (pressed_ || underMouse())) {
            const ThemeColors& colors = CurrentTheme();
            QPainter painter(this);
            painter.setRenderHint(QPainter::Antialiasing);
            painter.setPen(Qt::NoPen);
            painter.setBrush(pressed_ ? colors.pressed : colors.hover);
            painter.drawRoundedRect(QRectF(rect()), kTitleCorner, kTitleCorner);
        }
        ElidedLabel::paintEvent(event);
    }

private:
    SidePanel* panel_;
    bool clickable_ = false;
    bool pressed_ = false;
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
    // One row (M28.5-16): the title takes its room but for the pin at its
    // right end; its text where the tree's first level is, its lit
    // background a button's padding around it.
    auto* row = new QHBoxLayout(title_bar_);
    row->setContentsMargins(kTitleLeft - kTitlePadding, kTitleVertical, kTitleRight,
                            kTitleVertical);
    row->setSpacing(0);
    title_ = new Title(this, title_bar_);
    title_->setObjectName(QStringLiteral("leftPanelTitle"));
    // Bold in the interface's font, whatever its size (as the bookmark
    // bubble's title).
    title_->setStyleSheet(
        QStringLiteral("font-weight: bold; padding: 0px %1px;").arg(kTitlePadding));
    own_title_ = title;
    title_->SetFullText(title);
    row->addWidget(title_, 1);
    row->addSpacing(kTitleGap);
    layout_->addWidget(title_bar_);

    // The pin at the right end (設計重點 8.1).
    pin_ = new QAction(ThemedIcon(QStringLiteral("pin")), tr("Pin: the panel stays open"), this);
    pin_->setObjectName(QStringLiteral("actionPinPanel"));
    pin_->setCheckable(true);
    pin_button_ = new QToolButton(title_bar_);
    pin_button_->setDefaultAction(pin_);
    pin_button_->setAutoRaise(true);
    pin_button_->setFocusPolicy(Qt::NoFocus);  // the keys stay where they are, as the toolbar's
    pin_button_->setObjectName(QStringLiteral("actionPinPanelButton"));
    row->addWidget(pin_button_);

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

void SidePanel::SetFindBar(QWidget* bar)
{
    find_bar_ = bar;
    bar->setParent(this);
    layout_->insertWidget(1, bar);  // under the title bar
    sash_->raise();
}

void SidePanel::SetIconSide(int side)
{
    pin_button_->setIconSize(QSize(side, side));
}

int SidePanel::GetMinimumWidth() const
{
    int least = title_bar_->minimumSizeHint().width();
    if (find_bar_ != nullptr && find_bar_->isVisibleTo(this)) {
        least = std::max(least, find_bar_->minimumSizeHint().width());
    }
    return least + kDivider;
}

void SidePanel::SetTitle(const QString& title, const QString& tool_tip)
{
    title_->SetFullText(title.isEmpty() ? own_title_ : title);
    title_->SetToolTipText(title.isEmpty() ? QString() : tool_tip);
}

void SidePanel::SetTitleClickable(bool clickable)
{
    title_->SetClickable(clickable);
}

bool SidePanel::IsTitleClickable() const
{
    return title_->IsClickable();
}

int SidePanel::GetTitleBarWidth() const
{
    // With its own title.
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
