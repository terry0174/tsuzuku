#include <QKeyEvent>
#include <QLineEdit>
#include <QSignalSpy>
#include <QTest>
#include <QVBoxLayout>

#include "ui/CategoryList.h"

namespace tsuzuku {

namespace {

constexpr int kTimeoutMs = 5000;

// A window with the list and a field beside it (the keys of the list work
// from anywhere in its window).
struct Window {
    QWidget widget;
    CategoryList* list = nullptr;
    QLineEdit* field = nullptr;

    Window()
    {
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
    void rows_listNotTallEnough_shorterSoEveryCategoryShows();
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestCategoryList)
#include "test_CategoryList.moc"
