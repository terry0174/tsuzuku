#pragma once

#include <QWidget>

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

    QLineEdit* field_ = nullptr;
    QToolButton* previous_ = nullptr;
    QToolButton* next_ = nullptr;
    QToolButton* close_ = nullptr;
    bool no_match_ = false;
};

}  // namespace tsuzuku
