#pragma once

#include <QPointer>
#include <QSlider>
#include <QString>

#include <functional>
#include <optional>
#include <utility>

namespace tsuzuku {

// The page slider of the preview mode (docs/milestones/M7-preview-mode.md,
// 頁碼、頁面滑桿與跳頁): from the first page on the left to the last on the
// right, whatever the reading direction. Pressed beside the handle, the handle
// jumps there and the drag starts from there, as on a video's seek bar. Its
// value changes when it is let go (no tracking): dragging reports the pages
// passed (sliderMoved()), and the page is loaded on sliderReleased(). It takes
// no focus, the keys stay with the page, but while the keyboard operates it
// (StartKeyboard()). The wheel over it turns the pages, a page for each step
// (PagesTurned()), whatever the wheel does over the page; a touchpad's swipe
// turns none (docs/milestones/M29.5-tree-jump-redo.md, M29.5-05).
class PageSlider : public QSlider {
    Q_OBJECT

public:
    explicit PageSlider(QWidget* parent = nullptr);

    // Esc while it is dragged: the drag ends without going to the page
    // dragged to (no sliderReleased(), no change of value; the owner puts the
    // value back to the page shown), and the rest of the drag, until the
    // button is let go, is not followed. Nothing when it is not dragged.
    void CancelDrag();

    // The keyboard operates it (跳頁, docs/milestones/M9.5-keyboard.md): the
    // keys move the handle, as a drag does, until Enter goes there
    // (KeyboardAccepted()) or Esc puts it back (KeyboardCanceled()); the value
    // does not change meanwhile, and KeyboardMoved() reports each move. → ←
    // a page, PageDown PageUp ten, End Home the last and the first; digits
    // make a page number, the last page past the pages (Backspace takes the
    // last back, and the handle back where it was without any; another key
    // starts a new one). Digits typed with Shift count too (AZERTY). It has
    // the focus meanwhile,
    // and takes these keys before the shortcuts (1, 2 and 3 switch the
    // modes); other keys do nothing, the window's shortcuts work (F11).
    // Losing the focus (a click elsewhere, another window) cancels, and so
    // do a press of the mouse on it, whose drag goes on as any other, and
    // being hidden. A press of the mouse on it drags the handle as the keys
    // move it, and let go, the keys operate it still, from there (docs/
    // milestones/M29.5-tree-jump-redo.md, M29.5-01): no sliderReleased();
    // KeyboardMoved() as it is let go. The focus goes back where it was,
    // also when Qt gives it back to the slider later (the menu bar left
    // after Alt). False, without starting, while it is dragged, disabled or
    // hidden.
    bool StartKeyboard();
    bool IsKeyboardActive() const { return keyboard_; }
    // Where a page number typed (from 1) takes the handle: that position
    // unless set; the double page's spread holding the page (M13).
    void SetPositionOfPage(std::function<int(int)> position_of_page)
    {
        position_of_page_ = std::move(position_of_page);
    }
    // As Enter at position (KeyboardAccepted()): a thumbnail clicked meanwhile
    // (docs/milestones/M29.5-tree-jump-redo.md, 設計重點 1). Nothing when not
    // active.
    void AcceptKeyboard(int position);
    // As Esc; nothing when not active.
    void CancelKeyboard();
    // The handle to position as the keys move it (KeyboardMoved()): the
    // thumbnails dragged (M29.5-01). Nothing when not active.
    void MoveKeyboard(int position);
    // The wheel while the keys operate it (M29.5-01), over the slider or
    // anywhere in its window (the window passes it on): the page under it
    // does not move meanwhile. A step of the wheel moves the handle a
    // position, down (towards the user) on; tilted across, a position a
    // step, right on. A touchpad, told by its small steps (M23, M26-02):
    // down and up nothing; across a position for each
    // kTouchpadDeltasPerPosition of it, right on. With Ctrl (a pinch)
    // nothing. Nothing when not active or while it is dragged.
    void TakeWheel(const QWheelEvent& event);
    // What is left of the swipes going on (their inertia) moves nothing
    // more, until a pause starts another: a press of the mouse or a key
    // meanwhile (M29.5-01).
    void StopSwipe();
    static constexpr int kTouchpadDeltasPerPosition = 1000;
    // Either: the pages it is at are gone (another folder, listed again).
    void Cancel();

signals:
    void DragCanceled();
    void KeyboardMoved(int position);
    void KeyboardAccepted(int position);
    void KeyboardCanceled();
    // The wheel turned over it: pages to go on (positive, a step towards the
    // user, down) or back. Not while it is dragged or the keys operate it.
    void PagesTurned(int pages);

protected:
    bool event(QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;

private:
    // The events of the wheel or a touchpad along one way (down and up, or
    // across), a swipe while they come less than a pause apart (M23). Of
    // whole steps alone it is the wheel's; any smaller step makes it a
    // touchpad's: Windows tells no more (M26-02).
    struct Swipe {
        std::optional<quint64> time;  // of its last event
        bool whole = true;
        bool stopped = false;  // StopSwipe()
        int delta = 0;         // across, not moved by yet
        // An event of amount at timestamp: a new swipe after a pause.
        void Add(quint64 timestamp, int amount);
    };

    // The handle to position, within the pages; KeyboardMoved().
    void MoveTo(int position);
    // Out of the keyboard's operation, the focus back where it was.
    void EndKeyboard();
    // Dragged while the keys operate it: the drag ended quietly, the rest of
    // it not followed, nothing gone to as it is let go (M29.5-01). Its
    // position back to the value.
    void EndDragQuietly();
    // The focus to the widget that had it before the keys operated the
    // slider; nowhere when it is gone.
    void GiveFocusBack();

    bool keyboard_ = false;
    bool keyboard_drag_ = false;  // dragged by the mouse while the keys operate it
    Swipe down_;                  // the wheel down and up
    Swipe across_;                // and across, while the keys operate it
    QString typed_;               // the digits of the page number typed
    std::function<int(int)> position_of_page_;
    int position_before_typing_ = 0;  // where the handle was before them
    QPointer<QWidget> focus_before_;  // kept after: Qt may give the focus back later
};

}  // namespace tsuzuku
