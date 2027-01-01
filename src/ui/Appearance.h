#pragma once

#include <QSize>
#include <QString>
#include <Qt>

#include "core/ThemePreference.h"

class QWidget;

namespace tsuzuku {

struct ThemeColors;

// Sets the font size of the whole program (ui.font_size; docs/project_plan.md,
// 外觀): point_size in points, or 0 for the system's size. Through the style
// sheet, with the colours of the theme: Qt does not hand a font set with
// QApplication::setFont() to widgets under a style sheet. Widgets that already
// exist follow the change; layouts that depend on the font (the thumbnail
// grid) adjust themselves. The application's font stays the system's.
void ApplyFontSize(int point_size);

// Applies the theme (ui.theme; docs/milestones/M3.5-appearance.md): the
// Fusion style, the palette of the theme's colours, and the colour scheme
// the platform draws window frames with (the title bar on Windows). With
// System the theme follows the operating system while the program runs.
// Call it before ApplyFontSize(): setting the style resets the fonts the
// platform gives some classes.
void ApplyTheme(ThemePreference preference);

// Fonts for scripts the system's fonts do not cover (M17-03): on Windows,
// Hangul in Malgun Gothic, Windows' Korean font. Qt otherwise takes the
// first font with Hangul it finds, which can be one installed with other
// software that draws names badly at small sizes. Call it before showing
// text; again, it changes nothing.
void ApplyFontFallbacks();

// The font Chinese characters are drawn with in the interface's language
// (docs/milestones/M33-interface-languages.md, 設計重點 4): the system's
// font for it on Windows and macOS, the Noto CJK font on Linux; none for the
// other languages.
QString LanguageFontFamily(const QString& language);

// What ApplyLanguageFont() does: family, the language's font when it is
// installed, draws the Chinese characters the interface's fonts lack (the
// fallback for them); replace_system, the system's font draws them itself,
// in another language's shapes (Simplified Chinese on a Traditional Chinese
// Windows): the interface's font becomes the language's.
struct LanguageFont {
    QString family;
    bool replace_system = false;
};
LanguageFont ChooseLanguageFont(const QString& language, bool installed,
                                const QString& system_family, bool system_draws_chinese);

// Sets the fonts for the interface's language as ChooseLanguageFont() says,
// once: after ApplyTheme() (setting the style gives the classes the
// system's fonts again), before text is shown.
void ApplyLanguageFont(const QString& language);

// The colours in use, for widgets that draw with them directly (the thumbnail
// cells). The dark theme until ApplyTheme() is called.
const ThemeColors& CurrentTheme();

// The colour scheme ApplyTheme() asks the platform for: Unknown, for System,
// means the system's own.
Qt::ColorScheme RequestedColorScheme(ThemePreference preference);

// The size of width × height lines of dialog's font (polished: the theme's),
// within 80% of the screen its parent is on (its own without a parent): as
// many lines at 32 points as at the usual size (R3-U05, M31.5).
QSize SizeInLines(QWidget& dialog, int width, int height);

}  // namespace tsuzuku
