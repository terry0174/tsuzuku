#pragma once

#include <QTimer>
#include <QWidget>

namespace tsuzuku {

// The loading indicator of an animation waiting for its frames (docs/
// milestones/M12-animation.md, 緩衝, 圖 5): an arc turning on the background
// of the toasts, at the bottom left of its parent (the view of the page), as
// the toasts are at the bottom right. Clicks go through it.
class BufferingIndicator : public QWidget {
    Q_OBJECT

public:
    explicit BufferingIndicator(QWidget* parent);

    // Shows it (turning) or hides it.
    void SetShown(bool shown);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    // At the bottom left of the parent.
    void Place();

    QTimer timer_;  // turns the arc while shown
    int angle_ = 0;
};

}  // namespace tsuzuku
