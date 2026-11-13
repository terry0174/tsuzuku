#include "ui/Screenshot.h"

#include <QDir>
#include <QFileInfo>
#include <QPixmap>
#include <QWidget>

namespace tsuzuku {

bool SaveScreenshot(QWidget& widget, const QString& path, QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    const QPixmap pixmap = widget.grab();
    if (pixmap.isNull()) {
        return fail(QStringLiteral("the window could not be drawn"));
    }
    const QString folder = QFileInfo(path).absolutePath();
    if (!QDir().mkpath(folder)) {
        return fail(
            QStringLiteral("cannot create the folder %1").arg(QDir::toNativeSeparators(folder)));
    }
    if (!pixmap.save(path, "PNG")) {
        return fail(QStringLiteral("cannot write %1").arg(QDir::toNativeSeparators(path)));
    }
    return true;
}

}  // namespace tsuzuku
