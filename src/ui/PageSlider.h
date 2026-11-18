#pragma once

#include <QSlider>

namespace tsuzuku {

// The page slider of the preview mode (docs/milestones/M7-preview-mode.md,
// 頁碼、頁面滑桿與跳頁): from the first page on the left to the last on the
// right, whatever the reading direction. Pressed beside the handle, the handle
// jumps there and the drag starts from there, as on a video's seek bar. Its
// value changes when it is let go (no tracking): dragging reports the pages
// passed (sliderMoved()), and the page is loaded on sliderReleased(). It takes
// no focus and no wheel: the keys and the wheel stay with the page.
class PageSlider : public QSlider {
    Q_OBJECT

public:
    explicit PageSlider(QWidget* parent = nullptr);

    // Esc while it is dragged: the drag ends without going to the page
    // dragged to (no sliderReleased(), no change of value; the owner puts the
    // value back to the page shown), and the rest of the drag, until the
    // button is let go, is not followed. Nothing when it is not dragged.
    void CancelDrag();

signals:
    void DragCanceled();

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
};

}  // namespace tsuzuku
