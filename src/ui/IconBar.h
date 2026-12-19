#pragma once

#include <QList>
#include <QWidget>

class QAction;
class QToolButton;
class QVBoxLayout;

namespace tsuzuku {

// The icon bar of the window's left bar (docs/milestones/M28.5-left-bar.md,
// 設計重點 1): a button for each panel, top down, each its panel's action;
// the action checked while its panel is open, its button shows pressed. In
// the toolbar's colours with a divider on its right edge (the style sheet's
// QWidget#iconBar, 設計重點 1.4). The window places it: beside the content,
// or over it while it floats (設計重點 2).
class IconBar : public QWidget {
    Q_OBJECT

public:
    explicit IconBar(QWidget* parent = nullptr);

    // A button for action, below the others: its icon, its tooltip and its
    // checked state are the action's.
    QToolButton* AddButton(QAction* action);
    // The icons as large as the toolbar's (ToolBarIconSide()), with the
    // interface's font.
    void SetIconSide(int side);

private:
    QVBoxLayout* layout_ = nullptr;
    QList<QToolButton*> buttons_;
};

}  // namespace tsuzuku
