#pragma once

#include <QWidget>

class QLabel;
class QLineEdit;
class QToolButton;

namespace tsuzuku {

// The find bar of the folder tree (docs/milestones/M29.5-tree-jump-redo.md,
// 設計重點 2, 圖 2): under the left bar panel's title, a field, the previous
// (↑) and next (↓) buttons and the close button (×). Hidden until Open().
//
// The text is what is looked for (TextChanged(): not while an input method
// composes it). Enter, F3 and Down go to the next folder that matches
// (NextRequested()); Shift+Enter, Shift+F3 and Up to the one before
// (PreviousRequested()); Esc and × close the bar (CloseRequested()). The
// keys that the field edits with are its own, not the window's shortcuts.
// No folder matching (SetNoMatch()), the field is framed in the error
// colour; the arrows are disabled then, and without a text.
class TreeFindBar : public QWidget {
    Q_OBJECT

public:
    explicit TreeFindBar(QWidget* parent = nullptr);

    QLineEdit* GetField() const { return field_; }
    QString GetText() const;
    // Shown, the keys in the field, its text selected.
    void Open();
    // Hidden, the text cleared without TextChanged(), no longer framed.
    void Close();
    void SetNoMatch(bool no_match);
    bool IsNoMatch() const { return no_match_; }
    bool IsOpen() const { return !isHidden(); }
    // How many of the folders listed match, and which of them is selected
    // (from 1; 0 for none of them), in the field at its right (docs/
    // milestones/M29.5-tree-jump-redo.md, M29.5-03): "2/8", "-/8", or "0/0"
    // for none. Not while the field is empty; until Close().
    void SetCount(int current, int total);
    // What it shows: empty when it is not shown.
    QString GetCountText() const;
    // The buttons' icons as large as the panel's title bar's.
    void SetIconSide(int side);

signals:
    void TextChanged(const QString& text);
    void NextRequested();
    void PreviousRequested();
    void CloseRequested();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void UpdateButtons();
    // The count shown in the field, at its right, while it has a text; the
    // field's text kept clear of it.
    void PlaceCount();

    QLineEdit* field_ = nullptr;
    QToolButton* previous_ = nullptr;
    QToolButton* next_ = nullptr;
    QToolButton* close_ = nullptr;
    QLabel* count_ = nullptr;
    bool counted_ = false;  // SetCount() since it opened
    bool no_match_ = false;
};

}  // namespace tsuzuku
