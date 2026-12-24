#pragma once

#include <QStringList>
#include <QTimer>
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
// composes it). Enter and F3 go to the next folder that matches
// (NextRequested()); Shift+Enter and Shift+F3 to the one before
// (PreviousRequested()); Up and Down go through the texts found before
// (SetHistory(), M29.5-07); Esc and × close the bar (CloseRequested()). The
// keys that the field edits with are its own, not the window's shortcuts.
// No folder matching (SetNoMatch()), the field is framed in the error
// colour; the arrows are disabled then, and without a text.
//
// A text is used (TextUsed(), to be kept in the history) as the thumbnails'
// search keeps one (docs/milestones/M29-search-covers-sort.md, M29-06):
// with Enter, F3 or the arrows; as typing pauses for kKeepTextMs, the text
// typed on from it then taking its place; as the field is left.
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
    // The texts found before, newest first (its SearchHistory): Up shows the
    // one before the text shown, Down the one after, past the newest the
    // text typed; an entry as the text shown is passed by (M29-19).
    void SetHistory(const QStringList& entries);
    static constexpr int kKeepTextMs = 1000;  // typing paused this long: used
    // The buttons' icons as large as the panel's title bar's.
    void SetIconSide(int side);

signals:
    void TextChanged(const QString& text);
    void NextRequested();
    void PreviousRequested();
    void CloseRequested();
    // text was used (see the class): to be kept, first in the history, in
    // place of replacing (the text kept on the way, typed on from; empty
    // when none).
    void TextUsed(const QString& text, const QString& replacing);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void UpdateButtons();
    // The count shown in the field, at its right, while it has a text; the
    // field's text kept clear of it.
    void PlaceCount();
    // Up (steps 1) or Down (-1) through the history.
    void StepHistory(int steps);
    // The text used (TextUsed()): always (Enter, F3, an arrow), or when it is
    // not the one used last.
    void UseText(bool always);
    // What was used forgotten: the bar opened or closed.
    void ForgetUsedText();

    QLineEdit* field_ = nullptr;
    QToolButton* previous_ = nullptr;
    QToolButton* next_ = nullptr;
    QToolButton* close_ = nullptr;
    QLabel* count_ = nullptr;
    bool counted_ = false;    // SetCount() since it opened
    QStringList history_;     // SetHistory()
    int history_index_ = -1;  // the entry in the field; -1, the text typed
    QString typed_;           // the text typed, while going through the history
    QTimer keep_timer_;       // kKeepTextMs after typing
    QString used_;            // the text used last since the bar opened
    bool used_new_ = false;   // and it was new to the history then (may be replaced)
    bool no_match_ = false;
};

}  // namespace tsuzuku
