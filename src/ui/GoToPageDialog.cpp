#include "ui/GoToPageDialog.h"

#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>

namespace tsuzuku {

GoToPageDialog::GoToPageDialog(int page, int count, QWidget* parent) : QDialog(parent)
{
    setWindowTitle(tr("Go to Page"));
    const int last = std::max(1, count);
    page_ = new QSpinBox(this);
    page_->setObjectName(QStringLiteral("pageSpinBox"));
    page_->setRange(1, last);
    page_->setValue(std::clamp(page, 1, last));
    auto* label = new QLabel(tr("Page (%1–%2):").arg(1).arg(last), this);
    label->setObjectName(QStringLiteral("pageLabel"));
    label->setBuddy(page_);

    // OK is the default button: Enter in the number goes to the page.
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* row = new QHBoxLayout;
    row->addWidget(label);
    row->addWidget(page_, 1);
    auto* layout = new QVBoxLayout(this);
    layout->addLayout(row);
    layout->addWidget(buttons);

    // The page shown, selected: typing replaces it.
    page_->setFocus();
    page_->selectAll();
}

int GoToPageDialog::GetPage() const
{
    return page_->value();
}

}  // namespace tsuzuku
