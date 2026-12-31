#pragma once

#include <QList>
#include <QListWidget>

namespace tsuzuku {

// The categories of the settings dialog in a list at its left
// (docs/milestones/M32.5-interface-structure.md, 實作時的決定 1): their names
// with the letter underlined, as the tabs' were; Alt and the letter go to one
// from anywhere in its window, as the tabs' did (M15). A line between groups
// of them, which the arrows and the mouse pass over.
class CategoryList : public QListWidget {
    Q_OBJECT

public:
    explicit CategoryList(QWidget* parent = nullptr);

    // The next category, named name with & before its letter.
    void AddCategory(const QString& name);
    // A line after the categories so far.
    void AddSeparator();

    int CategoryCount() const;
    QString CategoryName(int category) const;
    // -1 for none (no category yet).
    int CurrentCategory() const;
    void SetCurrentCategory(int category);
    // The next and the previous category, round at the ends: the dialog's
    // Ctrl+Tab and Ctrl+Shift+Tab, as with tabs.
    void Next();
    void Previous();

    // As wide as the widest name in the font it has, and at least width
    // (SetWidthAtLeast()).
    QSize sizeHint() const override;
    // At least width wide: what is under it on the sidebar (the settings'
    // Restore All, M32.5-02) within it, whatever a language makes of them.
    void SetWidthAtLeast(int width);
    // The categories' rows: two lines; in a list not that tall (the settings
    // dialog as tall as the screen lets it be, at the largest fonts),
    // shorter, so that every category stays in view; no shorter than a line
    // and a quarter, below that the list scrolls.
    int RowHeight() const;

signals:
    void CategoryChanged(int category);

protected:
    // Ctrl+PgUp and Ctrl+PgDown left to the window: the settings dialog's
    // keys for the categories, as QTabWidget's for its tabs.
    void keyPressEvent(QKeyEvent* event) override;
    QModelIndex moveCursor(CursorAction action, Qt::KeyboardModifiers modifiers) override;
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    bool IsSeparator(int row) const;
    // The category of row; -1 for the separators.
    int CategoryOf(int row) const;

    QList<int> rows_;     // the row of each category
    int row_height_ = 0;  // RowHeight() as the rows were laid out
    int width_at_least_ = 0;
};

}  // namespace tsuzuku
