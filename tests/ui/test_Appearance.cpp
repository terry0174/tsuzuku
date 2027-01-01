#include <initializer_list>

#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QFontDatabase>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPalette>
#include <QProxyStyle>
#include <QPushButton>
#include <QScopeGuard>
#include <QSlider>
#include <QStatusBar>
#include <QStyle>
#include <QStyleHints>
#include <QTest>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QWidget>
#include <QWindow>

#include "core/QtPlatform.h"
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
    // Through the program's proxy (InterfaceStyle, M16: Fusion grown with
    // the font) to what draws.
    const QStyle* style = QApplication::style();
    if (const auto* proxy = qobject_cast<const QProxyStyle*>(style)) {
        style = proxy->baseStyle();
    }
    const QString name = style->name();
    qApp->setStyleSheet(sheet);
    return name;
}

// What the operating system does when the user switches between dark and
// light: the offscreen platform of the tests has no system setting. (Calling
// the signal emits it, as the platform would.)
void SimulateSystemColorScheme(Qt::ColorScheme scheme)
{
    QGuiApplication::styleHints()->colorSchemeChanged(scheme);
}

// The colour of one pixel of the widget as the style draws it.
QColor PixelAt(QWidget& widget, QPoint point)
{
    widget.ensurePolished();
    return widget.grab().toImage().pixelColor(point);
}

// Counts the events of one type a widget receives.
class EventCounter : public QObject {
public:
    explicit EventCounter(QEvent::Type type) : type_(type) {}
    int count = 0;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == type_) {
            ++count;
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QEvent::Type type_;
};

// What the frame of a window learns when the palette changes: Qt posts the
// change to every window, and on Windows the title bar then takes the dark or
// light frame from the palette of the window's widget at that moment
// (qwindowswindow.cpp, shouldApplyDarkFrame).
class FrameWatcher : public QObject {
public:
    explicit FrameWatcher(QWidget& window) : window_(window)
    {
        window.windowHandle()->installEventFilter(this);
    }
    int changes = 0;
    bool dark = false;

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        if (event->type() == QEvent::ApplicationPaletteChange) {
            ++changes;
            dark = IsDarkPalette(window_.palette());
        }
        return QObject::eventFilter(watched, event);
    }

private:
    QWidget& window_;
};

const ThemeColors& ThemeByName(const QByteArray& name)
{
    return name == "dark" ? DarkTheme() : LightTheme();
}

ThemePreference PreferenceByName(const QByteArray& name)
{
    return name == "dark" ? ThemePreference::Dark : ThemePreference::Light;
}

}  // namespace

