#include "core/QtPlatform.h"

#include <QByteArray>
#include <QtGlobal>

namespace tsuzuku {

void ChooseQtPlatform()
{
#ifdef Q_OS_LINUX
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) {
        qputenv("QT_QPA_PLATFORM", "xcb;wayland");
    }
#endif
}

}  // namespace tsuzuku
