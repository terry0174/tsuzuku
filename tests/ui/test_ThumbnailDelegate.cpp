#include <QApplication>
#include <QFontMetrics>
#include <QImage>
#include <QPainter>
#include <QStandardItemModel>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QTest>

#include "ui/Appearance.h"
#include "ui/Theme.h"
#include "ui/ThumbnailDelegate.h"

namespace tsuzuku {

namespace {

constexpr int kThumbnailSize = 64;

const ThemeColors& ThemeByName(const QByteArray& name)
{
    return name == "dark" ? DarkTheme() : LightTheme();
}

}  // namespace

class TestThumbnailDelegate : public QObject {
    Q_OBJECT

private slots:
    void colorsFor_state_followsVsCodeLists_data();
    void colorsFor_state_followsVsCodeLists();
    void paint_selectedWithFocus_drawsRoundedBoxWithOutline();
    void paint_selectedElsewhere_drawsBoxWithoutOutline();
    void paint_hovered_drawsHoverBox();
    void paint_normal_drawsNoBox();

private:
    // One cell drawn over the content colour.
    QImage PaintCell(QStyle::State state) const;
};

QImage TestThumbnailDelegate::PaintCell(QStyle::State state) const
{
    QStandardItemModel model;
    model.appendRow(new QStandardItem(QStringLiteral("name")));
    ThumbnailDelegate delegate;
    delegate.SetThumbnailSize(kThumbnailSize);

    QStyleOptionViewItem option;
    option.font = QApplication::font();
    option.fontMetrics = QFontMetrics(option.font);
    option.palette = QApplication::palette();
    option.state = state | QStyle::State_Enabled | QStyle::State_Active;
    const QSize cell = ThumbnailDelegate::ComputeLayout(kThumbnailSize, option.fontMetrics).cell;
    option.rect = QRect(QPoint(0, 0), cell);

    QImage image(cell, QImage::Format_ARGB32_Premultiplied);
    image.fill(CurrentTheme().content);
    QPainter painter(&image);
    delegate.paint(&painter, option, model.index(0, 0));
    painter.end();
    return image;
}

void TestThumbnailDelegate::colorsFor_state_followsVsCodeLists_data()
{
    QTest::addColumn<QByteArray>("theme");
    QTest::addColumn<int>("state");
    QTest::addColumn<QColor>("background");
    QTest::addColumn<QColor>("outline");
    QTest::addColumn<QColor>("text");

    const int enabled = QStyle::State_Enabled;
    const int selected = enabled | QStyle::State_Selected;
    const int focus = enabled | QStyle::State_HasFocus;
    const int hover = enabled | QStyle::State_MouseOver;
    for (const QByteArray& name : {QByteArray("dark"), QByteArray("light")}) {
        const ThemeColors& c = ThemeByName(name);
        const auto row = [&name](const char* what) -> QTestData& {
            return QTest::newRow(qPrintable(
                QStringLiteral("%1: %2").arg(QString::fromLatin1(name), QLatin1String(what))));
        };
        row("normal") << name << enabled << QColor() << QColor() << c.text;
        row("hovered") << name << hover << c.list_hover << QColor() << c.text;
        // The list has the focus: the selection colour and the accent outline.
        row("selected") << name << (selected | focus) << c.list_selection << c.accent
                        << c.list_selection_text;
        row("selected and hovered") << name << (selected | focus | hover) << c.list_selection
                                    << c.accent << c.list_selection_text;
        // The focus is elsewhere (the location field, another window): grey.
        row("selected elsewhere") << name << selected << c.list_inactive_selection << QColor()
                                  << c.list_inactive_selection_text;
        // The current item without a selection still shows where the focus is.
        row("current, not selected") << name << focus << QColor() << c.accent << c.text;
        // A disabled list dims the names, as the style did.
        row("disabled") << name << 0 << QColor() << QColor()
                        << BlendOver(c.text_disabled, c.content);
    }
}

void TestThumbnailDelegate::colorsFor_state_followsVsCodeLists()
{
    QFETCH(QByteArray, theme);
    QFETCH(int, state);
    QFETCH(QColor, background);
    QFETCH(QColor, outline);
    QFETCH(QColor, text);
    const ThumbnailDelegate::CellColors colors =
        ThumbnailDelegate::ColorsFor(QStyle::State(state), ThemeByName(theme));
    QCOMPARE(colors.background, background);
    QCOMPARE(colors.outline, outline);
    QCOMPARE(colors.text, text);
}

void TestThumbnailDelegate::paint_selectedWithFocus_drawsRoundedBoxWithOutline()
{
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    const QImage image = PaintCell(QStyle::State_Selected | QStyle::State_HasFocus);
    const int middle = image.width() / 2;

    // A gap of 2 pixels around the box, so that neighbouring cells do not touch.
    QCOMPARE(image.pixelColor(middle, 1), colors.content);
    QCOMPARE(image.pixelColor(1, image.height() / 2), colors.content);
    // A 1-pixel outline, then the selection colour.
    QCOMPARE(image.pixelColor(middle, 2), colors.accent);
    QCOMPARE(image.pixelColor(middle, 4), colors.list_selection);
    QCOMPARE(image.pixelColor(middle, image.height() - 3), colors.accent);
    // Rounded: the very corner of the box is not filled.
    QCOMPARE(image.pixelColor(2, 2), colors.content);
}

void TestThumbnailDelegate::paint_selectedElsewhere_drawsBoxWithoutOutline()
{
    ApplyTheme(ThemePreference::Light);
    const ThemeColors& colors = LightTheme();
    const QImage image = PaintCell(QStyle::State_Selected);
    const int middle = image.width() / 2;

    QCOMPARE(image.pixelColor(middle, 1), colors.content);
    QCOMPARE(image.pixelColor(middle, 2), colors.list_inactive_selection);
    QCOMPARE(image.pixelColor(middle, 4), colors.list_inactive_selection);
}

void TestThumbnailDelegate::paint_hovered_drawsHoverBox()
{
    ApplyTheme(ThemePreference::Dark);
    const ThemeColors& colors = DarkTheme();
    const QImage image = PaintCell(QStyle::State_MouseOver);
    const int middle = image.width() / 2;

    QCOMPARE(image.pixelColor(middle, 1), colors.content);
    QCOMPARE(image.pixelColor(middle, 2), colors.list_hover);
    QCOMPARE(image.pixelColor(middle, 4), colors.list_hover);
}

void TestThumbnailDelegate::paint_normal_drawsNoBox()
{
    ApplyTheme(ThemePreference::Dark);
    const QImage image = PaintCell(QStyle::State_None);
    QCOMPARE(image.pixelColor(image.width() / 2, 4), DarkTheme().content);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestThumbnailDelegate)
#include "test_ThumbnailDelegate.moc"