class TestAppearance : public QObject {
    Q_OBJECT

private slots:
    // First: the system's font is kept from the first call.
    void applyFontSize_zeroWithoutChange_keepsTheFontsOfClasses();
    void applyFontSize_size_changesTheWholeProgram();
    void applyFontSize_zero_restoresTheSystemSize();
    void applyFontSize_withTheTheme_reachesTheWidgetsOfOpenWindows();
    void applyFontSize_size_keepsTheAboutTitleLarger();
    void applyFontSize_size_settingsGroupTitlesAQuarterLarger();
    void applyTheme_dark_usesFusionAndTheDarkPalette();
    void applyTheme_light_usesTheLightPalette();
    void applyTheme_switching_replacesTheColors();
    void applyTheme_system_followsTheSystemWhileRunning();
    void applyTheme_darkOrLight_ignoresTheSystem();
    void applyTheme_palette_letsWindowsDrawMatchingTitleBars();
    void applyTheme_switching_windowFramesTakeTheNewPaletteAtOnce();
    void isDarkPalette_eachTheme_asTheProgram();
    void requestedColorScheme_preference_asksThePlatform_data();
    void requestedColorScheme_preference_asksThePlatform();
    void applyTheme_styleSheet_paintsTheBarsAndFields_data();
    void applyTheme_styleSheet_paintsTheBarsAndFields();
    void applyTheme_styleSheet_paintsMenus_data();
    void applyTheme_styleSheet_paintsMenus();
    void applyTheme_styleSheet_comboBoxSeparatorAsAMenus_data();
    void applyTheme_styleSheet_comboBoxSeparatorAsAMenus();
    void applyTheme_styleSheet_checkedButtonInTheButtonColour_data();
    void applyTheme_styleSheet_checkedButtonInTheButtonColour();
    void applyTheme_styleSheet_keepsTheFontSize();
    void applyTheme_menus_showNoIcons();
    void applyTheme_sameThemeAgain_leavesTheWidgetsAlone();
    // docs/milestones/M30-startup-history.md, M30-04.
    void applyTheme_light_listSelectionLightGrayFramedWhereTheKeysAre();
    void applyTheme_light_menuItemUnderTheMouseLightGray();
    void applyTheme_light_primaryButtonLightBlue();
    void applyTheme_light_sliderFilledWithTheAccent();
    void applyFontFallbacks_hangul_malgunGothicOnWindows();
    // docs/milestones/M33-interface-languages.md, 設計重點 4.
    void languageFontFamily_chinese_theSystemsFontOfEach();
    void chooseLanguageFont_traditionalShapesForSimplified_replacesTheSystemsFont();
    void chooseLanguageFont_systemsFontIsTheLanguages_onlyTheFallback();
    void chooseLanguageFont_systemsFontWithoutChinese_onlyTheFallback();
    void chooseLanguageFont_englishOrNotInstalled_nothing();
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
    auto* child = new QLabel(&existing);
    existing.ensurePolished();
    child->ensurePolished();
    ApplyFontSize(20);
    QWidget created;
    created.ensurePolished();
    QCOMPARE(created.font().pointSize(), 20);
    // Widgets made before follow it too.
    QTRY_COMPARE(existing.font().pointSize(), 20);
    QTRY_COMPARE(child->font().pointSize(), 20);
}

void TestAppearance::applyFontSize_zero_restoresTheSystemSize()
{
    const QFont system_font = QApplication::font();
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    QLabel label;
    label.ensurePolished();
    ApplyFontSize(23);
    QTRY_COMPARE(label.font().pointSize(), 23);
    QCOMPARE(label.font().family(), system_font.family());
    ApplyFontSize(0);
    QTRY_COMPARE(label.font().pointSize(), system_font.pointSize());
}

void TestAppearance::applyFontSize_withTheTheme_reachesTheWidgetsOfOpenWindows()
{
    // The theme is a style sheet, and Qt does not hand a font set with
    // QApplication::setFont() to the widgets under a style sheet: only the
    // windows took the new size, not their menus, fields and labels (M6-01).
    ApplyTheme(ThemePreference::Dark);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    QWidget window;
    auto* field = new QLineEdit(&window);
    auto* label = new QLabel(QStringLiteral("Tsuzuku"), &window);
    window.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window));
    ApplyFontSize(21);
    QTRY_COMPARE(field->font().pointSize(), 21);
    QTRY_COMPARE(label->font().pointSize(), 21);
    ApplyFontSize(0);
    QTRY_COMPARE(field->font().pointSize(), QApplication::font().pointSize());
}

void TestAppearance::applyFontSize_size_keepsTheAboutTitleLarger()
{
    // The style sheet sets the size of every widget; the title of "About"
    // (QLabel "title") stays half as large again.
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    ApplyFontSize(20);
    QLabel title;
    title.setObjectName(QStringLiteral("title"));
    title.ensurePolished();
    QCOMPARE(title.font().pointSize(), 30);
}

void TestAppearance::applyFontSize_size_settingsGroupTitlesAQuarterLarger()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-02 (the owner's
    // R3): the titles of the settings' groups a quarter larger than the
    // settings, at a size of the user's too.
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });
    ApplyFontSize(20);
    QLabel title;
    title.setObjectName(QStringLiteral("settingsSectionTitle"));
    title.ensurePolished();
    QCOMPARE(title.font().pointSizeF(), 25.0);
    ApplyFontSize(9);
    QTRY_COMPARE(title.font().pointSizeF(), 11.25);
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

