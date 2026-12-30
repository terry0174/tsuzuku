#include <QApplication>
#include <QColor>
#include <QIcon>
#include <QImage>
#include <QPalette>
#include <QPixmap>
#include <QRegularExpression>
#include <QTest>

#include <cstdlib>

#include "ui/Appearance.h"
#include "ui/Icons.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// Large enough for the lines to have fully covered pixels.
constexpr QSize kLargeSize(64, 64);

// The colours of the fully covered pixels of an icon (edges are
// antialiased, so their colour mixes with the transparent background).
QList<QRgb> SolidColors(const QPixmap& pixmap)
{
    QList<QRgb> colors;
    const QImage image = pixmap.toImage().convertToFormat(QImage::Format_ARGB32);
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = image.pixel(x, y);
            if (qAlpha(pixel) == 255 && !colors.contains(pixel)) {
                colors.append(pixel);
            }
        }
    }
    return colors;
}

// Whether every colour is color, give or take 1 in each channel: where the
// fill and the line of a shape meet, their edges add up to a whole pixel
// rounded a little differently.
bool AllNear(const QList<QRgb>& colors, const QColor& color)
{
    if (colors.isEmpty()) {
        return false;
    }
    for (const QRgb rgb : colors) {
        if (std::abs(qRed(rgb) - color.red()) > 1 || std::abs(qGreen(rgb) - color.green()) > 1 ||
            std::abs(qBlue(rgb) - color.blue()) > 1) {
            return false;
        }
    }
    return true;
}

}  // namespace

class TestIcons : public QObject {
    Q_OBJECT

private slots:
    void themedIcon_everyToolBarIcon_exists_data();
    void themedIcon_everyToolBarIcon_exists();
    void themedIcon_unknownName_isNull();
    void pixmap_normal_isDrawnInTheTextColor();
    void pixmap_selected_theSelectionsTextColour();
    void pixmap_disabled_isFainter();
    void pixmap_faintWithColoursOfItsOwn_isSeenThrough();
    void pixmap_scale2_hasTwiceThePixels();
    void pixmap_themeChanged_followsTheNewColors();
    void themedIcon_failureIcons_haveColoursOfTheirOwn_data();
    void themedIcon_failureIcons_haveColoursOfTheirOwn();
    void pixmap_accentColour_isTheAccentOfTheTheme();
    void pixmap_accentColourDisabled_isTheDisabledTextColour();
    void appIcon_eitherTheme_keepsItsOwnColours();
    void appIcon_eachSize_isDrawnAtThatSize();
    void themedIcon_hiddenMark_isTheSameInEitherTheme();
    void onAccentIcon_eitherTheme_isTheButtonsTextColour();
};

void TestIcons::themedIcon_everyToolBarIcon_exists_data()
{
    QTest::addColumn<QString>("name");
    for (const char* name :
         {"back", "forward", "up", "refresh", "play", "pause", "star", "chevrons-right",
          "folder-tree", "pin", "drive", "more", "search", "find-previous", "find-next",
          // The modes' buttons (docs/milestones/M32.5-interface-structure.md,
          // 實作時的決定 2).
          "thumbnail-mode", "preview-mode", "reading-mode"}) {
        QTest::newRow(name) << QString::fromLatin1(name);
    }
}

void TestIcons::themedIcon_everyToolBarIcon_exists()
{
    QFETCH(QString, name);
    const QIcon icon = ThemedIcon(name);
    QVERIFY(!icon.isNull());
    QCOMPARE(icon.name(), name);
    // Something is drawn.
    QVERIFY(!SolidColors(icon.pixmap(kLargeSize)).isEmpty());
}

void TestIcons::themedIcon_unknownName_isNull()
{
    QTest::ignoreMessage(QtWarningMsg, QRegularExpression(QStringLiteral("no-such-icon")));
    QVERIFY(ThemedIcon(QStringLiteral("no-such-icon")).isNull());
}

void TestIcons::pixmap_normal_isDrawnInTheTextColor()
{
    ApplyTheme(ThemePreference::Dark);
    const QIcon icon = ThemedIcon(QStringLiteral("back"));
    for (const QIcon::Mode mode : {QIcon::Normal, QIcon::Active}) {
        const QList<QRgb> colors = SolidColors(icon.pixmap(kLargeSize, mode));
        QCOMPARE(colors, QList<QRgb>{DarkTheme().text.rgba()});
    }
}

