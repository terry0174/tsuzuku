#include <QImage>
#include <QKeyEvent>
#include <QLineEdit>
#include <QPalette>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTest>
#include <QVBoxLayout>

#include "core/ThemePreference.h"
#include "ui/Appearance.h"
#include "ui/CategoryList.h"
#include "ui/Theme.h"

// Qt's switch for the letters (Alt+G): on by default but on Apple's systems,
// where Qt has none (qkeysequence.cpp, Qt 6.12.1). Not in Qt's headers:
// declared as its documentation says.
QT_BEGIN_NAMESPACE
Q_GUI_EXPORT void qt_set_sequence_auto_mnemonic(bool b);
QT_END_NAMESPACE

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 5000;

const QColor kBeneath(0x12, 0x34, 0x56);

// The categories with their letters while the guard lasts, as on Windows
// and Linux, also on macOS (M32.5-06, as the menus' M31.5-02): Qt's own
// default there is none, the list then making no keys of them. On before
// the list is made, back to Qt's default after.
[[nodiscard]] auto LettersOn()
{
    qt_set_sequence_auto_mnemonic(true);
    return qScopeGuard([] {
#ifdef Q_OS_APPLE
        qt_set_sequence_auto_mnemonic(false);
#else
        qt_set_sequence_auto_mnemonic(true);
#endif
    });
}

// A window with the list and a field beside it (the keys of the list work
// from anywhere in its window).
struct Window {
    QWidget widget;
    CategoryList* list = nullptr;
    QLineEdit* field = nullptr;

    Window()
    {
        // What the list is on: a colour of its own, standing for the
        // settings' sidebar.
        QPalette palette = widget.palette();
        palette.setColor(QPalette::Window, kBeneath);
        widget.setPalette(palette);
        widget.setAutoFillBackground(true);
        auto* layout = new QVBoxLayout(&widget);
        list = new CategoryList(&widget);
        field = new QLineEdit(&widget);
        layout->addWidget(list);
        layout->addWidget(field);
        list->AddCategory(QStringLiteral("&General"));
        list->AddCategory(QStringLiteral("&Thumbnail Mode"));
        list->AddCategory(QStringLiteral("&Mouse"));
        list->AddSeparator();
        list->AddCategory(QStringLiteral("Performa&nce"));
        list->AddCategory(QStringLiteral("&Diagnostics"));
    }

    // The colour drawn at point of the list's viewport.
    QColor At(QPoint point)
    {
        const QImage image = widget.grab().toImage();
        return image.pixelColor(list->viewport()->mapTo(&widget, point));
    }
};

}  // namespace

class TestCategoryList : public QObject {
    Q_OBJECT

private slots:
    void addCategory_names_inOrderTheSeparatorNoCategory();
    void construct_first_current();
    void click_aCategory_currentAndTold();
    void click_theSeparator_staysWhereItWas();
    void arrows_overTheSeparator_skipIt();
    void altAndItsLetter_fromAnywhereInTheWindow_goesToTheCategory();
    void nextAndPrevious_atTheEnds_goRound();
    void ctrlPageKeys_leftToTheWindow();
    void sizeHint_widestName_wholeAlsoInALargerFont();
    void sizeHint_widthAtLeast_noNarrowerThanIt();
    void rows_listNotTallEnough_shorterSoEveryCategoryShows();
    void paint_currentCategory_aSoftFillWithAnAccentBar();
    void paint_otherCategories_whatIsBeneathShows();
    void paint_separator_aLineInTheFieldsBorderColour();
    void paint_keysInTheList_theCategoryFramedInTheAccent();
};

void TestCategoryList::addCategory_names_inOrderTheSeparatorNoCategory()
{
    // docs/milestones/M32.5-interface-structure.md, 實作時的決定 1.
    Window window;
    QCOMPARE(window.list->CategoryCount(), 5);
    QStringList names;
    for (int i = 0; i < window.list->CategoryCount(); ++i) {
        names << window.list->CategoryName(i);
    }
    QCOMPARE(names, (QStringList{QStringLiteral("&General"), QStringLiteral("&Thumbnail Mode"),
                                 QStringLiteral("&Mouse"), QStringLiteral("Performa&nce"),
                                 QStringLiteral("&Diagnostics")}));
    QCOMPARE(window.list->count(), 6);  // the separator a row of the list
}

void TestCategoryList::construct_first_current()
{
    Window window;
    QCOMPARE(window.list->CurrentCategory(), 0);
}

void TestCategoryList::click_aCategory_currentAndTold()
{
    Window window;
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    QSignalSpy changed(window.list, &CategoryList::CategoryChanged);
    const QRect diagnostics = window.list->visualItemRect(window.list->item(5));
    QTest::mouseClick(window.list->viewport(), Qt::LeftButton, {}, diagnostics.center());
    QCOMPARE(window.list->CurrentCategory(), 4);
    QCOMPARE(changed.count(), 1);
    QCOMPARE(changed.first().first().toInt(), 4);
}

