#pragma once

#include <QWidget>

#include "core/SearchOptions.h"

class QBoxLayout;
class QCheckBox;
class QComboBox;
class QLabel;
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
// Between the field and ×, the conditions button (⋯; docs/milestones/
// M29-search-covers-sort.md, M29-01) shows or hides a row of conditions
// under them (ConditionsShownChanged()): the kind (all, images, folders and
// archives), the subfolders too, and the folders without images left out,
// which the images only cannot have (OptionsChanged()). The row wraps where
// the bar is too narrow for it (FitWidth()). Hidden, the button is lit while
// a condition is not as it starts. The conditions are the mouse's: the keys
// stay in the field.
class SearchBar : public QWidget {
    Q_OBJECT

public:
    explicit SearchBar(QWidget* parent = nullptr);

    QLineEdit* GetField() const { return field_; }
    QString GetText() const;
    // The text set from outside, without TextChanged().
    void SetText(const QString& text);

    // What the conditions say; set from outside without OptionsChanged().
    SearchOptions GetOptions() const;
    void SetOptions(const SearchOptions& options);

    // The row of conditions shown; set from outside without
    // ConditionsShownChanged().
    bool IsConditionsShown() const { return conditions_shown_; }
    void SetConditionsShown(bool shown);

    // The texts searched for, newest first (SearchHistory): in the field,
    // Up puts the next older one in place of the text, Down the next newer,
    // and past the newest the text typed before going up, as typed
    // (TextChanged()). Typing starts from the newest again.
    void SetHistory(const QStringList& entries);

    // Shown, the keys in the field, its text selected.
    void Open();
    // Hidden, the text cleared without TextChanged().
    void Close();

    // The width wanted: about 20 average characters and the buttons, wider
    // with a larger font; with the conditions shown, at least as wide as
    // they are on one line.
    int GetPreferredWidth() const;
    // The conditions on one line at width, or one under another where they
    // do not fit: sizeHint() says the height for it.
    void FitWidth(int width);

signals:
    // The text changed as typed: not while an input method composes it.
    void TextChanged(const QString& text);
    // Enter in the field.
    void Accepted();
    // Esc in the field, or the close button.
    void CloseRequested();
    // A condition was changed.
    void OptionsChanged();
    // The conditions button showed or hid them.
    void ConditionsShownChanged(bool shown);
    // The field lost the keys to another widget of the window: not to a
    // popup (the kind's list, a menu), nor to another window (M29-06).
    void FocusLeft();
    // Up or Down went through the history: the text shown was set, not typed.
    void HistoryStepped();

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    // The buttons' icons as large as the toolbar's for the font.
    void UpdateIconSize();
    // The prompt in the empty field, as wide as the search goes.
    void UpdatePrompt();
    // The conditions button lit, and its tooltip saying why, while the
    // conditions hidden are not as they start; the folders without images
    // left out or not as the kind allows.
    void UpdateConditions();
    // The width of the conditions on one line.
    int GetConditionsLineWidth() const;
    // Up (steps 1) or Down (-1) through the history.
    void StepHistory(int steps);

    QLineEdit* field_ = nullptr;
    QToolButton* conditions_button_ = nullptr;
    QToolButton* close_ = nullptr;
    QWidget* conditions_ = nullptr;
    QBoxLayout* conditions_layout_ = nullptr;
    QLabel* kind_label_ = nullptr;
    QComboBox* kind_ = nullptr;
    QCheckBox* subfolders_ = nullptr;
    QCheckBox* exclude_ = nullptr;
    bool conditions_shown_ = false;
    QStringList history_;     // SetHistory()
    int history_index_ = -1;  // the entry in the field; -1, the text typed
    QString typed_;           // the text typed, while going through the history
};

}  // namespace tsuzuku
