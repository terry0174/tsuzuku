#include "ui/ResultsTag.h"
#include "ui/PlainText.h"

#include <QEvent>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QPainter>
#include <QPen>
#include <QToolButton>

#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

constexpr qreal kRadius = 6;  // of the corners, as the search bar's
constexpr int kPadding = 2;   // around the buttons

}  // namespace

ResultsTag::ResultsTag(QWidget* parent) : QWidget(parent)
{
    button_ = new QToolButton(this);
    button_->setObjectName(QStringLiteral("resultsTagButton"));
    button_->setAutoRaise(true);
    button_->setFocusPolicy(Qt::NoFocus);  // the keys stay where they are
    button_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button_->setIcon(ThemedIcon(QStringLiteral("search")));
    connect(button_, &QToolButton::clicked, this, &ResultsTag::Clicked);
    close_ = new QToolButton(this);
    close_->setObjectName(QStringLiteral("resultsTagClose"));
    close_->setAutoRaise(true);
    close_->setFocusPolicy(Qt::NoFocus);
    close_->setIcon(ThemedIcon(QStringLiteral("close")));
    close_->setToolTip(tr("Stop Going Through the Search Results"));
    connect(close_, &QToolButton::clicked, this, &ResultsTag::CloseClicked);
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(kPadding, kPadding, kPadding, kPadding);
    layout->setSpacing(0);
    layout->addWidget(button_);
    layout->addWidget(close_);
    const int side = ToolBarIconSide(font());
    SetIconSize(QSize(side, side));
}

void ResultsTag::SetResults(const QString& text, int index, int count)
{
    text_ = text;
    index_ = index;
    count_ = count;
    button_->setToolTip(PlainToolTip(tr("Back to the Search Results for \"%1\"").arg(text)));
    UpdateLabel();
}

void ResultsTag::SetIconSize(const QSize& size)
{
    button_->setIconSize(size);
    close_->setIconSize(size);
}

void ResultsTag::UpdateLabel()
{
    const QFontMetrics metrics(button_->font());
    // "&" as typed, no mnemonic (docs/milestones/M31-bug-fixes.md).
    const QString text =
        metrics.elidedText(text_, Qt::ElideRight, metrics.averageCharWidth() * kMaxTextChars)
            .replace(u'&', QStringLiteral("&&"));
    button_->setText(tr("%1 %2 / %3",
                        "the text searched for, the place among the results, "
                        "how many")
                         .arg(text, QString::number(index_ + 1), QString::number(count_)));
}

void ResultsTag::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::FontChange) {
        UpdateLabel();  // cut short for the font
    }
    QWidget::changeEvent(event);
}

void ResultsTag::paintEvent(QPaintEvent* /*event*/)
{
    // As the search bar: the colours of a tooltip.
    const ThemeColors& colors = CurrentTheme();
    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen(colors.tooltip_border, 1));
    painter.setBrush(colors.tooltip_background);
    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), kRadius, kRadius);
}

}  // namespace tsuzuku
