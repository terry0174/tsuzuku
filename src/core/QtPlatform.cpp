#include "core/QtPlatform.h"

#include <QByteArray>
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
#include <QFileInfo>
#include <QString>
#include <QWindow>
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

bool IsWslg(const QString& root)
{
#ifdef Q_OS_LINUX
    return QFileInfo(QDir(root).filePath(QStringLiteral("mnt/wslg"))).isDir();
#else
    Q_UNUSED(root);
    return false;
#endif
}

HiddenPopupDestroyer::HiddenPopupDestroyer()
{
    // Every window's events; removed with this object.
    QCoreApplication::instance()->installEventFilter(this);
}

bool HiddenPopupDestroyer::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::Hide && watched->isWindowType()) {
        auto* window = static_cast<QWindow*>(watched);
        if (window->type() == Qt::Popup) {
            // Once the hiding is done, and only if it was not shown again
            // meanwhile. A widget's window makes its widget let go of it.
            QMetaObject::invokeMethod(
                window,
                [window] {
                    if (!window->isVisible() && window->handle() != nullptr) {
                        window->destroy();
                    }
                },
                Qt::QueuedConnection);
        }
    }
    return QObject::eventFilter(watched, event);
}

}  // namespace tsuzuku
