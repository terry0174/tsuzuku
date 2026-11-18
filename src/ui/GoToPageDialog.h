#pragma once

#include <QDialog>

class QSpinBox;

namespace tsuzuku {

// Ctrl+G, or a click on the page number (docs/milestones/M7-preview-mode.md,
// 圖 6): the number of the page to go to, typed over the page shown, which is
// selected. Enter goes there, Esc does not.
class GoToPageDialog : public QDialog {
    Q_OBJECT

public:
    // page: the page shown, of count pages, both counted from 1.
    GoToPageDialog(int page, int count, QWidget* parent = nullptr);

    // The page chosen, from 1.
    int GetPage() const;

private:
    QSpinBox* page_ = nullptr;
};

}  // namespace tsuzuku
