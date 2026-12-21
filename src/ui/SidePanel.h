#pragma once

#include <QColor>
#include <QWidget>

class QAction;
class QHBoxLayout;
class QToolButton;
class QVBoxLayout;

namespace tsuzuku {

class ElidedLabel;

// A panel of the window's left bar (docs/milestones/M28.5-left-bar.md,
// 設計重點 3, 8): a title bar over its content, two rows (M28.5-12): the
// title, the pin at the right end; under them the buttons "after the title"
// at the left (the folders beside), the others at the right (the tree's). In the toolbar's colours
// with a divider on its right edge (the style sheet's QWidget#leftPanel, 設計重點 3.6), which drags
// its width. The window places it: beside the content while it is pinned with the bar shown always,
// over it otherwise.
class SidePanel : public QWidget {
    Q_OBJECT

public:
    explicit SidePanel(const QString& title, QWidget* parent = nullptr);

    // Under the title bar, taking the rest of the panel.
    void SetContent(QWidget* content);
    QWidget* GetContent() const { return content_; }
    // A button on the title bar for action: its icon, tooltip and enabled
    // state are the action's. Under the title, at the left (after those
    // before it) or at the right.
    enum class Side { AfterTitle, Right };
    QToolButton* AddTitleButton(QAction* action, Side side);
    // The pin (設計重點 3.2): checked while the panel is pinned.
    QAction* GetPinAction() const { return pin_; }
    // The title bar's icons as large as the toolbar's (ToolBarIconSide()).
    void SetIconSide(int side);
    // The title: what the panel shows now (the folder tree's location,
    // docs/milestones/M28.5-left-bar.md, 設計重點 8.1), shortened in the
    // middle when long, the tooltip whatever the room; none, its own (as
    // made), the whole of it its tooltip if shortened.
    void SetTitle(const QString& title, const QString& tool_tip);
    // The narrowest it can be: the title bar's buttons all there, the title
    // short to "…" (設計重點 3.5).
    int GetMinimumWidth() const;
    // The width the title bar wants with its own title in full, whatever it
    // shows now (設計重點 3.5).
    int GetTitleBarWidth() const;

signals:
    // The divider dragged to make it width wide, the window to say how wide
    // it can be; let go (WidthDragFinished()) to be remembered.
    void WidthDragged(int width);
    void WidthDragFinished();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    class Sash;

    QString own_title_;
    QWidget* title_bar_ = nullptr;
    QWidget* title_row_ = nullptr;           // the title and the pin
    QWidget* buttons_row_ = nullptr;         // the other buttons, under them
    QHBoxLayout* title_layout_ = nullptr;    // the title, the pin at the right end
    QHBoxLayout* buttons_layout_ = nullptr;  // the other buttons, under it
    ElidedLabel* title_ = nullptr;
    int after_title_ = 0;  // the buttons after the title so far
    QVBoxLayout* layout_ = nullptr;
    QWidget* content_ = nullptr;
    QAction* pin_ = nullptr;
    QList<QToolButton*> buttons_;
    Sash* sash_ = nullptr;
};

// The shadow at the right edge of a panel floating over the content
// (設計重點 3.6): a sibling of the panel just beside it, letting the mouse
// through to what it covers.
class PanelShadow : public QWidget {
    Q_OBJECT

public:
    static constexpr int kWidth = 10;  // logical pixels

    explicit PanelShadow(QWidget* parent = nullptr);
    // How dark it is at the panel's edge: darker in the dark theme.
    void SetColor(const QColor& color);

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    QColor color_;
};

}  // namespace tsuzuku
