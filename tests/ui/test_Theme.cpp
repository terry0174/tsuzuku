#include <cmath>

#include <QColor>
#include <QPalette>
#include <QTest>

#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// Relative luminance of an opaque sRGB colour (WCAG 2.x).
double Luminance(const QColor& color)
{
    const auto linear = [](double channel) {
        return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF()) +
           0.0722 * linear(color.blueF());
}

// WCAG contrast ratio between two opaque colours: 1 (none) to 21. Worked
// out here, the theme's colours checked against it (ContrastRatio() too).
double ExpectedContrast(const QColor& a, const QColor& b)
{
    const double la = Luminance(a);
    const double lb = Luminance(b);
    return (std::max(la, lb) + 0.05) / (std::min(la, lb) + 0.05);
}

const ThemeColors& ThemeByName(const QByteArray& name)
{
    return name == "dark" ? DarkTheme() : LightTheme();
}

}  // namespace

class TestTheme : public QObject {
    Q_OBJECT

private slots:
    void themes_darkAndLight_followVsCodeModern();
    void secondaryButtons_dark_filledAsTheFields();
    void isDarkTheme_preferenceAndSystem_decidesDarkness_data();
    void isDarkTheme_preferenceAndSystem_decidesDarkness();
    void blendOver_translucentColor_mixesWithBackground();
    void makePalette_theme_setsTheRoles_data();
    void makePalette_theme_setsTheRoles();
    void makePalette_disabled_isFainterThanText_data();
    void makePalette_disabled_isFainterThanText();
    void textColors_onTheirBackgrounds_haveEnoughContrast_data();
    void textColors_onTheirBackgrounds_haveEnoughContrast();
    void softenedColours_lightTheme_darkAsBefore();
    void finishedMark_greenInBothThemes();
    void makeStyleSheet_lightTheme_listsSoftened();
    void colorsOfPages_theTheme_thePalettes_data();
    void colorsOfPages_theTheme_thePalettes();
    void colorsOfPages_aColour_textAndBlockByItsLightness_data();
    void colorsOfPages_aColour_textAndBlockByItsLightness();
    void colorsOfPages_anyGray_textClearAndBlockBeside();
    void colorsOfPages_blankPage_whiteOnDarkBlackOnLight();
    void contrastRatio_twoColours_wcagEitherWayRound();
};

void TestTheme::softenedColours_lightTheme_darkAsBefore()
{
    // docs/milestones/M30-startup-history.md, M30-04: the light theme's deep
    // blue softened where it covers much, as the mock-ups chosen; the dark
    // theme as before.
    const ThemeColors& light = LightTheme();
    QCOMPARE(light.primary_button, QColor(0xDC, 0xEA, 0xF8));
    QCOMPARE(light.primary_button_hover, QColor(0xCB, 0xE0, 0xF5));
    QCOMPARE(light.primary_button_text, QColor(0x00, 0x4C, 0x99));
    QCOMPARE(light.primary_button_border, QColor(0x9D, 0xC3, 0xEA));
    QCOMPARE(light.menu_hover, light.list_selection);
    QCOMPARE(light.menu_hover_text, light.text);
    const ThemeColors& dark = DarkTheme();
    QCOMPARE(dark.primary_button, dark.button);
    QCOMPARE(dark.primary_button_hover, dark.button_hover);
    QCOMPARE(dark.primary_button_text, dark.button_text);
    QCOMPARE(dark.primary_button_border, dark.button_border);
    QCOMPARE(dark.menu_hover, dark.menu_selection);
    QCOMPARE(dark.menu_hover_text, dark.menu_selection_text);
}

void TestTheme::finishedMark_greenInBothThemes()
{
    // docs/milestones/M30-startup-history.md, M30-18: the mark of a book
    // read to the end, green, as the mock-up chosen (丙).
    QCOMPARE(DarkTheme().finished_mark, QColor(0x2E, 0xA0, 0x43));
    QCOMPARE(LightTheme().finished_mark, QColor(0x1F, 0x88, 0x3D));
}

