#pragma once

#include <QObject>
#include <QPalette>
#include <QString>

namespace tsuzuku {

// The Qt platform the program starts with; call before the QApplication is
// made. X11 or Wayland as Qt chooses: Wayland first where there is one (a
// Wayland desktop, WSLg), else X11; the drags work on both (docs/milestones/
// M19-linux-cross-platform.md, 決定 16, 17). On Linux the window's frame Qt
// draws on Wayland is GNOME's style, the program's own copy of Qt's, dark or
// light as the program (third_party/qtwayland-adwaita, M22; Qt's own with a
// Qt before 6.12), unless the user set QT_WAYLAND_DECORATION (M19-01).
// Elsewhere nothing.
void ChooseQtPlatform();

// Whether palette, the program's, is dark: its window text lighter than its
// window, as Qt decides the dark title bar on Windows. The frame of
// third_party/qtwayland-adwaita takes it (M22, M21-R3): inline, as that is a
// plugin apart from the program.
inline bool IsDarkPalette(const QPalette& palette)
{
    return palette.color(QPalette::WindowText).lightness() >
           palette.color(QPalette::Window).lightness();
}

// Before the window comes to the front at another start's request (only one
// program): on Wayland (platform_name, QGuiApplication::platformName()) the
// token that start was given (SingleInstance::OpenRequested()), which the
// desktop asks for before it lets a program in the background come to the
// front. Qt takes it from XDG_ACTIVATION_TOKEN as it brings the window to
// the front, and drops it once used (M19, P2). Elsewhere, or without one,
// nothing. Whether it was passed: then unset it once the window was brought
// to the front, so that programs started later do not inherit it.
bool PassActivationToken(const QString& token, const QString& platform_name);

// Whether the program shows its windows through WSLg (the Linux programs
// with windows of WSL 2 on Windows): its folder mnt/wslg under root. Never
// elsewhere than on Linux.
bool IsWslg(const QString& root = QStringLiteral("/"));

// On WSLg, Windows goes on showing a popup that closed (a list's, a
// completion's) for as long as its window of the platform exists: WSLg
// removes a window with its surface only, and Qt keeps it for the next time
// (M22-03). While one of these exists, a popup's window of the platform is
// destroyed once the popup is hidden; Qt makes a new one to show it again.
// The application must exist.
class HiddenPopupDestroyer : public QObject {
public:
    HiddenPopupDestroyer();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
};

}  // namespace tsuzuku
