#pragma once

#include <QObject>
#include <QPointF>
#include <QPointer>

class QWidget;

namespace tsuzuku {

// The mouse on the last column (row) of pixels of a window, sent on to the
// widget there (docs/milestones/M30-startup-history.md, M30-06). On a
// screen scaled more than 100%, that column is at width - 1 < x < width,
// where Qt 6.12 finds no child (QWidgetPrivate::pointInsideRectAndMask()
// counts a widget to width - 1): the window itself gets the mouse. Its
// window maximized or full screen, the mouse stops there at the screen's
// edge, and the wheel and clicks did nothing. Moves, buttons (a press
// there: its moves and release too, wherever they are), the wheel and the
// context menu after a right button let go there go to the widget at the
// last whole pixel; the widget last moved over is told the mouse left with
// the window. Nowhere else, and not at 100% (no such column).
class EdgePixelForwarder : public QObject {
    Q_OBJECT

public:
    // Watches window, a top-level widget; its child.
    explicit EdgePixelForwarder(QWidget* window);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // pos, in the window, on its last whole pixel; as it was elsewhere.
    QPointF Clamp(const QPointF& pos) const;
    // The widget at pos (clamped) in the window, not the window: none if
    // nothing is there.
    QWidget* TargetAt(const QPointF& clamped) const;

    QWidget* window_;
    QPointer<QWidget> pressed_;       // a press sent on: its moves and release follow it
    QPointer<QWidget> hovered_;       // the last move sent on went there
    QPointer<QWidget> context_menu_;  // a right button let go there: its menu
};

}  // namespace tsuzuku
