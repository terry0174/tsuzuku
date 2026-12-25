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
// moves over the strip (the moves over the content and what is in it are
// watched, for the whole application: a scroll area's page covers its
// viewport, code review of M30), and
// again once it leaves (code review: a press there jumped the content,
// the bar unseen), or the content gets a move away from it, or its window
// is no longer the active one (docs/milestones/M30-startup-history.md,
// M30-06). Its other buttons, the wheel and its context menu are sent on
// to the content. In the dark theme a light gray bar with a dark edge, in
// the light theme a dark gray one with a white edge: seen over any page.
class OverlayScrollBar : public QWidget {
    Q_OBJECT

public:
    static constexpr int kThinWidth = 4;   // the bar while scrolling
    static constexpr int kWideWidth = 10;  // and under the mouse, on its track
    static constexpr int kInset = 2;       // from the content's edges
    // The room it takes at the content's edge at its widest: what content
    // keeps free beside its controls for the bar never to be over them (the
    // settings' pages, docs/milestones/M30-startup-history.md, M30-13).
    static constexpr int kRoom = kWideWidth + 2 * kInset;
    static constexpr int kMinKnob = 24;  // the bar's least length
    static constexpr int kFadeDelayMs = 1000;
    static constexpr int kFadeMs = 200;

    OverlayScrollBar(Qt::Orientation orientation, QWidget* content, QWidget* parent);
    ~OverlayScrollBar() override;

    // A bar in window dragged or under the mouse: the auto-hidden control
    // bars neither called out nor hidden meanwhile (M30-06).
    static bool IsAnyInUse(const QWidget* window);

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
    // The value set between them drawn, but only its change from before
    // shown (the bar for a while): the folder tree's scrollTo() goes to the
    // start of its column and back (M30-06).
    void BeginQuietChange();
    void EndQuietChange();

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
    bool event(QEvent* event) override;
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
    friend class OverlayMouseWatch;

    // The mouse moved over receiver (event in its place), anywhere in the
    // application: over the strip, the bar takes the mouse; elsewhere, a
    // bar under the mouse not dragged lets go.
    void OnMouseMove(QWidget* receiver, const QMouseEvent* event);
    // Along the content's edge, over it.
    void Place();
    void UpdateShown();
    // Drawn at once; fading out kFadeDelayMs after, unless under the mouse
    // or dragged.
    void ShowForAWhile();
    // The mouse over the strip: its, the bar wide. Let go: through it again.
    void TakeTheMouse();
    void LetTheMouseThrough();
    // Neither dragged nor under the mouse any more: through it again.
    void LetGo();
    // pos, in the content, over the strip.
    bool IsOverStrip(const QPointF& pos) const;
    // The event, not the bar's, sent on to the content at the same place.
    void Forward(QMouseEvent* event);
    void SetOpacity(double opacity);
    // Where pos is along the track.
    double Along(const QPointF& pos) const;
    // Where it is along the screen: a drag follows the mouse only, whatever
    // the bar does meanwhile (an auto-hidden control bar floats out and the
    // content moves, M30-06).
    double ScreenAlong(const QMouseEvent* event) const;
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
    bool entered_ = false;  // the mouse came onto it, as Qt told it
    bool dragging_ = false;
    double grab_ = 0;             // where along the bar it was pressed
    double drag_start_ = 0;       // where along the track the bar started then
    double drag_screen_ = 0;      // and the mouse along the screen
    Qt::MouseButtons forwarded_;  // pressed over it, sent on to the content
    int quiet_ = 0;
    double quiet_from_ = 0;  // the value when the quiet change began
    double opacity_ = 0;
    QTimer fade_delay_;
    QVariantAnimation fade_;
};

}  // namespace tsuzuku