void TestIcons::pixmap_selected_theSelectionsTextColour()
{
    // On a list's selection (a tree's item chosen): the dark theme's accent
    // takes the highlighted text, white; the light theme's light gray its
    // dark text (docs/milestones/M30-startup-history.md, M30-04).
    const QIcon icon = ThemedIcon(QStringLiteral("back"));
    ApplyTheme(ThemePreference::Dark);
    QCOMPARE(SolidColors(icon.pixmap(kLargeSize, QIcon::Selected)),
             QList<QRgb>{QApplication::palette().color(QPalette::HighlightedText).rgba()});
    ApplyTheme(ThemePreference::Light);
    QCOMPARE(SolidColors(icon.pixmap(kLargeSize, QIcon::Selected)),
             QList<QRgb>{LightTheme().list_selection_text.rgba()});
    ApplyTheme(ThemePreference::Dark);
}

void TestIcons::pixmap_disabled_isFainter()
{
    ApplyTheme(ThemePreference::Dark);
    const QIcon icon = ThemedIcon(QStringLiteral("back"));
    const QColor disabled = QApplication::palette().color(QPalette::Disabled, QPalette::WindowText);
    QVERIFY(disabled != DarkTheme().text);
    const QList<QRgb> colors = SolidColors(icon.pixmap(kLargeSize, QIcon::Disabled));
    QCOMPARE(colors, QList<QRgb>{disabled.rgba()});
}

void TestIcons::pixmap_faintWithColoursOfItsOwn_isSeenThrough()
{
    // AP-05 (M31.5): an icon of colours of its own (the archive's) drawn
    // faint, a hidden archive in the folder tree, was drawn as it is: those
    // colours are seen through, as the others are fainter.
    const QImage normal = ThemedIcon(QStringLiteral("archive")).pixmap(kLargeSize).toImage();
    const QImage faint = FaintThemedIcon(QStringLiteral("archive")).pixmap(kLargeSize).toImage();
    const QPoint box(normal.width() / 4, normal.height() / 2);  // in the box
    QCOMPARE(qAlpha(normal.pixel(box)), 255);
    QVERIFY2(qAlpha(faint.pixel(box)) < 160, qPrintable(QString::number(qAlpha(faint.pixel(box)))));
}

void TestIcons::pixmap_scale2_hasTwiceThePixels()
{
    // Drawn for the physical pixels of high-resolution screens, not enlarged.
    const QPixmap pixmap = ThemedIcon(QStringLiteral("up")).pixmap(QSize(16, 16), 2.0);
    QCOMPARE(pixmap.size(), QSize(32, 32));
    QCOMPARE(pixmap.devicePixelRatio(), 2.0);
}

void TestIcons::pixmap_themeChanged_followsTheNewColors()
{
    ApplyTheme(ThemePreference::Dark);
    const QIcon icon = ThemedIcon(QStringLiteral("refresh"));
    QCOMPARE(SolidColors(icon.pixmap(kLargeSize)), QList<QRgb>{DarkTheme().text.rgba()});

    // The same icon, without being created again.
    ApplyTheme(ThemePreference::Light);
    QCOMPARE(SolidColors(icon.pixmap(kLargeSize)), QList<QRgb>{LightTheme().text.rgba()});
    ApplyTheme(ThemePreference::Dark);
}

void TestIcons::themedIcon_failureIcons_haveColoursOfTheirOwn_data()
{
    // In both themes, not the text colour: VS Code's error colour for an
    // error; its warning colour for what is not supported (docs/milestones/
    // M17-rar-7z.md, M17-02), so that the two are told apart.
    QTest::addColumn<QString>("name");
    QTest::addColumn<QColor>("colour");
    QTest::newRow("error") << QStringLiteral("image-error") << QColor(0xF8, 0x51, 0x49);
    QTest::newRow("unsupported") << QStringLiteral("unsupported") << QColor(0xBF, 0x88, 0x03);
}

void TestIcons::themedIcon_failureIcons_haveColoursOfTheirOwn()
{
    QFETCH(QString, name);
    QFETCH(QColor, colour);
    const QIcon icon = ThemedIcon(name);
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        QCOMPARE(SolidColors(icon.pixmap(kLargeSize)), QList<QRgb>{colour.rgba()});
    }
    ApplyTheme(ThemePreference::Dark);
}