void TestTheme::makeStyleSheet_lightTheme_listsSoftened()
{
    // M30-04: the lists' selection in the light theme only; the sliders the
    // accent again in both (M30-12).
    const QString light = MakeStyleSheet(LightTheme());
    QVERIFY(light.contains(QLatin1String("QAbstractItemView:active")));
    QVERIFY(light.contains(LightTheme().list_selection.name()));
    QVERIFY(!light.contains(QLatin1String("QSlider")));
    QVERIFY(!light.contains(u'{' + QStringLiteral("list_selection}")));  // all filled in
    const QString dark = MakeStyleSheet(DarkTheme());
    QVERIFY(!dark.contains(QLatin1String("QAbstractItemView")));
    QVERIFY(!dark.contains(QLatin1String("QSlider")));
}

void TestTheme::secondaryButtons_dark_filledAsTheFields()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-04 (the owner):
    // VS Code's dark secondary buttons are transparent, framed in 10% white:
    // on the settings dialog's darker band, Close all but disappeared. Filled
    // as the fields are, lighter where the mouse is; the light theme's had a
    // colour of their own already.
    const ThemeColors& dark = DarkTheme();
    QCOMPARE(dark.button_secondary, dark.input_background);
    QCOMPARE(dark.button_secondary_hover, dark.input_border);
    const ThemeColors& light = LightTheme();
    QCOMPARE(light.button_secondary, QColor(0xE5, 0xE5, 0xE5));
    QCOMPARE(light.button_secondary_hover, QColor(0xCC, 0xCC, 0xCC));
}

void TestTheme::themes_darkAndLight_followVsCodeModern()
{
    // A few anchors from Dark Modern and Light Modern; the full table is in
    // docs/milestones/M3.5-appearance.md.
    const ThemeColors& dark = DarkTheme();
    QVERIFY(dark.dark);
    QCOMPARE(dark.chrome, QColor(0x18, 0x18, 0x18));
    QCOMPARE(dark.content, QColor(0x1F, 0x1F, 0x1F));
    QCOMPARE(dark.text, QColor(0xCC, 0xCC, 0xCC));
    QCOMPARE(dark.accent, QColor(0x00, 0x78, 0xD4));
    QCOMPARE(dark.list_selection, QColor(0x04, 0x39, 0x5E));

    const ThemeColors& light = LightTheme();
    QVERIFY(!light.dark);
    QCOMPARE(light.chrome, QColor(0xF8, 0xF8, 0xF8));
    QCOMPARE(light.content, QColor(0xFF, 0xFF, 0xFF));
    QCOMPARE(light.text, QColor(0x3B, 0x3B, 0x3B));
    QCOMPARE(light.accent, QColor(0x00, 0x5F, 0xB8));
    QCOMPARE(light.list_selection, QColor(0xE8, 0xE8, 0xE8));
}

void TestTheme::isDarkTheme_preferenceAndSystem_decidesDarkness_data()
{
    QTest::addColumn<ThemePreference>("preference");
    QTest::addColumn<Qt::ColorScheme>("system");
    QTest::addColumn<bool>("dark");
    QTest::newRow("dark, system light") << ThemePreference::Dark << Qt::ColorScheme::Light << true;
    QTest::newRow("light, system dark") << ThemePreference::Light << Qt::ColorScheme::Dark << false;
    QTest::newRow("system dark") << ThemePreference::System << Qt::ColorScheme::Dark << true;
    QTest::newRow("system light") << ThemePreference::System << Qt::ColorScheme::Light << false;
    // Some Linux desktops do not tell: the default, dark.
    QTest::newRow("system unknown") << ThemePreference::System << Qt::ColorScheme::Unknown << true;
}

void TestTheme::isDarkTheme_preferenceAndSystem_decidesDarkness()
{
    QFETCH(ThemePreference, preference);
    QFETCH(Qt::ColorScheme, system);
    QFETCH(bool, dark);
    QCOMPARE(IsDarkTheme(preference, system), dark);
}

