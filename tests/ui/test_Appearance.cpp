#include <QApplication>
#include <QScopeGuard>
#include <QTest>
#include <QWidget>

#include "ui/Appearance.h"

namespace tsuzuku {

class TestAppearance : public QObject {
    Q_OBJECT

private slots:
    void applyFontSize_size_changesTheWholeProgram();
    void applyFontSize_zero_restoresTheSystemSize();
};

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
