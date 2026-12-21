#pragma once

#include <QLabel>
#include <QString>

namespace tsuzuku {

// A label of one line that shows as much of its text as fits, with "…" in the
// middle for the rest (a file name in the status bar); then the whole text is
// its tooltip. It asks for the room of the whole text, but can be made as
// narrow as "…": a long text does not widen the window.
class ElidedLabel : public QLabel {
    Q_OBJECT

public:
    explicit ElidedLabel(QWidget* parent = nullptr);

    void SetFullText(const QString& text);
    QString GetFullText() const { return full_text_; }
    // The tooltip whatever the room (the path of a name); none, the whole text
    // while it is shortened.
    void SetToolTipText(const QString& text);

    QSize sizeHint() const override;
    // The size it would ask for with text.
    QSize SizeHintFor(const QString& text) const;
    QSize minimumSizeHint() const override;

protected:
    void changeEvent(QEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    // The text for the width there is, and the tooltip when it is shortened.
    void Elide();
    // Around the text: the margins, such as the padding of the style sheet.
    QSize GetMarginsSize() const;

    QString full_text_;
    QString tool_tip_text_;
};

}  // namespace tsuzuku
