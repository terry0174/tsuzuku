#include <QApplication>
#include <QScopeGuard>
#include <QTest>
#include <QWidget>

#include "ui/Appearance.h"

namespace tsuzuku {

class TestAppearance : public QObject {
    Q_OBJECT

private slots:
    // First: the system's font is kept from the first call.
    void applyFontSize_zeroWithoutChange_keepsTheFontsOfClasses();
    void applyFontSize_size_changesTheWholeProgram();
    void applyFontSize_zero_restoresTheSystemSize();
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

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestAppearance)
#include "test_Appearance.moc"
