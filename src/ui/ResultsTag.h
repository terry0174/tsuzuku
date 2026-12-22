#pragma once

#include <QWidget>

class QToolButton;

namespace tsuzuku {

// The tag of the search results browsed, at the left of the location field
// (docs/milestones/M29-search-covers-sort.md, M29-02): a magnifier, the text
// searched for and the place among them ("特典 2 / 15"), on the toasts'
// colours, as the search bar is. A click goes back to the results
// (Clicked()); its × stops browsing them (CloseClicked()). A long text is cut
// short at about kMaxTextChars characters; the tooltip says it whole.
class ResultsTag : public QWidget {
    Q_OBJECT

public:
    static constexpr int kMaxTextChars = 12;

    explicit ResultsTag(QWidget* parent = nullptr);

    // What it says: text, and the place index (0, the first) among count.
    void SetResults(const QString& text, int index, int count);
    // The icons as large as the toolbar's (QToolBar::iconSizeChanged()).
    void SetIconSize(const QSize& size);

signals:
    void Clicked();
    void CloseClicked();

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    // The label, cut short for the font.
    void UpdateLabel();

    QToolButton* button_ = nullptr;
    QToolButton* close_ = nullptr;
    QString text_;
    int index_ = 0;
    int count_ = 0;
};

}  // namespace tsuzuku