void TestAppearance::applyTheme_switching_windowFramesTakeTheNewPaletteAtOnce()
{
    // M22-04: on Windows the title bars kept the previous theme for a while
    // after the windows' contents had changed: the frames heard of the new
    // palette only from the event loop. The change reaches every window while
    // switching, the main window's and a dialog's over it, with the window's
    // palette (which the frame reads) already the new one; also when the
    // system switches.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    ApplyTheme(ThemePreference::Dark);
    QWidget main_window;
    main_window.show();
    QWidget dialog(&main_window, Qt::Dialog);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowExposed(&main_window));
    QVERIFY(QTest::qWaitForWindowExposed(&dialog));
    QCoreApplication::processEvents();  // what earlier switches left posted
    FrameWatcher main_frame(main_window);
    FrameWatcher dialog_frame(dialog);

    const auto switched_to = [&](bool dark) {
        const bool both = main_frame.changes > 0 && dialog_frame.changes > 0 &&
                          main_frame.dark == dark && dialog_frame.dark == dark;
        main_frame.changes = 0;
        dialog_frame.changes = 0;
        return both;
    };
    ApplyTheme(ThemePreference::Light);
    QVERIFY(switched_to(false));
    ApplyTheme(ThemePreference::Dark);
    QVERIFY(switched_to(true));

    ApplyTheme(ThemePreference::System);
    SimulateSystemColorScheme(Qt::ColorScheme::Light);
    QVERIFY(switched_to(false));
    SimulateSystemColorScheme(Qt::ColorScheme::Dark);
    QVERIFY(switched_to(true));
}

