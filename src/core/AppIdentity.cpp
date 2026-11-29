#include "core/AppIdentity.h"

#include <QCoreApplication>
#include <QGuiApplication>
#include <QString>

namespace tsuzuku {

void SetAppIdentity()
{
    QCoreApplication::setApplicationName(QStringLiteral("Tsuzuku"));
    QCoreApplication::setApplicationVersion(QStringLiteral(TSUZUKU_VERSION));
    QGuiApplication::setDesktopFileName(QString::fromLatin1(kAppId));
}

}  // namespace tsuzuku
