#include <QAction>
#include <QApplication>
#include <QImage>
#include <QMenu>
#include <QScopeGuard>
#include <QTest>

#include <cstdlib>

#include "core/ThemePreference.h"
#include "ui/Appearance.h"
#include "ui/MenuSection.h"
#include "ui/Theme.h"

namespace tsuzuku {

namespace {

// The title a MenuSection made for menu.
QWidget* TitleIn(const QMenu& menu)
{
    return menu.findChild<QWidget*>(QStringLiteral("menuSectionTitle"), Qt::FindDirectChildrenOnly);
}

// The leftmost column of area with text on it (much lighter than the dark
// theme's menu), leaving out the row skipped (the line through a title).
int TextLeft(const QImage& image, const QRect& area, int skipped = -1)
{
    const int background = CurrentTheme().menu_background.lightness();
    for (int x = area.left(); x <= area.right(); ++x) {
        for (int y = area.top(); y <= area.bottom(); ++y) {
            if (y != skipped && image.pixelColor(x, y).lightness() - background > 40) {
                return x;
            }
        }
    }
    return -1;
}

}  // namespace

class TestMenuSection : public QObject {
    Q_OBJECT

private slots:
    void cleanup();
    void addAction_twoMenus_aSeparatorWithATitleInEach();
    void keys_upAndDown_passOverTheTitle();
    void mouse_overTheTitle_theMenusEvents();
    void paint_eachFontSize_titleInLineWithTheItemsText();
    void paint_systemFont_theSeparatorOnEitherSide();
};

void TestMenuSection::cleanup()
{
    ApplyFontSize(0);
}

void TestMenuSection::addAction_twoMenus_aSeparatorWithATitleInEach()
{
    // As QMenu::addSection(): a separator with text, as the lists of a
    // menu's items show it. The View menu's display mode and the toolbar's
    // have the same actions: a title in each.
    QMenu first;
    QMenu second;
    auto* section = new MenuSection(QStringLiteral("Title"), &first);
    first.addAction(section);
    second.addAction(section);
    QVERIFY(section->isSeparator());
    QCOMPARE(section->text(), QStringLiteral("Title"));
    QWidget* in_first = TitleIn(first);
    QWidget* in_second = TitleIn(second);
    QVERIFY(in_first != nullptr);
    QVERIFY(in_second != nullptr);
    QVERIFY(in_first != in_second);
    QCOMPARE(in_first->accessibleName(), QStringLiteral("Title"));
}

void TestMenuSection::keys_upAndDown_passOverTheTitle()
{
    QMenu menu;
    QAction* before = menu.addAction(QStringLiteral("Before"));
    menu.addAction(new MenuSection(QStringLiteral("Title"), &menu));
    QAction* after = menu.addAction(QStringLiteral("After"));
    menu.popup(QPoint(100, 100));
    QTRY_VERIFY(menu.isVisible());
    const auto close = qScopeGuard([&menu] { menu.close(); });
    menu.setActiveAction(before);
    QTest::keyClick(&menu, Qt::Key_Down);
    QCOMPARE(menu.activeAction(), after);
    QTest::keyClick(&menu, Qt::Key_Up);
    QCOMPARE(menu.activeAction(), before);
}

void TestMenuSection::mouse_overTheTitle_theMenusEvents()
{
    // Over the title, the menu has the mouse, as over a separator.
    QMenu menu;
    menu.addAction(QStringLiteral("Before"));
    auto* section = new MenuSection(QStringLiteral("Title"), &menu);
    menu.addAction(section);
    menu.ensurePolished();
    menu.adjustSize();
    QWidget* title = TitleIn(menu);
    QVERIFY(title != nullptr);
    const QPoint center = menu.actionGeometry(section).center();
    QVERIFY(!title->isHidden());
    QVERIFY(title->geometry().contains(center));
    QVERIFY(title->testAttribute(Qt::WA_TransparentForMouseEvents));
    QCOMPARE(menu.childAt(center), nullptr);
}

void TestMenuSection::paint_eachFontSize_titleInLineWithTheItemsText()
{
    // The display mode's menu (圖 4): the title where the items have their
    // text, after the room for check marks, in a row as high as theirs; at
    // the system's size and larger (the theme's paddings grow with it).
    ApplyTheme(ThemePreference::Dark);
    const int system = qRound(QApplication::font().pointSizeF());
    for (const int size : {0, system * 3}) {
        ApplyFontSize(size);
        QMenu menu;
        QAction* item = menu.addAction(QStringLiteral("Title"));
        item->setCheckable(true);
        auto* section = new MenuSection(QStringLiteral("Title"), &menu);
        menu.addAction(section);
        menu.addAction(QStringLiteral("After"));  // a separator at the end is left out
        menu.ensurePolished();
        menu.adjustSize();
        QVERIFY(TitleIn(menu) != nullptr);  // drawn as a title, not an item
        const QImage image = menu.grab().toImage();
        const QRect item_row = menu.actionGeometry(item);
        const QRect title_row = menu.actionGeometry(section);
        QCOMPARE(title_row.height(), item_row.height());
        const int line = title_row.top() + title_row.height() / 2;
        const int item_text = TextLeft(image, item_row);
        const int title_text = TextLeft(image, title_row, line);
        QVERIFY2(item_text > item_row.left(), qPrintable(QString::number(item_text)));
        // The same letter: one pixel either way, for the colours' smoothing.
        QVERIFY2(std::abs(title_text - item_text) <= 1,
                 qPrintable(QStringLiteral("size %1: item %2, title %3")
                                .arg(size)
                                .arg(item_text)
                                .arg(title_text)));
    }
}

void TestMenuSection::paint_systemFont_theSeparatorOnEitherSide()
{
    // "-- Title -----": the theme's separator (1 pixel) from the menu's edge
    // to before the title, and after it to the other edge.
    ApplyTheme(ThemePreference::Dark);
    QMenu menu;
    menu.addAction(QStringLiteral("Before"))->setCheckable(true);
    auto* section = new MenuSection(QStringLiteral("Title"), &menu);
    menu.addAction(section);
    menu.addAction(QStringLiteral("After"));
    menu.ensurePolished();
    menu.adjustSize();
    const QImage image = menu.grab().toImage();
    const QRect row = menu.actionGeometry(section);
    const int line = row.top() + row.height() / 2;
    const QRgb separator = CurrentTheme().menu_separator.rgb();
    const QRgb background = CurrentTheme().menu_background.rgb();
    const int text = TextLeft(image, row, line);
    QVERIFY(text > row.left() + 2);
    QCOMPARE(image.pixel(row.left(), line), separator);
    QCOMPARE(image.pixel(row.right(), line), separator);
    QVERIFY(image.pixel(text - 1, line) != separator);  // apart from the title
    QCOMPARE(image.pixel(row.left(), line - 1), background);
    QCOMPARE(image.pixel(row.left(), line + 1), background);
    QCOMPARE(image.pixel(row.right(), line - 1), background);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestMenuSection)
#include "test_MenuSection.moc"
