#pragma once

#include <QColor>
#include <QWidget>

class QAction;
class QToolButton;
class QVBoxLayout;

namespace tsuzuku {

// A panel of the window's left bar (docs/milestones/M28.5-left-bar.md,
// 設計重點 3, 8): a title bar over its content, one row (M28.5-16; two in
// M28.5-12): the title, which can be clicked (TitleClicked()), and the pin at
// its right end. In the toolbar's colours with a divider on its right edge
// (the style sheet's QWidget#leftPanel, 設計重點 3.6), which drags its width.
// The window places it: beside the content while it is pinned with the bar
// shown always, over it otherwise.
class SidePanel : public QWidget {
    Q_OBJECT

public:
    explicit SidePanel(const QString& title, QWidget* parent = nullptr);

    // Under the title bar, taking the rest of the panel.
    void SetContent(QWidget* content);
    // Between the title bar and the content, shown and hidden by itself: the
    // folder tree's find bar (docs/milestones/M29.5-tree-jump-redo.md,
    // 設計重點 2, 圖 2).
    void SetFindBar(QWidget* bar);
    QWidget* GetContent() const { return content_; }
    // The pin (設計重點 3.2): checked while the panel is pinned.
    QAction* GetPinAction() const { return pin_; }
    // The title bar's icons as large as the toolbar's (ToolBarIconSide()).
    void SetIconSide(int side);
    // The title: what the panel shows now (the folder tree's location,
    // docs/milestones/M28.5-left-bar.md, 設計重點 8.1), shortened in the
    // middle when long, the tooltip whatever the room; none, its own (as
    // made), the whole of it its tooltip if shortened.
    void SetTitle(const QString& title, const QString& tool_tip);
    // Whether the title can be clicked (TitleClicked()): lit under the mouse
    // and pressed as the toolbar's buttons (設計重點 8.1, M28.5-16); not, its
    // text only.
    void SetTitleClickable(bool clickable);
    bool IsTitleClickable() const;
    // The narrowest it can be: the pin there, the title short to "…"
    // (設計重點 3.5); the find bar's buttons there too while it shows
    // (M29.5).
    int GetMinimumWidth() const;
    // The width the title bar wants with its own title in full, whatever it
    // shows now (設計重點 3.5).
    int GetTitleBarWidth() const;

signals:
    // The divider dragged to make it width wide, the window to say how wide
    // it can be; let go (WidthDragFinished()) to be remembered.
    void WidthDragged(int width);
    void WidthDragFinished();
    // The title clicked while it can be.
    void TitleClicked();

protected:
    void resizeEvent(QResizeEvent* event) override;

private:
    class Sash;
    class Title;

    QString own_title_;
    QWidget* title_bar_ = nullptr;
    Title* title_ = nullptr;
    QVBoxLayout* layout_ = nullptr;
    QWidget* content_ = nullptr;
    QWidget* find_bar_ = nullptr;
    QAction* pin_ = nullptr;
    QToolButton* pin_button_ = nullptr;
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
