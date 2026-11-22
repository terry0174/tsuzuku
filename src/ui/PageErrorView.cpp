#include "ui/PageErrorView.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QLabel>
#include <QVBoxLayout>

#include "ui/ErrorText.h"
#include "ui/Icons.h"

namespace tsuzuku {

namespace {

// The icon, in logical pixels.
constexpr int kIconSize = 48;

}  // namespace

PageErrorView::PageErrorView(QWidget* parent) : QWidget(parent)
{
    setObjectName(QStringLiteral("errorView"));
    const auto text = [this](const char* name) {
        auto* label = new QLabel(this);
        label->setObjectName(QLatin1String(name));
        label->setTextInteractionFlags(Qt::TextSelectableByMouse);
        label->setWordWrap(true);
        return label;
    };
    icon_ = new QLabel(this);
    icon_->setAlignment(Qt::AlignCenter);
    QLabel* title = text("errorTitle");
    title->setText(tr("This image cannot be shown"));
    title->setAlignment(Qt::AlignCenter);
    // In the style sheet: the application's sets the fonts (ui.font_size).
    title->setStyleSheet(QStringLiteral("font-weight: bold;"));
    reason_ = text("errorReason");
    name_ = text("errorName");
    path_ = text("errorPath");
    format_ = text("errorFormat");
    detail_ = text("errorDetail");

    // The details in a column, in the middle below the title.
    auto* details = new QVBoxLayout;
    for (QLabel* label : {reason_, name_, path_, format_, detail_}) {
        details->addWidget(label);
    }
    auto* middle = new QHBoxLayout;
    middle->addStretch(1);
    middle->addLayout(details, 4);
    middle->addStretch(1);
    auto* layout = new QVBoxLayout(this);
    layout->addStretch();
    layout->addWidget(icon_);
    layout->addWidget(title);
    layout->addSpacing(QFontMetrics(font()).height());
    layout->addLayout(middle);
    layout->addStretch();
}

void PageErrorView::SetError(const LoadError& error)
{
    error_ = error;
    icon_->setPixmap(ThemedIcon(QStringLiteral("image-error"))
                         .pixmap(QSize(kIconSize, kIconSize), devicePixelRatio()));
    reason_->setText(ReasonText(error));
    name_->setText(error.path.GetName());
    path_->setText(error.path.ToDisplayString());
    const QString format = FormatAndDecoder(error);
    format_->setText(format);
    format_->setVisible(!format.isEmpty());
    const QString detail = Detail(error);
    detail_->setText(detail);
    detail_->setVisible(!detail.isEmpty());
}

}  // namespace tsuzuku
