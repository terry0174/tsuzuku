#include "ui/Appearance.h"

#include <QApplication>
#include <QFont>
#include <QPointer>
#include <QStyle>
#include <QStyleFactory>
#include <QStyleHints>

#include "ui/Theme.h"

namespace tsuzuku {

namespace {

struct ThemeState {
    ThemePreference preference = ThemePreference::Dark;
    const ThemeColors* colors = &DarkTheme();
    // The colours set on the application; none before ApplyTheme().
    const ThemeColors* applied = nullptr;
    // The Fusion style set by ApplyTheme(); null until then, or after something
    // else replaced (and so deleted) it.
    QPointer<QStyle> fusion;
};

ThemeState& State()
{
    static ThemeState state;
    return state;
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
    qApp->setStyleSheet(MakeStyleSheet(colors));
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

void ApplyTheme(ThemePreference preference)
{
    ThemeState& state = State();
    state.preference = preference;

    // Fusion draws everything from the palette and looks the same on every
    // platform; the native Windows styles ignore a dark palette for many parts.
    if (!state.fusion) {
        state.fusion = QStyleFactory::create(QStringLiteral("Fusion"));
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

}  // namespace tsuzuku
