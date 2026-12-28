#include "ui/PageErrorView.h"

#include <QEvent>
#include <QFontMetrics>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "ui/ErrorText.h"
#include "ui/Icons.h"

namespace tsuzuku {

namespace {

// The icon, in logical pixels.
constexpr int kIconSize = 48;
// The details at most this wide, in average characters of their font: more
// is hard to read; longer lines wrap.
constexpr int kMostDetailChars = 60;

// The details (M16, the owner): as wide as their longest line, at most
// kMostDetailChars, so that their text is under the title in the middle of
// the view. A column of a part of the view put it far to the left of the
// title in a wide view.
class DetailsColumn : public QWidget {
public:
    using QWidget::QWidget;

    QSize sizeHint() const override
    {
        // The labels lay their text out in fractions of a pixel: rounded
        // down, the column could be too narrow for its line, which wrapped
        // (M16 code review).
        int widest = 0;
        for (const QLabel* label : findChildren<QLabel*>(Qt::FindDirectChildrenOnly)) {
            if (!label->isHidden()) {
                const qreal advance = QFontMetricsF(label->font()).horizontalAdvance(label->text());
                widest = std::max(widest, int(std::ceil(advance)));
            }
        }
        const QMargins margins = layout()->contentsMargins();
        const int width = std::min(widest, fontMetrics().averageCharWidth() * kMostDetailChars) +
                          margins.left() + margins.right();
        return {width, heightForWidth(width)};
    }
};

}  // namespace

PageErrorView::PageErrorView(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("errorView"));
    const auto text = [this](const char* name) {
        auto* label = new QLabel(this);
        label->setObjectName(QLatin1String(name));
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setTextFormat(Qt::PlainText);  // names and paths as written
        label->setWordWrap(true);
        return label;
    };
    icon_ = new QLabel(this);
    icon_->setObjectName(QStringLiteral("errorIcon"));
    icon_->setAlignment(Qt::AlignCenter);
    title_ = text("errorTitle");
    title_->setText(tr("This image cannot be shown"));
    title_->setAlignment(Qt::AlignCenter);
    // In the style sheet: the application's sets the fonts (ui.font_size).
    title_->setStyleSheet(QStringLiteral("font-weight: bold;"));
    reason_ = text("errorReason");
    name_ = text("errorName");
    path_ = text("errorPath");
    format_ = text("errorFormat");
    detail_ = text("errorDetail");

    // The details in a column, in the middle below the title.
    details_ = new DetailsColumn(this);
    details_->setObjectName(QStringLiteral("errorDetails"));
    auto* details = new QVBoxLayout(details_);
    details->setContentsMargins(0, 0, 0, 0);
    for (QLabel* label : {reason_, name_, path_, format_, detail_}) {
        label->setParent(details_);
        details->addWidget(label);
    }
    auto* middle = new QHBoxLayout;
    middle->addStretch(1);
    middle->addWidget(details_);
    middle->addStretch(1);
    auto* layout = new QVBoxLayout(this);
    layout->addStretch();
    layout->addWidget(icon_);
    layout->addWidget(title_);
    layout->addSpacing(QFontMetrics(font()).height());
    layout->addLayout(middle);
    layout->addStretch();
}

void PageErrorView::SetError(const LoadError& error)
{
    error_ = error;
    title_->setText(tr("This image cannot be shown"));
    SetLines(FailureIconName(error), ReasonText(error), error.path, FormatAndDecoder(error),
             Detail(error));
}

void PageErrorView::SetListingError(const QString& title, const VfsError& error,
                                    const QString& detail)
{
    error_ = LoadError();
    title_->setText(title);
    SetLines(FailureIconName(error), ListingErrorText(error), error.path, QString(), detail);
}

void PageErrorView::SetTextColor(const QColor& color)
{
    // In a style sheet of its own: under the application's (the theme's), a
    // palette is not to be used (Qt's documentation of QWidget::palette),
    // the style sheet's colour instead.
    const QString sheet =
        color.isValid() ? QStringLiteral("QLabel { color: %1; }").arg(color.name(QColor::HexRgb))
                        : QString();
    if (sheet != styleSheet()) {
        setStyleSheet(sheet);
    }
}

void PageErrorView::ShowIcon()
{
    icon_->setPixmap(
        ThemedIcon(icon_name_).pixmap(QSize(kIconSize, kIconSize), devicePixelRatio()));
}

bool PageErrorView::event(QEvent* event)
{
    // Moved to a screen of another scale: drawn at it, not blurred (AP,
    // M31.5).
    if (event->type() == QEvent::DevicePixelRatioChange && !icon_name_.isEmpty()) {
        ShowIcon();
    }
    return QWidget::event(event);
}

void PageErrorView::SetLines(const QString& icon, const QString& reason, const VfsPath& path,
                             const QString& format, const QString& detail)
{
    icon_name_ = icon;
    ShowIcon();
    reason_->setText(reason);
    name_->setText(path.GetName());
    path_->setText(path.ToDisplayString());
    format_->setText(format);
    format_->setVisible(!format.isEmpty());
    detail_->setText(detail);
    detail_->setVisible(!detail.isEmpty());
    // The layouts inside keep the height they had at a width: measured for
    // another error without being shown (the reading mode's measure), they
    // gave the one before (M16 code review).
    for (int i = 0; i < layout()->count(); ++i) {
        if (QLayout* inner = layout()->itemAt(i)->layout()) {
            inner->invalidate();
        }
    }
    details_->updateGeometry();  // as wide as the new lines
}

}  // namespace tsuzuku
