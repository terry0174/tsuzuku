#pragma once

#include <QPointer>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

class QScrollBar;

namespace tsuzuku {

// A scroll bar drawn over what it scrolls (docs/milestones/
// M29.5-tree-jump-redo.md, 設計重點 6, M29-16), the same in the three modes
// and the folder tree: it takes no room, the content stays as large. Along
// the right edge (vertical) or the bottom edge (horizontal) of its content,
// in a widget that holds the content: a scroll area holding its viewport,
// not the viewport, which moves its children as it scrolls.
//
// Nothing to scroll, it is not there. Otherwise it is a strip as thick as
// its wide bar, not drawn until the content scrolls (a thin bar, for a
// while) or the mouse comes over it (a wide bar on a faint track, which can
// be dragged; a press on the track goes there at once); it fades out about
// a second after either. The mouse goes through it to the content until it
// moves over the strip (the content's moves are watched: tracked), and
// again once it leaves (code review: a press there jumped the content,
// the bar unseen). Its other buttons and the wheel go on, and its context
// menu is the content's. In the dark theme a light gray bar with a dark
// edge, in the light theme a dark gray one with a white edge: seen over any
// page.
class OverlayScrollBar : public QWidget {
    Q_OBJECT

public:
    static constexpr int kThinWidth = 4;   // the bar while scrolling
    static constexpr int kWideWidth = 10;  // and under the mouse, on its track
    static constexpr int kInset = 2;       // from the content's edges
    static constexpr int kMinKnob = 24;    // the bar's least length
    static constexpr int kFadeDelayMs = 1000;
    static constexpr int kFadeMs = 200;

    OverlayScrollBar(Qt::Orientation orientation, QWidget* content, QWidget* parent);

    // As a scroll bar's: positions from 0 to maximum, page of them in view.
    // Nothing to scroll (maximum 0): not there.
    void SetRange(double maximum, double page);
    // The content scrolled to value: drawn, thin, for a while when it moved.
    void SetValue(double value);
    double GetValue() const { return value_; }
    double GetMaximum() const { return maximum_; }
    double GetPage() const;
    // Follows bar, a scroll area's own kept hidden: its range, page step and
    // value; dragged or pressed, sets its value.
    void Follow(QScrollBar* bar);
    // Not there whatever it scrolls (the folder tree's loading look,
    // M28.5-15), until let go.
    void SetSuppressed(bool suppressed);

    bool IsWide() const { return hovered_ || dragging_; }
    // How much of it is drawn: 0 to 1.
    double GetOpacity() const { return opacity_; }
    // In this widget: the track the bar goes along, and the bar on it.
    QRect GetTrackRect() const;
    QRectF GetKnobRect() const;

signals:
    // Dragged, or pressed on its track: where the content is to scroll to.
    void ValueRequested(double value);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;
    void enterEvent(QEnterEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    // Along the content's edge, over it.
    void Place();
    void UpdateShown();
    // Drawn at once; fading out kFadeDelayMs after, unless under the mouse
    // or dragged.
    void ShowForAWhile();
    // The mouse over the strip: its, the bar wide. Let go: through it again.
    void TakeTheMouse();
    void LetTheMouseThrough();
    void SetOpacity(double opacity);
    // Where pos is along the track.
    double Along(const QPointF& pos) const;
    // The value of the bar starting at start along the track.
    double ValueAt(double start) const;
    void Request(double value);

    Qt::Orientation orientation_;
    QPointer<QWidget> content_;
    QPointer<QScrollBar> followed_;
    double maximum_ = 0;
    double page_ = 0;
    double value_ = 0;
    bool suppressed_ = false;
    bool hovered_ = false;
    bool dragging_ = false;
    double grab_ = 0;  // where along the bar it was pressed
    double opacity_ = 0;
    QTimer fade_delay_;
    QVariantAnimation fade_;
};

}  // namespace tsuzuku
