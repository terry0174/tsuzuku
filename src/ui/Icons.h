#pragma once

#include <QIcon>
#include <QString>

namespace tsuzuku {

// An icon of the interface, drawn from resources/icons/<name>.svg
// (docs/milestones/M3.5-appearance.md, 圖示) in the text colour of the
// application palette: it follows the theme without being created again, and
// is drawn for the physical pixels of the screen. Disabled icons use the
// disabled text colour. A null icon, and a warning in the log, for a name
// without a file.
QIcon ThemedIcon(const QString& name);

}  // namespace tsuzuku
