#include "ui/ShowAnimation.h"

#include <QGuiApplication>
#include <QTimer>
#include <QWidget>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <dwmapi.h>
#endif

namespace tsuzuku {

namespace {

#ifdef Q_OS_WIN
// The transitions given back to the system this long after the window is
// shown: it may be maximized after showing, as the system tells its size.
constexpr int kTransitionsBackMs = 1000;

void SetTransitionsDisabled(HWND window, bool disabled)
{
    const BOOL value = disabled ? TRUE : FALSE;
    DwmSetWindowAttribute(window, DWMWA_TRANSITIONS_FORCEDISABLED, &value, sizeof(value));
}
#endif

}  // namespace

void ShowWithoutAnimation(QWidget* window)
{
#ifdef Q_OS_WIN
    // Not with another platform (offscreen in the tests): its winId() is no
    // system window.
    if (!window->testAttribute(Qt::WA_DontShowOnScreen) &&
        QGuiApplication::platformName() == QLatin1String("windows")) {
        // The system's window, made before it is shown, without transitions
        // while it appears. Asked for again later: it may have been made anew
        // meanwhile (code review).
        SetTransitionsDisabled(reinterpret_cast<HWND>(window->winId()), true);
        window->show();
        QTimer::singleShot(kTransitionsBackMs, window, [window] {
            SetTransitionsDisabled(reinterpret_cast<HWND>(window->winId()), false);
        });
        return;
    }
#endif
    window->show();
}

}  // namespace tsuzuku
