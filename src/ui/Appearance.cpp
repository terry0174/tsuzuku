#include "ui/Appearance.h"

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QPointer>
#include <QStyle>
#include <QStyleHints>

#include <algorithm>

#include "ui/InterfaceStyle.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

struct ThemeState {
    ThemePreference preference = ThemePreference::Dark;
    const ThemeColors* colors = &DarkTheme();
    // The colours set on the application; none before ApplyTheme().
    const ThemeColors* applied = nullptr;
    // The Fusion style set by ApplyTheme() (InterfaceStyle, M16); null until
    // then, or after something else replaced (and so deleted) it.
    QPointer<QStyle> fusion;
    // ui.font_size, in the style sheet; 0: the system's.
    int font_size = 0;
};

ThemeState& State()
{
    static ThemeState state;
    return state;
}

// The font size of every widget, for the style sheet: Qt does not hand a
// font set with QApplication::setFont() to the widgets under a style sheet
// (its documentation: not to be used with style sheets), so only the windows
// would take a new size (M6-01). The title of "About" stays half as large
// again. None for 0: the platform's fonts.
QString FontRules(int point_size)
{
    if (point_size <= 0) {
        return {};
    }
    QString rules = QStringLiteral("QWidget { font-size: %1pt; } QLabel#title { font-size: %2pt; }")
                        .arg(point_size)
                        .arg(qRound(point_size * 1.5));
    // A menu's check marks grow with the font (InterfaceStyle, M16): the
    // room the theme leaves them on the left (MakeStyleSheet()), and the
    // other paddings, in proportion; so does their box, which the text comes
    // after, half the padding from the left: the check mark in the middle
    // between the menu's edge and the text (M16-02: it stayed at the left).
    const qreal scale = point_size / QApplication::font().pointSizeF();
    if (scale > 1.0) {
        rules += QStringLiteral("QMenu::item { padding: %1px %2px %1px %3px; }")
                     .arg(qRound(4 * scale))
                     .arg(qRound(20 * scale))
                     .arg(qRound(28 * scale));
        rules += QStringLiteral("QMenu::indicator { width: %1px; height: %1px; left: %1px; }")
                     .arg(qRound(14 * scale));
        // So does the arrow of a tool button with a menu (the toolbar's
        // display mode): the theme places it, at the size of the system's
        // font (QStyle::PM_MenuButtonIndicator, 12), with the room it leaves
        // it (M16 code review).
        rules += QStringLiteral(
                     "QToolButton[popupMode=\"2\"] { padding-right: %1px; } "
                     "QToolButton[popupMode=\"2\"]::menu-indicator "
                     "{ width: %2px; height: %2px; }")
                     .arg(qRound(16 * scale))
                     .arg(qRound(12 * scale));
    }
    return rules;
}

// The colours of the theme (once ApplyTheme() chose them) and the font size.
void SetStyleSheet()
{
    const ThemeState& state = State();
    qApp->setStyleSheet((state.applied != nullptr ? MakeStyleSheet(*state.applied) : QString()) +
                        FontRules(state.font_size));
}

void UseColors(const ThemeColors& colors)
{
    ThemeState& state = State();
    state.colors = &colors;
    // Setting the style sheet again restyles every widget: skip it when the
    // colours are already in use (the system may report the scheme that
    // ApplyTheme() just asked for).
    if (state.applied == &colors) {
        return;
    }
    state.applied = &colors;
    // Also tells the Windows window frames to check their colours again.
    QApplication::setPalette(MakePalette(colors));
    SetStyleSheet();
}

// The operating system switched between dark and light (or the colour scheme
// was requested by ApplyTheme()).
void OnColorSchemeChanged(Qt::ColorScheme scheme)
{
    if (State().preference == ThemePreference::System) {
        UseColors(IsDarkTheme(ThemePreference::System, scheme) ? DarkTheme() : LightTheme());
    }
}

}  // namespace

void ApplyFontSize(int point_size)
{
    ThemeState& state = State();
    const int size = std::max(point_size, 0);
    // Setting the style sheet again restyles every widget.
    if (size == state.font_size) {
        return;
    }
    state.font_size = size;
    SetStyleSheet();
}

void ApplyTheme(ThemePreference preference)
{
    ThemeState& state = State();
    state.preference = preference;

    // Fusion draws everything from the palette and looks the same on every
    // platform; the native Windows styles ignore a dark palette for many parts.
    if (!state.fusion) {
        state.fusion = new InterfaceStyle;  // Fusion, grown with the font
        QApplication::setStyle(state.fusion);
    }
    // Menus without icons, as in VS Code.
    QCoreApplication::setAttribute(Qt::AA_DontShowIconsInMenus);

    QStyleHints* hints = QGuiApplication::styleHints();
    // Connected once, on the first call; the changes only matter for System.
    static const QMetaObject::Connection system_changes =
        QObject::connect(hints, &QStyleHints::colorSchemeChanged, qApp, &OnColorSchemeChanged);
    Q_UNUSED(system_changes);
    // Asking for Unknown returns to the system's scheme, which is then read
    // back (on Windows at once; where the platform reports it later,
    // OnColorSchemeChanged() corrects the colours). The window frames take the
    // scheme from here and the darkness from the palette.
    hints->setColorScheme(RequestedColorScheme(preference));
    UseColors(IsDarkTheme(preference, hints->colorScheme()) ? DarkTheme() : LightTheme());
}

const ThemeColors& CurrentTheme()
{
    return *State().colors;
}

Qt::ColorScheme RequestedColorScheme(ThemePreference preference)
{
    switch (preference) {
        case ThemePreference::Dark:
            return Qt::ColorScheme::Dark;
        case ThemePreference::Light:
            return Qt::ColorScheme::Light;
        case ThemePreference::System:
            break;
    }
    return Qt::ColorScheme::Unknown;
}

void ApplyFontFallbacks()
{
#ifdef Q_OS_WIN
    // Installed with every Windows since Vista. On a Traditional Chinese
    // Windows Qt found Ami R first, installed with other software (M17-03).
    const QString korean = QStringLiteral("Malgun Gothic");
    if (!QFontDatabase::applicationFallbackFontFamilies(QChar::Script_Hangul).contains(korean)) {
        QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Hangul, korean);
    }
#endif
}

}  // namespace tsuzuku
