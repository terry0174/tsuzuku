#pragma once

#include <QWidget>

#include "diagnostics/LoadError.h"

class QLabel;

namespace tsuzuku {

// The error placeholder of a page that cannot be shown (docs/milestones/
// M7-preview-mode.md, 圖 5; the reading mode's too, M14): an icon, a title,
// and why it failed, its name, its path, its format and the library's message
// in text that can be selected and copied. Over a panel's viewport it is
// see-through: what is beside the text (its background, a click, a drag, the
// wheel) is the panel's; the text takes the clicks, to be selected. Named
// "errorView", its labels "errorTitle", "errorReason", "errorName",
// "errorPath", "errorFormat" and "errorDetail", in "errorDetails".
class PageErrorView : public QWidget {
    Q_OBJECT

public:
    explicit PageErrorView(QWidget* parent = nullptr);

    // Shows error; the icon is drawn now, in the colours of the theme as it
    // is.
    void SetError(const LoadError& error);
    const LoadError& GetError() const { return error_; }

private:
    LoadError error_;
    QLabel* icon_ = nullptr;
    QLabel* reason_ = nullptr;
    QLabel* name_ = nullptr;
    QLabel* path_ = nullptr;
    QLabel* format_ = nullptr;
    QLabel* detail_ = nullptr;
    QWidget* details_ = nullptr;  // the labels after the title (M16)
};

}  // namespace tsuzuku
