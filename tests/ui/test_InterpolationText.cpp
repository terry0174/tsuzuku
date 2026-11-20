#include <QSet>
#include <QString>
#include <QTest>

#include "ui/InterpolationText.h"

namespace tsuzuku {

class TestInterpolationText : public QObject {
    Q_OBJECT

private slots:
    void nextInterpolation_goesInTheOrderOfTheMenu();
    void texts_eachInterpolation_hasItsOwn();
    void menuText_withoutItsKey_isTheLabel();
};

void TestInterpolationText::nextInterpolation_goesInTheOrderOfTheMenu()
{
    // docs/milestones/M11-interpolation.md, 圖 1: I goes down the menu, and
    // from its end back to its top.
    QCOMPARE(NextInterpolation(Interpolation::Auto), Interpolation::NearestNeighbor);
    QCOMPARE(NextInterpolation(Interpolation::NearestNeighbor), Interpolation::Bilinear);
    QCOMPARE(NextInterpolation(Interpolation::Bilinear), Interpolation::Bicubic);
    QCOMPARE(NextInterpolation(Interpolation::Bicubic), Interpolation::Lanczos);
    QCOMPARE(NextInterpolation(Interpolation::Lanczos), Interpolation::Auto);
}

void TestInterpolationText::texts_eachInterpolation_hasItsOwn()
{
    QSet<QString> names;
    QSet<QString> labels;
    for (const Interpolation interpolation : kInterpolations) {
        QVERIFY(!InterpolationName(interpolation).isEmpty());
        QVERIFY(!InterpolationLabel(interpolation).isEmpty());
        // The label tells more than the name: how fast and how good.
        QVERIFY(InterpolationLabel(interpolation).startsWith(InterpolationName(interpolation)));
        QVERIFY(InterpolationLabel(interpolation) != InterpolationName(interpolation));
        names.insert(InterpolationName(interpolation));
        labels.insert(InterpolationLabel(interpolation));
    }
    QCOMPARE(names.size(), 5);
    QCOMPARE(labels.size(), 5);
}

void TestInterpolationText::menuText_withoutItsKey_isTheLabel()
{
    // The menu and the settings say the same (選項的標註).
    for (const Interpolation interpolation : kInterpolations) {
        QString menu = InterpolationMenuText(interpolation);
        QVERIFY(menu.contains(QLatin1Char('&')));
        menu.remove(QLatin1Char('&'));
        QCOMPARE(menu, InterpolationLabel(interpolation));
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestInterpolationText)
#include "test_InterpolationText.moc"