void TestTheme::blendOver_translucentColor_mixesWithBackground()
{
    QCOMPARE(BlendOver(QColor(255, 255, 255, 0), QColor(10, 20, 30)), QColor(10, 20, 30));
    QCOMPARE(BlendOver(QColor(200, 100, 0), QColor(10, 20, 30)), QColor(200, 100, 0));
    // Half white over black.
    const QColor half = BlendOver(QColor(255, 255, 255, 128), QColor(0, 0, 0));
    QVERIFY2(std::abs(half.red() - 128) <= 1, qPrintable(half.name()));
    QCOMPARE(half.alpha(), 255);
}

void TestTheme::makePalette_theme_setsTheRoles_data()
{
    QTest::addColumn<QByteArray>("theme");
    QTest::newRow("dark") << QByteArray("dark");
    QTest::newRow("light") << QByteArray("light");
}

void TestTheme::makePalette_theme_setsTheRoles()
{
    QFETCH(QByteArray, theme);
    const ThemeColors& colors = ThemeByName(theme);
    const QPalette palette = MakePalette(colors);

    for (const QPalette::ColorGroup group : {QPalette::Active, QPalette::Inactive}) {
        QCOMPARE(palette.color(group, QPalette::Window), colors.content);
        QCOMPARE(palette.color(group, QPalette::WindowText), colors.text);
        QCOMPARE(palette.color(group, QPalette::Base), colors.content);
        QCOMPARE(palette.color(group, QPalette::Text), colors.text);
        QCOMPARE(palette.color(group, QPalette::ButtonText), colors.text);
        QCOMPARE(palette.color(group, QPalette::Highlight), colors.accent);
        QCOMPARE(palette.color(group, QPalette::HighlightedText), colors.menu_selection_text);
        QCOMPARE(palette.color(group, QPalette::ToolTipBase), colors.tooltip_background);
        QCOMPARE(palette.color(group, QPalette::ToolTipText), colors.text);
        QCOMPARE(palette.color(group, QPalette::Link), colors.link);
        QCOMPARE(palette.color(group, QPalette::Accent), colors.accent);
    }
}

void TestTheme::makePalette_disabled_isFainterThanText_data()
{
    makePalette_theme_setsTheRoles_data();
}

void TestTheme::makePalette_disabled_isFainterThanText()
{
    QFETCH(QByteArray, theme);
    const ThemeColors& colors = ThemeByName(theme);
    const QPalette palette = MakePalette(colors);

    const QColor disabled = palette.color(QPalette::Disabled, QPalette::Text);
    QCOMPARE(disabled, BlendOver(colors.text_disabled, colors.content));
    QCOMPARE(palette.color(QPalette::Disabled, QPalette::WindowText), disabled);
    QCOMPARE(palette.color(QPalette::Disabled, QPalette::ButtonText), disabled);
    // Readable, but clearly weaker than the normal text.
    const double normal = ExpectedContrast(colors.text, colors.content);
    const double weaker = ExpectedContrast(disabled, colors.content);
    QVERIFY2(weaker < normal * 0.6, qPrintable(QString::number(weaker)));
    QVERIFY2(weaker > 1.5, qPrintable(QString::number(weaker)));
}

