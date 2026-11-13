#pragma once

#include <QString>

class QWidget;

namespace tsuzuku {

// Saves the widget as it is drawn now as a PNG file, creating the folder if
// needed. Used by the hidden --screenshot option, which lets AI tools check
// the layout.
bool SaveScreenshot(QWidget& widget, const QString& path, QString* error = nullptr);

}  // namespace tsuzuku
