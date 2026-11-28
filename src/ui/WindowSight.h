#pragma once

#include <QObject>
#include <QPointer>

class QEvent;
class QWidget;
class QWindow;

namespace tsuzuku {

// Whether the window a widget is in is out of sight, to pause what is only
// there to be seen (the animations): minimized, or not shown by the system
// (QWindow::isExposed()). Wayland does not tell a program its window was
// minimized, but the desktop stops showing it; macOS does not show a window
// wholly covered (docs/milestones/M19-linux-cross-platform.md, 平台差異的
// 調查 P3). A window drawn in memory (WA_DontShowOnScreen: --screenshot) is
// never shown by the system, yet not out of sight. It follows the window
// the widget is in as the widget is shown; Changed() as that may change.
class WindowSight : public QObject {
    Q_OBJECT

public:
    // Watches widget (its parent: gone with it).
    explicit WindowSight(QWidget* widget);

    bool IsOutOfSight() const;

signals:
    // The window was minimized or restored, shown or not by the system.
    void Changed();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // The window widget_ is in now, and the system's window of it, watched.
    void Follow();

    QWidget* widget_;
    QPointer<QWidget> window_;  // its state changes: minimized
    QPointer<QWindow> handle_;  // shown by the system or not (QEvent::Expose)
};

}  // namespace tsuzuku