void TestTheme::textColors_onTheirBackgrounds_haveEnoughContrast_data()
{
    QTest::addColumn<QColor>("text");
    QTest::addColumn<QColor>("background");

    for (const QByteArray& name : {QByteArray("dark"), QByteArray("light")}) {
        const ThemeColors& c = ThemeByName(name);
        const auto row = [&name](const char* what) -> QTestData& {
            return QTest::newRow(qPrintable(
                QStringLiteral("%1: %2").arg(QString::fromLatin1(name), QLatin1String(what))));
        };
        row("text on content") << c.text << c.content;
        row("text on chrome") << c.text << c.chrome;
        row("text on the settings' sidebar") << c.text << c.sidebar;
        row("secondary text on content") << c.text_secondary << c.content;
        row("text on hovered button") << c.text << BlendOver(c.hover, c.chrome);
        row("text on pressed button") << c.text << BlendOver(c.pressed, c.chrome);
        row("text in field") << c.text << c.input_background;
        row("selected text in field") << c.text << c.text_selection;
        row("cell name, hovered") << c.text << c.list_hover;
        row("cell name, selected") << c.list_selection_text << c.list_selection;
        row("cell name, selected elsewhere")
            << c.list_inactive_selection_text << c.list_inactive_selection;
        row("menu item") << c.text << c.menu_background;
        row("selected menu item") << c.menu_selection_text << c.menu_selection;
        row("tooltip") << c.text << c.tooltip_background;
        row("button") << c.button_text << c.button;
        row("hovered button") << c.button_text << c.button_hover;
        row("secondary button") << c.button_secondary_text
                                << BlendOver(c.button_secondary, c.content);
        row("primary button") << c.primary_button_text << c.primary_button;
        row("hovered primary button") << c.primary_button_text << c.primary_button_hover;
        row("menu item under the mouse") << c.menu_hover_text << c.menu_hover;
        row("hovered secondary button")
            << c.button_secondary_text << BlendOver(c.button_secondary_hover, c.content);
        row("link") << c.link << c.content;
    }
}

void TestTheme::textColors_onTheirBackgrounds_haveEnoughContrast()
{
    QFETCH(QColor, text);
    QFETCH(QColor, background);
    // WCAG AA for normal text.
    const double ratio = ExpectedContrast(text, background);
    QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("%1 on %2: %3")
                                          .arg(text.name(), background.name())
                                          .arg(ratio, 0, 'f', 2)));
}

void TestTheme::colorsOfPages_theTheme_thePalettes_data()
{
    makePalette_theme_setsTheRoles_data();
}

void TestTheme::colorsOfPages_theTheme_thePalettes()
{
    // M27 (設計重點 2): the pages' background as before, the theme's
    // content colour, its text, and its chrome for a page being loaded or
    // that failed.
    QFETCH(QByteArray, theme);
    const ThemeColors& colors = ThemeByName(theme);
    const PageColors pages = ColorsOfPages(std::nullopt, MakePalette(colors));
    QCOMPARE(pages.background, colors.content);
    QCOMPARE(pages.text, colors.text);
    QCOMPARE(pages.block, colors.chrome);
}

void TestTheme::colorsOfPages_aColour_textAndBlockByItsLightness_data()
{
    QTest::addColumn<QColor>("background");
    QTest::addColumn<QColor>("text");
    QTest::addColumn<QColor>("block");

    // The themes' text on a dark and on a light colour; black or white where
    // that is not clear enough. Pages being loaded or that failed lighter on
    // a dark colour, darker on a light one.
    QTest::newRow("black") << QColor(0x00, 0x00, 0x00) << DarkTheme().text
                           << QColor(0x07, 0x07, 0x07);
    QTest::newRow("white") << QColor(0xFF, 0xFF, 0xFF) << LightTheme().text
                           << QColor(0xF8, 0xF8, 0xF8);
    QTest::newRow("gray") << QColor(0x80, 0x80, 0x80) << QColor(0x00, 0x00, 0x00)
                          << QColor(0x79, 0x79, 0x79);
    QTest::newRow("dark gray") << QColor(0x60, 0x60, 0x60) << QColor(0xFF, 0xFF, 0xFF)
                               << QColor(0x67, 0x67, 0x67);
    QTest::newRow("dark blue") << QColor(0x1E, 0x3A, 0x5F) << DarkTheme().text
                               << QColor(0x25, 0x41, 0x66);
    QTest::newRow("light yellow") << QColor(0xFF, 0xF5, 0xCC) << LightTheme().text
                                  << QColor(0xF8, 0xEE, 0xC5);
    QTest::newRow("blue") << QColor(0x00, 0x00, 0xFF) << DarkTheme().text
                          << QColor(0x07, 0x07, 0xFF);
}

