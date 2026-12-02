#include "core/QtPlatform.h"

#include <QByteArray>
#include <QString>
#include <QtGlobal>

namespace tsuzuku {

void ChooseQtPlatform()
{
#ifdef Q_OS_LINUX
    // Where Qt draws the frame (GNOME, WSLg; KDE draws its own): GNOME's
    // style, a line around the window and a shadow. The program's copy of
    // Qt's (a plugin next to it), light or dark as the program; with a Qt
    // before 6.12 Qt's (src/CMakeLists.txt), which takes the desktop's, and
    // which Qt chooses on GNOME only, elsewhere a plain one.
    if (qEnvironmentVariableIsEmpty("QT_WAYLAND_DECORATION")) {
        qputenv("QT_WAYLAND_DECORATION", TSUZUKU_WAYLAND_DECORATION);
    }
#endif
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