void TestAppearance::isDarkPalette_eachTheme_asTheProgram()
{
    // M22 (M21-R3): the window's frame on Wayland (third_party/
    // qtwayland-adwaita) dark or light as the program, whatever the
    // desktop's: dark, light, or the system's.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    ApplyTheme(ThemePreference::Dark);
    SimulateSystemColorScheme(Qt::ColorScheme::Light);
    QVERIFY(IsDarkPalette(QGuiApplication::palette()));
    ApplyTheme(ThemePreference::Light);
    SimulateSystemColorScheme(Qt::ColorScheme::Dark);
    QVERIFY(!IsDarkPalette(QGuiApplication::palette()));
    ApplyTheme(ThemePreference::System);
    SimulateSystemColorScheme(Qt::ColorScheme::Light);
    QVERIFY(!IsDarkPalette(QGuiApplication::palette()));
    SimulateSystemColorScheme(Qt::ColorScheme::Dark);
    QVERIFY(IsDarkPalette(QGuiApplication::palette()));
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

void TestAppearance::applyTheme_styleSheet_paintsTheBarsAndFields_data()
{
    QTest::addColumn<QByteArray>("theme");
    QTest::newRow("dark") << QByteArray("dark");
    QTest::newRow("light") << QByteArray("light");
}

void TestAppearance::applyTheme_styleSheet_paintsTheBarsAndFields()
{
    QFETCH(QByteArray, theme);
    ApplyTheme(PreferenceByName(theme));
    const ThemeColors& colors = ThemeByName(theme);

    // The toolbar: the chrome colour, with a line below.
    QToolBar toolbar;
    toolbar.setMovable(false);
    toolbar.resize(200, 40);
    QCOMPARE(PixelAt(toolbar, QPoint(196, 20)), colors.chrome);
    QCOMPARE(PixelAt(toolbar, QPoint(196, 39)), colors.border);

    // The status bar: the chrome colour, with a line above.
    QStatusBar status_bar;
    status_bar.setSizeGripEnabled(false);
    status_bar.resize(200, 24);
    QCOMPARE(PixelAt(status_bar, QPoint(100, 12)), colors.chrome);
    QCOMPARE(PixelAt(status_bar, QPoint(100, 0)), colors.border);

    // A text field: the input colours.
    QLineEdit field;
    field.resize(120, 26);
    QCOMPARE(PixelAt(field, QPoint(60, 13)), colors.input_background);
    QCOMPARE(PixelAt(field, QPoint(60, 0)), colors.input_border);
}

void TestAppearance::applyTheme_styleSheet_paintsMenus_data()
{
    applyTheme_styleSheet_paintsTheBarsAndFields_data();
}

void TestAppearance::applyTheme_styleSheet_paintsMenus()
{
    QFETCH(QByteArray, theme);
    ApplyTheme(PreferenceByName(theme));
    const ThemeColors& colors = ThemeByName(theme);

    QMenu menu;
    menu.addAction(QStringLiteral("Item"));
    menu.ensurePolished();
    menu.resize(menu.sizeHint());
    const int middle = menu.width() / 2;
    QCOMPARE(PixelAt(menu, QPoint(middle, 0)), colors.menu_border);
    // The space below the last item.
    QCOMPARE(PixelAt(menu, QPoint(middle, menu.height() - 3)), colors.menu_background);
}

void TestAppearance::applyTheme_styleSheet_comboBoxSeparatorAsAMenus_data()
{
    applyTheme_styleSheet_paintsTheBarsAndFields_data();
}

void TestAppearance::applyTheme_styleSheet_comboBoxSeparatorAsAMenus()
{
    QFETCH(QByteArray, theme);
    ApplyTheme(PreferenceByName(theme));
    const ThemeColors& colors = ThemeByName(theme);

    // M18-04: the folders of the bookmark's bubble, in groups. A line with
    // space above and below, as in a menu (Fusion's is all but unseen in
    // the dark theme).
    QComboBox combo;
    combo.addItems({QStringLiteral("A"), QStringLiteral("B")});
    combo.insertSeparator(1);
    combo.showPopup();
    QAbstractItemView* view = combo.view();
    QTRY_VERIFY(view->isVisible());
    const QRect separator = view->visualRect(combo.model()->index(1, 0));
    QVERIFY2(separator.height() >= 9, qPrintable(QString::number(separator.height())));
    const QImage image = view->viewport()->grab().toImage();
    const int x = separator.center().x();
    QCOMPARE(image.pixelColor(x, separator.top() + 4), colors.menu_separator);
    QCOMPARE(image.pixelColor(x, separator.top() + 1), colors.menu_background);
    QCOMPARE(image.pixelColor(x, separator.bottom() - 1), colors.menu_background);
    combo.hidePopup();
}

void TestAppearance::applyTheme_styleSheet_checkedButtonInTheButtonColour_data()
{
    applyTheme_styleSheet_paintsTheBarsAndFields_data();
}

void TestAppearance::applyTheme_styleSheet_checkedButtonInTheButtonColour()
{
    // M26.5: a button that stays pressed (the shortcuts' Show All) is seen
    // to be, in the primary button's colour as a toggle button of Windows
    // (the light theme's softened, M30-04); not pressed, as the other
    // buttons.
    QFETCH(QByteArray, theme);
    ApplyTheme(PreferenceByName(theme));
    const ThemeColors& colors = ThemeByName(theme);
    QPushButton button(QStringLiteral("Show All"));
    button.setCheckable(true);
    button.resize(120, 30);
    const QPoint inside(4, 15);  // within the border, before the text
    QVERIFY(PixelAt(button, inside) != colors.primary_button);
    button.setChecked(true);
    QCOMPARE(PixelAt(button, inside), colors.primary_button);
    button.setChecked(false);
    QVERIFY(PixelAt(button, inside) != colors.primary_button);
}

void TestAppearance::applyTheme_styleSheet_keepsTheFontSize()
{
    ApplyTheme(ThemePreference::Dark);
    ApplyFontSize(20);
    const auto restore = qScopeGuard([] { ApplyFontSize(0); });

    // The style sheet sets colours and spacing only, so ui.font_size still
    // applies to every kind of widget it styles.
    QMenuBar menu_bar;
    QMenu menu;
    QToolButton button;
    QLineEdit field;
    QStatusBar status_bar;
    QLabel label;
    for (QWidget* widget :
         std::initializer_list<QWidget*>{&menu_bar, &menu, &button, &field, &status_bar, &label}) {
        widget->ensurePolished();
        QVERIFY2(widget->font().pointSize() == 20, widget->metaObject()->className());
    }
}

void TestAppearance::applyTheme_menus_showNoIcons()
{
    ApplyTheme(ThemePreference::Dark);
    // As in VS Code; the Go menu would otherwise repeat the toolbar's icons.
    QVERIFY(QCoreApplication::testAttribute(Qt::AA_DontShowIconsInMenus));
}

void TestAppearance::applyTheme_sameThemeAgain_leavesTheWidgetsAlone()
{
    ApplyTheme(ThemePreference::Dark);
    QLabel label;
    label.ensurePolished();
    EventCounter restyled(QEvent::StyleChange);
    label.installEventFilter(&restyled);

    // Setting the same style sheet again would restyle every widget, for
    // example when the system reports the scheme that was just applied.
    ApplyTheme(ThemePreference::Dark);
    QCOMPARE(restyled.count, 0);

    ApplyTheme(ThemePreference::Light);
    QVERIFY(restyled.count > 0);
    ApplyTheme(ThemePreference::Dark);
}

void TestAppearance::applyFontFallbacks_hangul_malgunGothicOnWindows()
{
    // Korean names (M17-03): Qt took the first font with Hangul it found, on
    // the owner's Traditional Chinese Windows one installed with other
    // software (Ami R), poor at small sizes. Once, however often it is called.
    ApplyFontFallbacks();
    ApplyFontFallbacks();
    const QStringList fallbacks =
        QFontDatabase::applicationFallbackFontFamilies(QChar::Script_Hangul);
#ifdef Q_OS_WIN
    QCOMPARE(fallbacks, QStringList{QStringLiteral("Malgun Gothic")});
#else
    QVERIFY(fallbacks.isEmpty());  // the system's fallback draws Hangul well
#endif
}

void TestAppearance::languageFontFamily_chinese_theSystemsFontOfEach()
{
#if defined(Q_OS_WIN)
    QCOMPARE(LanguageFontFamily(QStringLiteral("zh-TW")), QStringLiteral("Microsoft JhengHei UI"));
    QCOMPARE(LanguageFontFamily(QStringLiteral("zh-CN")), QStringLiteral("Microsoft YaHei UI"));
#elif defined(Q_OS_MACOS)
    QCOMPARE(LanguageFontFamily(QStringLiteral("zh-TW")), QStringLiteral("PingFang TC"));
    QCOMPARE(LanguageFontFamily(QStringLiteral("zh-CN")), QStringLiteral("PingFang SC"));
#else
    QCOMPARE(LanguageFontFamily(QStringLiteral("zh-TW")), QStringLiteral("Noto Sans CJK TC"));
    QCOMPARE(LanguageFontFamily(QStringLiteral("zh-CN")), QStringLiteral("Noto Sans CJK SC"));
#endif
    QVERIFY(LanguageFontFamily(QStringLiteral("en")).isEmpty());
}

void TestAppearance::chooseLanguageFont_traditionalShapesForSimplified_replacesTheSystemsFont()
{
    // On a Traditional Chinese Windows its font draws Simplified Chinese in
    // Traditional Chinese shapes itself (現況 2): the interface's font is the
    // language's.
    const LanguageFont chosen = ChooseLanguageFont(QStringLiteral("zh-CN"), true,
                                                   QStringLiteral("Microsoft JhengHei UI"), true);
    QCOMPARE(chosen.family, LanguageFontFamily(QStringLiteral("zh-CN")));
    QVERIFY(chosen.replace_system);
}

void TestAppearance::chooseLanguageFont_systemsFontIsTheLanguages_onlyTheFallback()
{
    // Traditional Chinese on a Traditional Chinese Windows: as before.
    const QString family = LanguageFontFamily(QStringLiteral("zh-TW"));
    const LanguageFont chosen = ChooseLanguageFont(QStringLiteral("zh-TW"), true, family, true);
    QCOMPARE(chosen.family, family);
    QVERIFY(!chosen.replace_system);
}

void TestAppearance::chooseLanguageFont_systemsFontWithoutChinese_onlyTheFallback()
{
    // An English system's font: the characters it lacks in the language's.
    const LanguageFont chosen =
        ChooseLanguageFont(QStringLiteral("zh-TW"), true, QStringLiteral("Segoe UI"), false);
    QCOMPARE(chosen.family, LanguageFontFamily(QStringLiteral("zh-TW")));
    QVERIFY(!chosen.replace_system);
}

void TestAppearance::chooseLanguageFont_englishOrNotInstalled_nothing()
{
    QVERIFY(ChooseLanguageFont(QStringLiteral("en"), true, QStringLiteral("Microsoft JhengHei UI"),
                               true)
                .family.isEmpty());
    const LanguageFont missing = ChooseLanguageFont(QStringLiteral("zh-CN"), false,
                                                    QStringLiteral("Microsoft JhengHei UI"), true);
    QVERIFY(missing.family.isEmpty());
    QVERIFY(!missing.replace_system);
}

void TestAppearance::applyTheme_light_listSelectionLightGrayFramedWhereTheKeysAre()
{
    // The light theme: a list's or a tree's selection light gray with dark
    // text, as the thumbnails'; where the keys are, a frame of the accent
    // around the current item. The dark theme as before.
    ApplyTheme(ThemePreference::Light);
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    const ThemeColors& colors = LightTheme();
    QTreeWidget tree;
    tree.setRootIsDecorated(false);
    tree.setHeaderHidden(true);
    auto* first = new QTreeWidgetItem(&tree, QStringList{QStringLiteral("第1卷")});
    new QTreeWidgetItem(&tree, QStringList{QStringLiteral("第2卷")});
    tree.resize(240, 120);
    tree.show();
    tree.activateWindow();
    QVERIFY(QTest::qWaitForWindowActive(&tree));
    tree.setFocus();
    tree.setCurrentItem(first);
    QCOMPARE(tree.palette().color(QPalette::Active, QPalette::Highlight), colors.list_selection);
    QCOMPARE(tree.palette().color(QPalette::Active, QPalette::HighlightedText),
             colors.list_selection_text);
    QCOMPARE(tree.palette().color(QPalette::Inactive, QPalette::Highlight),
             colors.list_inactive_selection);
    const QRect row = tree.visualItemRect(first);
    const QImage image = tree.viewport()->grab().toImage();
    const qreal ratio = image.devicePixelRatio();
    const auto pixel = [&image, ratio](int x, int y) {
        return QColor(image.pixel(qRound(x * ratio), qRound(y * ratio)));
    };
    QCOMPARE(pixel(row.right() - 4, row.center().y()), colors.list_selection);
    QCOMPARE(pixel(row.center().x(), row.top()), colors.accent);
    QCOMPARE(pixel(row.center().x(), row.bottom()), colors.accent);

    ApplyTheme(ThemePreference::Dark);
    QCOMPARE(tree.palette().color(QPalette::Active, QPalette::Highlight), DarkTheme().accent);
}

void TestAppearance::applyTheme_light_menuItemUnderTheMouseLightGray()
{
    ApplyTheme(ThemePreference::Light);
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    QMenu menu;
    QAction* item = menu.addAction(QStringLiteral("Item"));
    menu.addAction(QStringLiteral("Other"));
    menu.popup(QPoint(10, 10));
    QTRY_VERIFY(menu.isVisible());
    menu.setActiveAction(item);
    const QRect rect = menu.actionGeometry(item);
    QCOMPARE(PixelAt(menu, QPoint(rect.right() - 6, rect.center().y())), LightTheme().menu_hover);
    menu.close();
}

void TestAppearance::applyTheme_light_primaryButtonLightBlue()
{
    for (const ThemePreference theme : {ThemePreference::Light, ThemePreference::Dark}) {
        ApplyTheme(theme);
        const ThemeColors& colors = theme == ThemePreference::Light ? LightTheme() : DarkTheme();
        QPushButton button(QStringLiteral("Open"));
        button.setDefault(true);
        button.resize(120, 30);
        QCOMPARE(PixelAt(button, QPoint(4, 15)), colors.primary_button);
    }
    QCOMPARE(DarkTheme().primary_button, DarkTheme().button);  // the dark theme's as before
}

void TestAppearance::applyTheme_light_sliderFilledWithTheAccent()
{
    // docs/milestones/M30-startup-history.md, M30-12: the part of a slider
    // before its handle (the page slider's, the settings'): the accent in
    // both themes (M30-04 made it lighter in the light one).
    ApplyTheme(ThemePreference::Light);
    QSlider slider(Qt::Horizontal);
    slider.ensurePolished();
    QCOMPARE(slider.palette().color(QPalette::Highlight), LightTheme().accent);
    ApplyTheme(ThemePreference::Dark);
    QCOMPARE(slider.palette().color(QPalette::Highlight), DarkTheme().accent);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAppearance)
#include "test_Appearance.moc"
