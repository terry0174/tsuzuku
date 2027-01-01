#include "ui/Appearance.h"

#include <QApplication>
#include <QFont>
#include <QFontDatabase>
#include <QPointer>
#include <QRawFont>
#include <QScreen>
#include <QStyle>
#include <QStyleHints>
#include <QWidget>
#include <QWindow>

#include <algorithm>

#ifdef Q_OS_WIN
#include <QOperatingSystemVersion>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "diagnostics/LogCategories.h"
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
// again, the titles of the settings' groups a quarter (docs/milestones/
// M32.5-interface-structure.md, M32.5-02). None for 0: the platform's fonts.
QString FontRules(int point_size)
{
    if (point_size <= 0) {
        return {};
    }
    QString rules = QStringLiteral(
                        "QWidget { font-size: %1pt; } QLabel#title { font-size: %2pt; } "
                        "QLabel#settingsSectionTitle { font-size: %3pt; }")
                        .arg(point_size)
                        .arg(qRound(point_size * 1.5))
                        .arg(QString::number(point_size * 1.25));
    // A menu's check marks grow with the font (InterfaceStyle, M16): the
    // room the theme leaves them on the left (MakeStyleSheet()), and the
    // other paddings, in proportion; so does their box, which the text comes
    // after, half the padding from the left: the check mark in the middle
    // between the menu's edge and the text (M16-02: it stayed at the left).
    // MenuSection's titles follow them (M27).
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

#ifdef Q_OS_WIN
// Windows 10 shows the frame Qt has just set for a title bar (dark or light,
// DWMWA_USE_IMMERSIVE_DARK_MODE) only the next time it draws the title bar,
// for example as the window becomes active or inactive (M22-04). Drawing it
// in the other state and back shows it at once, as Electron does on Windows 10
// (Windows 11 changes the title bar by itself).
void RedrawTitleBar(const QWindow& window)
{
    if (QGuiApplication::platformName() != QLatin1String("windows") ||
        QOperatingSystemVersion::current() >= QOperatingSystemVersion::Windows11) {
        return;
    }
    const auto hwnd = reinterpret_cast<HWND>(window.winId());
    if (IsWindowVisible(hwnd) == FALSE ||
        (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_CAPTION) != WS_CAPTION) {
        return;
    }
    WINDOWINFO info{};
    info.cbSize = sizeof(info);
    const bool active =
        GetWindowInfo(hwnd, &info) != FALSE && info.dwWindowStatus == WS_ACTIVECAPTION;
    SendMessageW(hwnd, WM_NCACTIVATE, active ? FALSE : TRUE, 0);
    SendMessageW(hwnd, WM_NCACTIVATE, active ? TRUE : FALSE, 0);
}
#endif

// On Windows Qt sets the dark or light frame of a title bar when the colour
// scheme changes, from the palette of then (the previous one: ApplyTheme()
// asks for the scheme first), and again when the palette change that it posts
// to every window (QGuiApplication) arrives, after the contents have changed
// (M22-04). Delivered now; to the widget first, whose palette the frame reads
// (the window hands the change on to its widget only after the frame).
void UpdateWindowFrames()
{
    QEvent change(QEvent::ApplicationPaletteChange);
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        QWindow* window = widget->windowHandle();
        if (window == nullptr || window->handle() == nullptr) {
            continue;  // created later, with the palette of then
        }
        QCoreApplication::sendEvent(widget, &change);
        QCoreApplication::sendEvent(window, &change);
#ifdef Q_OS_WIN
        RedrawTitleBar(*window);
#endif
    }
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
    QApplication::setPalette(MakePalette(colors));
    SetStyleSheet();
    // The windows' frames with their contents, not after them.
    UpdateWindowFrames();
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

QString LanguageFontFamily(const QString& language)
{
    const bool traditional = language == u"zh-TW";
    if (!traditional && language != u"zh-CN") {
        return {};
    }
#if defined(Q_OS_WIN)
    return traditional ? QStringLiteral("Microsoft JhengHei UI")
                       : QStringLiteral("Microsoft YaHei UI");
#elif defined(Q_OS_MACOS)
    return traditional ? QStringLiteral("PingFang TC") : QStringLiteral("PingFang SC");
#else
    return traditional ? QStringLiteral("Noto Sans CJK TC") : QStringLiteral("Noto Sans CJK SC");
#endif
}

LanguageFont ChooseLanguageFont(const QString& language, bool installed,
                                const QString& system_family, bool system_draws_chinese)
{
    const QString family = LanguageFontFamily(language);
    if (family.isEmpty() || !installed) {
        return {};
    }
    return {family,
            system_draws_chinese && system_family.compare(family, Qt::CaseInsensitive) != 0};
}

void ApplyLanguageFont(const QString& language)
{
    const QString family = LanguageFontFamily(language);
    if (family.isEmpty()) {
        return;
    }
    // The font the system's draws with (not a fallback): does it have 中?
    const QFont system = QApplication::font();
    const QRawFont raw = QRawFont::fromFont(system);
    const LanguageFont chosen =
        ChooseLanguageFont(language, QFontDatabase::hasFamily(family), raw.familyName(),
                           raw.isValid() && raw.supportsCharacter(QChar(0x4E2D)));
    if (chosen.family.isEmpty()) {
        qCInfo(lcUi).noquote() << "The font for" << language << "is not installed:" << family;
        return;
    }
    if (!QFontDatabase::applicationFallbackFontFamilies(QChar::Script_Han)
             .contains(chosen.family)) {
        QFontDatabase::addApplicationFallbackFontFamily(QChar::Script_Han, chosen.family);
    }
    if (chosen.replace_system) {
        // Every class's font too: setting the application's font clears
        // theirs (the platform's), and they are not set again after the
        // style was (ApplyTheme()).
        QFont font = system;
        font.setFamilies({chosen.family});
        QApplication::setFont(font);
        qCInfo(lcUi).noquote() << "Interface font:" << chosen.family << "in place of"
                               << raw.familyName();
    }
}

QSize SizeInLines(QWidget& dialog, int width, int height)
{
    dialog.ensurePolished();
    const int line = dialog.fontMetrics().height();
    QSize size(width * line, height * line);
    const QWidget* parent = dialog.parentWidget();
    if (const QScreen* screen = parent != nullptr ? parent->screen() : dialog.screen()) {
        size = size.boundedTo(screen->availableGeometry().size() * 0.8);
    }
    return size;
}

}  // namespace tsuzuku
