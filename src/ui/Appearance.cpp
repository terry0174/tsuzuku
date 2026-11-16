#include "ui/Appearance.h"

#include <QApplication>
#include <QFont>

namespace tsuzuku {

void ApplyFontSize(int point_size)
{
    // The system's font, kept from the first call so that 0 can return to it.
    static const QFont system_font = QApplication::font();
    QFont font = system_font;
    if (point_size > 0) {
        font.setPointSize(point_size);
    }
    QApplication::setFont(font);
}

}  // namespace tsuzuku