void TestTheme::colorsOfPages_aColour_textAndBlockByItsLightness()
{
    QFETCH(QColor, background);
    QFETCH(QColor, text);
    QFETCH(QColor, block);
    // As far as the themes' chrome is from their content.
    QCOMPARE(DarkTheme().content.red() - DarkTheme().chrome.red(), 7);
    QCOMPARE(LightTheme().content.red() - LightTheme().chrome.red(), 7);
    // Whatever the theme.
    for (const ThemeColors* theme : {&DarkTheme(), &LightTheme()}) {
        const PageColors pages = ColorsOfPages(background, MakePalette(*theme));
        QCOMPARE(pages.background, background);
        QCOMPARE(pages.text, text);
        QCOMPARE(pages.block, block);
    }
}

void TestTheme::colorsOfPages_blankPage_whiteOnDarkBlackOnLight()
{
    // docs/milestones/M30-startup-history.md, M30-16, M30-19: the double
    // page's blank page, as the pages beside it rather than subdued: white on
    // a dark background, black on a light one, the themes' or one chosen.
    const QColor white(0xFF, 0xFF, 0xFF);
    const QColor black(0x00, 0x00, 0x00);
    QCOMPARE(ColorsOfPages(std::nullopt, MakePalette(DarkTheme())).blank, white);
    QCOMPARE(ColorsOfPages(std::nullopt, MakePalette(LightTheme())).blank, black);
    const QPalette palette = MakePalette(DarkTheme());
    QCOMPARE(ColorsOfPages(black, palette).blank, white);
    QCOMPARE(ColorsOfPages(white, palette).blank, black);
    QCOMPARE(ColorsOfPages(QColor(0x80, 0x80, 0x80), palette).blank, black);
}

void TestTheme::colorsOfPages_anyGray_textClearAndBlockBeside()
{
    // Every gray: text that WCAG AA finds clear, and pages being loaded 7
    // levels beside it.
    for (int level = 0; level <= 255; ++level) {
        const QColor background(level, level, level);
        const PageColors pages = ColorsOfPages(background, MakePalette(DarkTheme()));
        const double ratio = ExpectedContrast(pages.text, background);
        QVERIFY2(ratio >= 4.5, qPrintable(QStringLiteral("%1 on %2: %3")
                                              .arg(pages.text.name(), background.name())
                                              .arg(ratio, 0, 'f', 2)));
        QCOMPARE(std::abs(pages.block.red() - level), 7);
        QCOMPARE(pages.block.green(), pages.block.red());
        QCOMPARE(pages.block.blue(), pages.block.red());
    }
}

void TestTheme::contrastRatio_twoColours_wcagEitherWayRound()
{
    // WCAG's: black on white 21, a colour on itself 1, mid gray on white
    // 3.95; the same either way round (what a pull's icon is drawn by,
    // M27-09).
    const QColor white(0xFF, 0xFF, 0xFF);
    const QColor black(0x00, 0x00, 0x00);
    const QColor gray(0x80, 0x80, 0x80);
    QCOMPARE(ContrastRatio(black, white), 21.0);
    QCOMPARE(ContrastRatio(white, black), 21.0);
    QCOMPARE(ContrastRatio(gray, gray), 1.0);
    QVERIFY(std::abs(ContrastRatio(gray, white) - 3.95) < 0.01);
    for (const QColor& colour :
         {DarkTheme().accent, LightTheme().accent, QColor(0x33, 0x66, 0x99), gray}) {
        for (const QColor& on : {DarkTheme().content, LightTheme().content, white, black, gray}) {
            QVERIFY(std::abs(ContrastRatio(colour, on) - ExpectedContrast(colour, on)) < 1e-9);
            QCOMPARE(ContrastRatio(colour, on), ContrastRatio(on, colour));
        }
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestTheme)
#include "test_Theme.moc"
