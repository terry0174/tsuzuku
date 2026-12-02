#include "core/QtPlatform.h"

#include <QByteArray>
#include <QPalette>
#include <QString>
#include <QtGlobal>

namespace tsuzuku {

void ChooseQtPlatform()
{
#ifdef Q_OS_LINUX
    // Where Qt draws the frame (GNOME, WSLg; KDE draws its own): GNOME's
    // style, a line around the window and a shadow. The program's copy of
    // Qt's (built in on Linux), light or dark as the program; Qt's takes the
    // desktop's, and Qt chooses it on GNOME only, elsewhere a plain one.
    if (qEnvironmentVariableIsEmpty("QT_WAYLAND_DECORATION")) {
        qputenv("QT_WAYLAND_DECORATION", "tsuzuku");
    }
#endif
}

bool IsDarkPalette(const QPalette& palette)
{
    return palette.color(QPalette::WindowText).lightness() >
           palette.color(QPalette::Window).lightness();
}

bool PassActivationToken(const QString& token, const QString& platform_name)
{
    if (token.isEmpty() || !platform_name.startsWith(QLatin1String("wayland"))) {
        return false;
    }
    qputenv("XDG_ACTIVATION_TOKEN", token.toUtf8());
    return true;
}

}  // namespace tsuzuku
