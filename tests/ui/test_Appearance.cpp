#include <QApplication>
#include <QPalette>
#include <QScopeGuard>
#include <QStyle>
#include <QStyleHints>
#include <QTest>
#include <QWidget>

#include "ui/Appearance.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// The name of the style under the application's style sheet, if any: the
// style sheet wraps the style in one that has no name.
QString BaseStyleName()
{
    const QString sheet = qApp->styleSheet();
    qApp->setStyleSheet(QString());
    const QString name = QApplication::style()->name();
    qApp->setStyleSheet(sheet);
    return name;
}

// What the operating system does when the user switches between dark and
// light: the offscreen platform of the tests has no system setting.
void SimulateSystemColorScheme(Qt::ColorScheme scheme)
{
    emit QGuiApplication::styleHints() -> colorSchemeChanged(scheme);
}

}  // namespace

class TestAppearance : public QObject {
    Q_OBJECT

private slots:
    // First: the system's font is kept from the first call.
    void applyFontSize_zeroWithoutChange_keepsTheFontsOfClasses();
    void applyFontSize_size_changesTheWholeProgram();
    void applyFontSize_zero_restoresTheSystemSize();
    void applyTheme_dark_usesFusionAndTheDarkPalette();
    void applyTheme_light_usesTheLightPalette();
    void applyTheme_switching_replacesTheColors();
    void applyTheme_system_followsTheSystemWhileRunning();
    void applyTheme_darkOrLight_ignoresTheSystem();
    void applyTheme_palette_letsWindowsDrawMatchingTitleBars();
    void requestedColorScheme_preference_asksThePlatform_data();
    void requestedColorScheme_preference_asksThePlatform();
};

void TestAppearance::applyFontSize_zeroWithoutChange_keepsTheFontsOfClasses()
{
    // The platform may give some classes their own fonts (menus, message
    // boxes); the default size 0 must not reset them.
    QFont menu_font = QApplication::font();
    menu_font.setPointSize(31);
    QApplication::setFont(menu_font, "QMenu");
    const auto restore = qScopeGuard([] { QApplication::setFont(QApplication::font()); });

    ApplyFontSize(0);

    QCOMPARE(QApplication::font("QMenu").pointSize(), 31);
}

void TestAppearance::applyFontSize_size_changesTheWholeProgram()
{
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    QWidget existing;
    ApplyFontSize(20);
    QCOMPARE(QApplication::font().pointSize(), 20);
    QWidget created;
    QCOMPARE(created.font().pointSize(), 20);
    // Widgets made before follow it once the event loop delivers the change.
    QTRY_COMPARE(existing.font().pointSize(), 20);
}

void TestAppearance::applyFontSize_zero_restoresTheSystemSize()
{
    const QFont system_font = QApplication::font();
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    ApplyFontSize(14);
    QCOMPARE(QApplication::font().pointSize(), 14);
    QCOMPARE(QApplication::font().family(), system_font.family());
    ApplyFontSize(0);
    QCOMPARE(QApplication::font(), system_font);
}

void TestAppearance::applyTheme_dark_usesFusionAndTheDarkPalette()
{
    // Some other style, as the platform may choose (the offscreen platform of
    // the tests already uses Fusion).
    QApplication::setStyle(QStringLiteral("Windows"));
    QCOMPARE(BaseStyleName().toLower(), QStringLiteral("windows"));

    ApplyTheme(ThemePreference::Dark);

    // Fusion draws everything from the palette, on every platform.
    QCOMPARE(BaseStyleName().toLower(), QStringLiteral("fusion"));
    QCOMPARE(&CurrentTheme(), &DarkTheme());
    QCOMPARE(QApplication::palette().color(QPalette::Window), DarkTheme().content);
    QCOMPARE(QApplication::palette().color(QPalette::Text), DarkTheme().text);
    QWidget widget;
    QCOMPARE(widget.palette().color(QPalette::Window), DarkTheme().content);
}

void TestAppearance::applyTheme_light_usesTheLightPalette()
{
    ApplyTheme(ThemePreference::Light);

    QCOMPARE(BaseStyleName().toLower(), QStringLiteral("fusion"));
    QCOMPARE(&CurrentTheme(), &LightTheme());
    QCOMPARE(QApplication::palette().color(QPalette::Window), LightTheme().content);
    QCOMPARE(QApplication::palette().color(QPalette::Text), LightTheme().text);
}

void TestAppearance::applyTheme_switching_replacesTheColors()
{
    // Widgets that already exist follow the new palette through the event loop.
    QWidget existing;
    ApplyTheme(ThemePreference::Dark);
    QTRY_COMPARE(existing.palette().color(QPalette::Window), DarkTheme().content);

    ApplyTheme(ThemePreference::Light);

    QTRY_COMPARE(existing.palette().color(QPalette::Window), LightTheme().content);
    QCOMPARE(&CurrentTheme(), &LightTheme());
}

void TestAppearance::applyTheme_system_followsTheSystemWhileRunning()
{
    ApplyTheme(ThemePreference::System);
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });

    SimulateSystemColorScheme(Qt::ColorScheme::Light);
    QCOMPARE(&CurrentTheme(), &LightTheme());
    QCOMPARE(QApplication::palette().color(QPalette::Window), LightTheme().content);

    SimulateSystemColorScheme(Qt::ColorScheme::Dark);
    QCOMPARE(&CurrentTheme(), &DarkTheme());
    QCOMPARE(QApplication::palette().color(QPalette::Window), DarkTheme().content);
}

void TestAppearance::applyTheme_darkOrLight_ignoresTheSystem()
{
    ApplyTheme(ThemePreference::Dark);
    SimulateSystemColorScheme(Qt::ColorScheme::Light);
    QCOMPARE(&CurrentTheme(), &DarkTheme());

    ApplyTheme(ThemePreference::Light);
    SimulateSystemColorScheme(Qt::ColorScheme::Dark);
    QCOMPARE(&CurrentTheme(), &LightTheme());
}

void TestAppearance::applyTheme_palette_letsWindowsDrawMatchingTitleBars()
{
    // On Windows, Qt draws a dark title bar when the colour scheme is dark and
    // the window text is lighter than the window (qwindowswindow.cpp,
    // shouldApplyDarkFrame); a light palette keeps the light title bar.
    ApplyTheme(ThemePreference::Dark);
    QPalette palette = QApplication::palette();
    QVERIFY(palette.color(QPalette::WindowText).lightness() >
            palette.color(QPalette::Window).lightness());

    ApplyTheme(ThemePreference::Light);
    palette = QApplication::palette();
    QVERIFY(palette.color(QPalette::WindowText).lightness() <
            palette.color(QPalette::Window).lightness());
}

void TestAppearance::requestedColorScheme_preference_asksThePlatform_data()
{
    QTest::addColumn<ThemePreference>("preference");
    QTest::addColumn<Qt::ColorScheme>("scheme");
    QTest::newRow("dark") << ThemePreference::Dark << Qt::ColorScheme::Dark;
    QTest::newRow("light") << ThemePreference::Light << Qt::ColorScheme::Light;
    // Unknown asks for the system's scheme.
    QTest::newRow("system") << ThemePreference::System << Qt::ColorScheme::Unknown;
}

void TestAppearance::requestedColorScheme_preference_asksThePlatform()
{
    QFETCH(ThemePreference, preference);
    QFETCH(Qt::ColorScheme, scheme);
    QCOMPARE(RequestedColorScheme(preference), scheme);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAppearance)
#include "test_Appearance.moc"