void TestCategoryList::click_theSeparator_staysWhereItWas()
{
    Window window;
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    window.list->SetCurrentCategory(1);
    const QRect separator = window.list->visualItemRect(window.list->item(3));
    QTest::mouseClick(window.list->viewport(), Qt::LeftButton, {}, separator.center());
    QCOMPARE(window.list->CurrentCategory(), 1);
}

void TestCategoryList::arrows_overTheSeparator_skipIt()
{
    Window window;
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    window.list->setFocus();
    window.list->SetCurrentCategory(2);  // the mouse, above the separator
    QTest::keyClick(window.list, Qt::Key_Down);
    QCOMPARE(window.list->CurrentCategory(), 3);
    QTest::keyClick(window.list, Qt::Key_Up);
    QCOMPARE(window.list->CurrentCategory(), 2);
}

void TestCategoryList::altAndItsLetter_fromAnywhereInTheWindow_goesToTheCategory()
{
    // As the tabs' letters (M15): Alt and the letter from any setting.
    const auto letters = LettersOn();
    Window window;
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    window.widget.activateWindow();
    window.field->setFocus();
    QTRY_VERIFY_WITH_TIMEOUT(window.field->hasFocus(), kTimeoutMs);
    QTest::keyClick(window.field, Qt::Key_D, Qt::AltModifier);
    QCOMPARE(window.list->CurrentCategory(), 4);
    QVERIFY(window.list->hasFocus());
    QTest::keyClick(window.list, Qt::Key_N, Qt::AltModifier);
    QCOMPARE(window.list->CurrentCategory(), 3);
}

void TestCategoryList::nextAndPrevious_atTheEnds_goRound()
{
    // As Ctrl+Tab and Ctrl+Shift+Tab with tabs.
    Window window;
    window.list->SetCurrentCategory(4);
    window.list->Next();
    QCOMPARE(window.list->CurrentCategory(), 0);
    window.list->Previous();
    QCOMPARE(window.list->CurrentCategory(), 4);
    window.list->Previous();
    QCOMPARE(window.list->CurrentCategory(), 3);
}

void TestCategoryList::ctrlPageKeys_leftToTheWindow()
{
    // Ctrl+PgUp and Ctrl+PgDown are the window's, for the categories (the
    // settings dialog's, as QTabWidget's): the list does not move a page.
    Window window;
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    window.list->SetCurrentCategory(2);
    for (const Qt::Key key : {Qt::Key_PageUp, Qt::Key_PageDown}) {
        QKeyEvent press(QEvent::KeyPress, key, Qt::ControlModifier);
        QCoreApplication::sendEvent(window.list, &press);
        QVERIFY(!press.isAccepted());
        QCOMPARE(window.list->CurrentCategory(), 2);
    }
}

void TestCategoryList::sizeHint_widestName_wholeAlsoInALargerFont()
{
    Window window;
    const auto widest = [&window] {
        return window.list->fontMetrics().horizontalAdvance(QStringLiteral("Thumbnail Mode"));
    };
    QVERIFY(window.list->sizeHint().width() > widest());
    QFont larger = window.list->font();
    larger.setPointSize(larger.pointSize() * 3);
    window.list->setFont(larger);
    QVERIFY(window.list->sizeHint().width() > widest());
}

void TestCategoryList::sizeHint_widthAtLeast_noNarrowerThanIt()
{
    // What is under the list on the settings' sidebar (Restore All) within
    // it, whatever a language makes of it (docs/milestones/
    // M32.5-interface-structure.md, M32.5-02); wider names still whole.
    Window window;
    const int names = window.list->sizeHint().width();
    window.list->SetWidthAtLeast(names + 50);
    QCOMPARE(window.list->sizeHint().width(), names + 50);
    window.list->SetWidthAtLeast(names / 2);
    QCOMPARE(window.list->sizeHint().width(), names);
    window.list->SetWidthAtLeast(0);
    QCOMPARE(window.list->sizeHint().width(), names);
}

void TestCategoryList::rows_listNotTallEnough_shorterSoEveryCategoryShows()
{
    // Two lines tall; in a list not that tall (the settings dialog as tall as
    // the screen lets it be, at the largest fonts), shorter, so that every
    // category stays in view (docs/milestones/M32.5-interface-structure.md,
    // 實作時的決定 3). No shorter than a line and a quarter: below that, the
    // list scrolls.
    Window window;
    CategoryList* list = window.list;
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    const int line = list->fontMetrics().height();
    const int categories = list->CategoryCount();
    const int separators = list->count() - categories;
    const int frame = 2 * list->frameWidth();
    const auto row_height = [list] {
        return list->visualItemRect(list->item(0)).height();
    };

    list->setFixedHeight(frame + (categories * 2 + separators + 1) * line);  // room to spare
    QTRY_COMPARE_WITH_TIMEOUT(row_height(), 2 * line, kTimeoutMs);

    list->setFixedHeight(frame + categories * line * 3 / 2 + separators * line);
    QTRY_VERIFY_WITH_TIMEOUT(row_height() < 2 * line, kTimeoutMs);
    for (int row = 0; row < list->count(); ++row) {
        QVERIFY2(list->viewport()->rect().contains(list->visualItemRect(list->item(row))),
                 qPrintable(QStringLiteral("row %1").arg(row)));
    }

    list->setFixedHeight(frame + 4 * line);  // too short for every category
    QTRY_COMPARE_WITH_TIMEOUT(row_height(), line * 5 / 4, kTimeoutMs);
}

