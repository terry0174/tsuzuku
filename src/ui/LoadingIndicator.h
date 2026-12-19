#pragma once

#include <QPointer>
#include <QTimer>
#include <QWidget>

namespace tsuzuku {

// The loading indicator (docs/milestones/M16.5-loading-and-reading-animation.md,
// 載入提示; M12-animation.md, 圖 5): an arc turning on the background of the
// toasts, at the bottom left of the content, as the toasts are at its bottom
// right. One for the window: shown once something waited for has taken
// kDelayMs, until nothing is waited for. Clicks go through it.
class LoadingIndicator : public QWidget {
    Q_OBJECT

public:
    // What is waited for: what the user waits to see. Each says when its
    // wait starts and ends; work in the background (thumbnails, preloading)
    // is none of them.
    enum class Wait {
        Navigation,     // a folder or archive listed, or the next one found
        Page,           // the pages to show loaded (also after a mode switch)
        Animation,      // the frames of an animation shown
        FileOperation,  // copying, moving, deleting, undoing
    };

    // How long a wait goes on before the indicator shows: a quick one does
    // not flash it. As AnimationPlayer::kIndicatorDelayMs.
    static constexpr int kDelayMs = 200;
    // Its size, square, and its distance from the content's edges (as the
    // toasts'), in logical pixels: the toasts keep that corner (ToastStack).
    static constexpr int kSize = 40;
    static constexpr int kMargin = 12;

    // Over content's bottom left, a child of its parent (as ToastStack).
    explicit LoadingIndicator(QWidget* content);

    // wait starts (waiting) or ends. Shown once a wait has gone on kDelayMs
    // since nothing was waited for; an animation's at once, as it says it
    // waits only after it has waited that long (AnimationPlayer). Hidden
    // once nothing is waited for, on the next pass of the event loop: a wait
    // that hands over to another then (a folder listed, then its page) is
    // one wait.
    void SetWaiting(Wait wait, bool waiting);
    bool IsWaiting() const { return waits_ != 0; }
    bool IsWaiting(Wait wait) const { return (waits_ & Bit(wait)) != 0; }
    bool IsShown() const { return shown_; }
    // How much of the content's left is covered (the left bar's panel
    // floating over it, docs/milestones/M28.5-left-bar.md): it shows beside
    // that.
    void SetLeftInset(int inset);
    // When it goes off, the indicator shows (tests).
    const QTimer& GetDelayTimer() const { return delay_; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    static unsigned Bit(Wait wait) { return 1U << static_cast<unsigned>(wait); }
    void SetShown(bool shown);
    // At the bottom left of the content.
    void Place();

    QPointer<QWidget> content_;
    QTimer delay_;  // from the first wait to the indicator
    QTimer idle_;   // nothing waited for: over, unless a wait starts first
    QTimer turn_;   // turns the arc while shown
    int angle_ = 0;
    unsigned waits_ = 0;  // a bit for each Wait going on
    int left_inset_ = 0;
    bool shown_ = false;
};

}  // namespace tsuzuku
