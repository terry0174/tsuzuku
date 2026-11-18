#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QTest>

#include "ui/GoToPageDialog.h"

namespace tsuzuku {

class TestGoToPageDialog : public QObject {
    Q_OBJECT

private slots:
    void construct_pageAndCount_giveTheRangeAndThePageShownSelected();
    void construct_pageOutOfRange_isTheNearestPage();
    void enter_typedPage_goesThere();
    void escape_goesNowhere();

private:
    static QSpinBox* SpinBox(GoToPageDialog& dialog)
    {
        return dialog.findChild<QSpinBox*>(QStringLiteral("pageSpinBox"));
    }
};

void TestGoToPageDialog::construct_pageAndCount_giveTheRangeAndThePageShownSelected()
{
    GoToPageDialog dialog(12, 180);
    QCOMPARE(dialog.windowTitle(), QStringLiteral("Go to Page"));
    QCOMPARE(dialog.findChild<QLabel*>(QStringLiteral("pageLabel"))->text(),
             QStringLiteral("Page (1–180):"));
    const QSpinBox* spin_box = SpinBox(dialog);
    QCOMPARE(spin_box->minimum(), 1);
    QCOMPARE(spin_box->maximum(), 180);
    QCOMPARE(spin_box->value(), 12);
    QCOMPARE(dialog.GetPage(), 12);
    const QLineEdit* field = spin_box->findChild<QLineEdit*>();
    QCOMPARE(field->selectedText(), QStringLiteral("12"));  // typing replaces it
}

void TestGoToPageDialog::construct_pageOutOfRange_isTheNearestPage()
{
    GoToPageDialog dialog(500, 180);
    QCOMPARE(dialog.GetPage(), 180);
}

void TestGoToPageDialog::enter_typedPage_goesThere()
{
    GoToPageDialog dialog(12, 180);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QSpinBox* spin_box = SpinBox(dialog);
    QTest::keyClicks(spin_box, QStringLiteral("95"));
    QTest::keyClick(spin_box, Qt::Key_Return);
    QCOMPARE(dialog.result(), int(QDialog::Accepted));
    QCOMPARE(dialog.GetPage(), 95);
}

void TestGoToPageDialog::escape_goesNowhere()
{
    GoToPageDialog dialog(12, 180);
    dialog.show();
    QVERIFY(QTest::qWaitForWindowActive(&dialog));
    QTest::keyClick(SpinBox(dialog), Qt::Key_Escape);
    QCOMPARE(dialog.result(), int(QDialog::Rejected));
    QVERIFY(!dialog.isVisible());
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestGoToPageDialog)
#include "test_GoToPageDialog.moc"
