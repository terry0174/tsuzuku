#include "ui/Appearance.h"

#include <QApplication>
#include <QFont>

namespace tsuzuku {

void ApplyFontSize(int point_size)
{
    // The system's font, kept from the first call so that 0 can return to it.
    static const QFont system_font = QApplication::font();
    static bool changed = false;
    if (point_size <= 0) {
        // Setting the font also replaces the fonts the platform gives some
        // classes (menus, message boxes): leave them alone unless a size was
        // set before.
        if (changed) {
            QApplication::setFont(system_font);
            changed = false;
        }
        return;
    }
    QFont font = system_font;
    font.setPointSize(point_size);
    QApplication::setFont(font);
    changed = true;
}

}  // namespace tsuzuku
