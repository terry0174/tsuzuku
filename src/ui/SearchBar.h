#pragma once

#include <QWidget>

#include "core/SearchOptions.h"

class QLineEdit;
class QToolButton;

namespace tsuzuku {

// The search bar of the thumbnail view (docs/milestones/M16.6-thumbnail-search.md,
// 搜尋列; 圖 1): a field and a close button (×) on the toasts' background,
// floating over the thumbnails at their top right. Hidden until Open() (Ctrl+F).
//
// The text is what is searched for (TextChanged()). Enter goes back to the
// items (Accepted()); Esc and × close the bar (CloseRequested()). Up and
// Down go through the texts searched for before (SetHistory(); docs/
// milestones/M29-search-covers-sort.md, 設計重點 2.6). The keys that the
// field edits with are its own, not the window's shortcuts.
//
// Between the field and ×, three toggles, icons lit when on (docs/milestones/
// M29-search-covers-sort.md, 設計重點 2.1, 圖 1): the subfolders too; images
// only; folders and archives only, at most one of the last two
// (OptionsChanged()).
class SearchBar : public QWidget {
    Q_OBJECT

public:
    explicit SearchBar(QWidget* parent = nullptr);

    QLineEdit* GetField() const { return field_; }
    QString GetText() const;
    // The text set from outside, without TextChanged().
    void SetText(const QString& text);

    // What the toggles say; set from outside without OptionsChanged().
    SearchOptions GetOptions() const;
    void SetOptions(const SearchOptions& options);

    // The texts searched for, newest first (SearchHistory): in the field,
    // Up puts the next older one in place of the text, Down the next newer,
    // and past the newest the text typed before going up, as typed
    // (TextChanged()). Typing starts from the newest again.
    void SetHistory(const QStringList& entries);

    // Shown, the keys in the field, its text selected.
    void Open();
    // Hidden, the text cleared without TextChanged().
    void Close();

    // The width wanted: about 20 average characters and the button, wider
    // with a larger font.
    int GetPreferredWidth() const;

signals:
    // The text changed as typed: not while an input method composes it.
    void TextChanged(const QString& text);
    // Enter in the field.
    void Accepted();
    // Esc in the field, or the close button.
    void CloseRequested();
    // A toggle was pressed.
    void OptionsChanged();

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    // The buttons' icons as large as the toolbar's for the font.
    void UpdateIconSize();
    // The prompt in the empty field, as wide as the search goes.
    void UpdatePrompt();
    // A toggle of the bar (OptionsChanged()), its icon and tooltip.
    QToolButton* AddToggle(const char* name, const QString& icon, const QString& tip);
    // Up (steps 1) or Down (-1) through the history.
    void StepHistory(int steps);

    QLineEdit* field_ = nullptr;
    QToolButton* subfolders_ = nullptr;
    QToolButton* images_ = nullptr;
    QToolButton* folders_ = nullptr;
    QToolButton* close_ = nullptr;
    QStringList history_;     // SetHistory()
    int history_index_ = -1;  // the entry in the field; -1, the text typed
    QString typed_;           // the text typed, while going through the history
};

}  // namespace tsuzuku
