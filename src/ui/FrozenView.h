#pragma once

#include <QPixmap>
#include <QTimer>
#include <QWidget>

namespace tsuzuku {

// Its parent as it was drawn, kept over it a short while (M16, 4.2-1):
// between the preview and the reading modes the page is loaded again at the
// other mode's size, and until it is shown the view as it was stays, rather
// than an empty one. As large as its parent and over its other children (a
// QStackedWidget's page turned to as well, which the stack raises); where it
// was in the window, if the parent moves (bars above it gone); the mouse goes
// through it to what is under it.
class FrozenView : public QWidget {
    Q_OBJECT

public:
    // Over parent; not shown until Freeze().
    explicit FrozenView(QWidget* parent);

    // The parent as it is drawn now stays over it, until Thaw() or for at
    // most timeout_ms. Frozen already, what is shown stays, for timeout_ms
    // from now. Nothing when the parent is not shown.
    void Freeze(int timeout_ms);
    // The parent as it is again.
    void Thaw();
    bool IsFrozen() const { return !isHidden(); }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;

private:
    QPixmap still_;
    QPoint still_at_;  // where the parent was in its window
    QTimer timeout_;
};

}  // namespace tsuzuku
