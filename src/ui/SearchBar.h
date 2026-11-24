#pragma once

#include <QWidget>

class QLineEdit;
class QToolButton;

namespace tsuzuku {

// The search bar of the thumbnail view (docs/milestones/M16.6-thumbnail-search.md,
// 搜尋列; 圖 1): a field and a close button (×) on the toasts' background,
// floating over the thumbnails at their top right. Hidden until Open() (Ctrl+F).
//
// The text is what is searched for (TextChanged()). Enter and Down go back to
// the items (Accepted()); Esc and × close the bar (CloseRequested()). The keys
// that the field edits with are its own, not the window's shortcuts.
class SearchBar : public QWidget {
    Q_OBJECT

public:
    explicit SearchBar(QWidget* parent = nullptr);

    QLineEdit* GetField() const { return field_; }
    QString GetText() const;
    // The text set from outside, without TextChanged().
    void SetText(const QString& text);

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
    // Enter or Down in the field.
    void Accepted();
    // Esc in the field, or the close button.
    void CloseRequested();

protected:
    void changeEvent(QEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    // The close button's icon as large as the toolbar's for the font.
    void UpdateIconSize();

    QLineEdit* field_ = nullptr;
    QToolButton* close_ = nullptr;
};

}  // namespace tsuzuku
