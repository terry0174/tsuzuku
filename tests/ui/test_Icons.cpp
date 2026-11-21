#include <QApplication>
#include <QIcon>
#include <QImage>
#include <QPalette>
#include <QPixmap>
#include <QRegularExpression>
#include <QTest>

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

}  // namespace

class TestIcons : public QObject {
    Q_OBJECT

private slots:
    void themedIcon_everyToolBarIcon_exists_data();
    void themedIcon_everyToolBarIcon_exists();
    void themedIcon_unknownName_isNull();
    void pixmap_normal_isDrawnInTheTextColor();
    void pixmap_disabled_isFainter();
    void pixmap_scale2_hasTwiceThePixels();
    void pixmap_themeChanged_followsTheNewColors();
};

void TestIcons::themedIcon_everyToolBarIcon_exists_data()
{
    QTest::addColumn<QString>("name");
    for (const char* name : {"back", "forward", "up", "refresh", "play", "pause"}) {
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

void TestIcons::pixmap_disabled_isFainter()
{
    ApplyTheme(ThemePreference::Dark);
    const QIcon icon = ThemedIcon(QStringLiteral("back"));
    const QColor disabled = QApplication::palette().color(QPalette::Disabled, QPalette::WindowText);
    QVERIFY(disabled != DarkTheme().text);
    const QList<QRgb> colors = SolidColors(icon.pixmap(kLargeSize, QIcon::Disabled));
    QCOMPARE(colors, QList<QRgb>{disabled.rgba()});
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestIcons)
#include "test_Icons.moc"