void TestCategoryList::paint_currentCategory_aSoftFillWithAnAccentBar()
{
    // docs/milestones/M32.5-interface-structure.md, M32.5-02 (the owner's
    // R3): the category shown a soft fill, 4 pixels in from the row's sides
    // and 3 from its top and bottom, with a bar of the accent, 3 pixels wide,
    // at its left; not a block of the selection colour.
    Window window;
    window.widget.resize(300, 400);
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    const QRect row = window.list->visualItemRect(window.list->item(0));
    const ThemeColors& colors = CurrentTheme();
    QCOMPARE(window.At(QPoint(row.left() + 5, row.center().y())), colors.accent);
    // The fill at its right end, away from the name.
    QCOMPARE(window.At(QPoint(row.right() - 8, row.top() + 5)), colors.list_selection);
    QCOMPARE(window.At(QPoint(row.right() - 8, row.bottom() - 5)), colors.list_selection);
    // Outside it, what is beneath.
    QCOMPARE(window.At(QPoint(row.right() - 1, row.center().y())), kBeneath);
    QCOMPARE(window.At(QPoint(row.right() - 8, row.top() + 1)), kBeneath);
}

void TestCategoryList::paint_otherCategories_whatIsBeneathShows()
{
    // M32.5-02: the list on the sidebar, its own background not drawn.
    Window window;
    window.widget.resize(300, 400);
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    const QRect row = window.list->visualItemRect(window.list->item(1));
    QCOMPARE(window.At(QPoint(row.right() - 8, row.top() + 5)), kBeneath);
    QCOMPARE(window.At(QPoint(row.left() + 5, row.center().y())), kBeneath);
    // Below the last category too.
    const QRect last = window.list->visualItemRect(window.list->item(window.list->count() - 1));
    if (last.bottom() + 4 < window.list->viewport()->height()) {
        QCOMPARE(window.At(QPoint(last.center().x(), last.bottom() + 3)), kBeneath);
    }
}

void TestCategoryList::paint_separator_aLineInTheFieldsBorderColour()
{
    // M32.5-02 (R3): a line between the categories above and below it, in
    // the colour of the sidebar's edge (the fields' border); before, the
    // colour between the areas, hard to see on the dark theme's page.
    Window window;
    window.widget.resize(300, 400);
    window.widget.show();
    QVERIFY(QTest::qWaitForWindowExposed(&window.widget));
    const QRect separator = window.list->visualItemRect(window.list->item(3));
    QCOMPARE(window.At(separator.center()), CurrentTheme().input_border);
}

void TestCategoryList::paint_keysInTheList_theCategoryFramedInTheAccent()
{
    // M32.5-02: where the keys are, the category framed in the accent, as
    // the current item of the lists in the light theme (M30-04); in the dark
    // theme once the keys have moved the focus, as Fusion's frame was.
    const auto restore = qScopeGuard([] { ApplyTheme(ThemePreference::Dark); });
    const auto top_edge = [](Window& window) {
        const QRect row = window.list->visualItemRect(window.list->item(0));
        return window.At(QPoint(row.right() - 12, row.top() + 3));
    };

    ApplyTheme(ThemePreference::Light);
    {
        Window window;
        window.widget.resize(300, 400);
        window.widget.show();
        QVERIFY(QTest::qWaitForWindowActive(&window.widget));
        window.field->setFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(window.field->hasFocus(), kTimeoutMs);
        QCOMPARE(top_edge(window), CurrentTheme().list_selection);  // the keys elsewhere
        window.list->setFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(window.list->hasFocus(), kTimeoutMs);
        QCOMPARE(top_edge(window), CurrentTheme().accent);
    }

    ApplyTheme(ThemePreference::Dark);
    {
        Window window;
        window.widget.resize(300, 400);
        window.widget.show();
        QVERIFY(QTest::qWaitForWindowActive(&window.widget));
        window.list->setFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(window.list->hasFocus(), kTimeoutMs);
        QCOMPARE(top_edge(window), CurrentTheme().list_selection);  // clicked
        window.field->setFocus(Qt::MouseFocusReason);
        QTRY_VERIFY_WITH_TIMEOUT(window.field->hasFocus(), kTimeoutMs);
        QTest::keyClick(window.field, Qt::Key_Tab, Qt::ShiftModifier);
        QTRY_VERIFY_WITH_TIMEOUT(window.list->hasFocus(), kTimeoutMs);
        QCOMPARE(top_edge(window), CurrentTheme().accent);
    }
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestCategoryList)
#include "test_CategoryList.moc"