void TestIcons::pixmap_accentColour_isTheAccentOfTheTheme()
{
    // What an SVG draws as accentColor (the filled star of a bookmark, M18):
    // the accent of the theme, followed without the icon made again.
    ApplyTheme(ThemePreference::Dark);
    const QIcon icon = ThemedIcon(QStringLiteral("star-filled"));
    QVERIFY(AllNear(SolidColors(icon.pixmap(kLargeSize)), DarkTheme().accent));
    ApplyTheme(ThemePreference::Light);
    QVERIFY(AllNear(SolidColors(icon.pixmap(kLargeSize)), LightTheme().accent));
    ApplyTheme(ThemePreference::Dark);
}

void TestIcons::pixmap_accentColourDisabled_isTheDisabledTextColour()
{
    ApplyTheme(ThemePreference::Dark);
    const QColor disabled = QApplication::palette().color(QPalette::Disabled, QPalette::WindowText);
    const QIcon icon = ThemedIcon(QStringLiteral("star-filled"));
    QVERIFY(AllNear(SolidColors(icon.pixmap(kLargeSize, QIcon::Disabled)), disabled));
}

void TestIcons::appIcon_eitherTheme_keepsItsOwnColours()
{
    // The program's icon (docs/milestones/M20-packaging-release.md, 程式的圖示):
    // a white つ on a red tile, whatever the theme.
    const QIcon icon = AppIcon();
    QVERIFY(!icon.isNull());
    QList<QImage> images;
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        images.append(icon.pixmap(kLargeSize).toImage());
    }
    ApplyTheme(ThemePreference::Dark);
    QCOMPARE(images[0], images[1]);
    const QColor tile = images[0].pixelColor(6, 32);  // left of the つ, halfway down
    QVERIFY2(tile.red() > 180 && tile.green() < 110 && tile.blue() < 80, qPrintable(tile.name()));
    QCOMPARE(images[0].pixelColor(38, 20), QColor(Qt::white));  // the top of its curve
}

void TestIcons::appIcon_eachSize_isDrawnAtThatSize()
{
    // Drawn for the size asked (the window's small and large icons), not
    // scaled from one picture.
    for (const int side : {16, 20, 32, 48, 256}) {
        const QImage image = AppIcon().pixmap(QSize(side, side)).toImage();
        QCOMPARE(image.size(), QSize(side, side));
        QCOMPARE(qAlpha(image.pixel(side / 2, side / 4)), 255);  // covered: the tile
    }
}

// The mark of a hidden item on a cover (docs/milestones/
// M29-search-covers-sort.md, 設計重點 6): colours of its own, which show on
// any cover, not the theme's.
void TestIcons::onAccentIcon_eitherTheme_isTheButtonsTextColour()
{
    // On a primary button (docs/milestones/M30-startup-history.md, 設計重點
    // 2.5): as its text, white on the accent in the dark theme, dark blue on
    // the light theme's light blue (M30-04).
    for (const ThemePreference theme : {ThemePreference::Dark, ThemePreference::Light}) {
        ApplyTheme(theme);
        const ThemeColors& colors = theme == ThemePreference::Dark ? DarkTheme() : LightTheme();
        const QIcon icon = OnAccentThemedIcon(QStringLiteral("folder"));
        for (const QIcon::Mode mode : {QIcon::Normal, QIcon::Active, QIcon::Selected}) {
            QVERIFY(
                AllNear(SolidColors(icon.pixmap(kLargeSize, mode)), colors.primary_button_text));
        }
        // Disabled, as the others.
        const QColor disabled =
            QApplication::palette().color(QPalette::Disabled, QPalette::WindowText);
        QVERIFY(AllNear(SolidColors(icon.pixmap(kLargeSize, QIcon::Disabled)), disabled));
    }
    ApplyTheme(ThemePreference::Dark);
}

void TestIcons::themedIcon_hiddenMark_isTheSameInEitherTheme()
{
    const QIcon icon = ThemedIcon(QStringLiteral("hidden"));
    QVERIFY(!icon.isNull());
    ApplyTheme(ThemePreference::Dark);
    const QImage dark = icon.pixmap(kLargeSize).toImage();
    ApplyTheme(ThemePreference::Light);
    const QImage light = icon.pixmap(kLargeSize).toImage();
    ApplyTheme(ThemePreference::Dark);
    QCOMPARE(dark, light);
    QVERIFY(SolidColors(icon.pixmap(kLargeSize)).size() >= 2);  // the disc and the eye
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestIcons)
#include "test_Icons.moc"
