#pragma once

#include <QSlider>

namespace tsuzuku {

// The page slider of the preview mode (docs/milestones/M7-preview-mode.md,
// 頁碼、頁面滑桿與跳頁): from the first page on the left to the last on the
// right, whatever the reading direction. Pressed beside the handle, the handle
// jumps there and the drag starts from there, as on a video's seek bar. Its
// value changes when it is let go (no tracking): dragging reports the pages
// passed (sliderMoved()), and the page is loaded on sliderReleased(). It takes
// no focus: the keys stay with the page. The wheel over it turns the pages, a
// page for each step (PagesTurned()), whatever the wheel does over the page.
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
    // The wheel turned over it: pages to go on (positive, a step towards the
    // user, down) or back. Not while it is dragged.
    void PagesTurned(int pages);

protected:
    void mousePressEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    int wheel_delta_ = 0;  // a touchpad's small steps, until they make a step of the wheel
};

}  // namespace tsuzuku
