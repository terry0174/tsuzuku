#include "core/QtPlatform.h"

#include <QByteArray>
#include <QString>
#include <QtGlobal>

namespace tsuzuku {

void ChooseQtPlatform()
{
#ifdef Q_OS_LINUX
    // Where Qt draws the frame (GNOME, WSLg; KDE draws its own): GNOME's
    // style, a line around the window and a shadow, with the desktop's light
    // or dark. Qt takes it on GNOME only, elsewhere a plain one without them.
    if (qEnvironmentVariableIsEmpty("QT_WAYLAND_DECORATION")) {
        qputenv("QT_WAYLAND_DECORATION", "adwaita");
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
