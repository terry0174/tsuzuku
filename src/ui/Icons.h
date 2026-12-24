#pragma once

#include <QIcon>
#include <QString>

class QFont;

namespace tsuzuku {

// The side, in logical pixels, of the toolbar's icons for the interface's
// font (M16): VS Code's 16 with the usual fonts; with a larger font, the
// largest step of 8 that fits in a line of it (24, 32...), as the icons are
// drawn on a grid of 16 with 1-pixel lines, blurry at sizes such as 19. Also
// the search bar's close button (M16.6).
int ToolBarIconSide(const QFont& font);

// An icon of the interface, drawn from resources/icons/<name>.svg
// (docs/milestones/M3.5-appearance.md, 圖示) in the text colour of the
// application palette: it follows the theme without being created again, and
// is drawn for the physical pixels of the screen. Disabled icons use the
// disabled text colour. A null icon, and a warning in the log, for a name
// without a file.
QIcon ThemedIcon(const QString& name);
// As ThemedIcon(), drawn in the disabled colour also when enabled (selected,
// as the others): a hidden folder the folder tree lists on the way to the
// location (docs/milestones/M28.5-left-bar.md, 設計重點 4.2).
QIcon FaintThemedIcon(const QString& name);
// As ThemedIcon(), drawn in the selection's text colour also when not
// selected (white in both themes, as the primary buttons' text): on a
// primary button (the welcome screen's Open Folder, docs/milestones/
// M30-startup-history.md, 設計重點 2.5). Disabled, as the others.
QIcon OnAccentThemedIcon(const QString& name);

// The program's icon (resources/icons/tsuzuku.svg, docs/milestones/
// M20-packaging-release.md, 程式的圖示): a white つ on a red tile, in its own
// colours whatever the theme, drawn for each size asked; the windows' icon.
// The Windows executable's .ico is made from the same SVG (tools/make-icons).
QIcon AppIcon();

}  // namespace tsuzuku
