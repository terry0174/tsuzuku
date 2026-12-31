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
    void labels_whatItDoesFirst_theAlgorithmInParentheses();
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
        // The label tells more than the name, which is in it.
        QVERIFY(InterpolationLabel(interpolation).contains(InterpolationName(interpolation)));
        QVERIFY(InterpolationLabel(interpolation) != InterpolationName(interpolation));
        names.insert(InterpolationName(interpolation));
        labels.insert(InterpolationLabel(interpolation));
    }
    QCOMPARE(names.size(), 5);
    QCOMPARE(labels.size(), 5);
}

void TestInterpolationText::labels_whatItDoesFirst_theAlgorithmInParentheses()
{
    // docs/milestones/M32.5-interface-structure.md, 待確認問題 6 (R2-U20,
    // R2-U92): the "scaling quality" named by what each does, its algorithm
    // (the image processing term) in parentheses; auto the one advised.
    QCOMPARE(InterpolationLabel(Interpolation::Auto), QStringLiteral("Auto (Recommended)"));
    QCOMPARE(InterpolationLabel(Interpolation::NearestNeighbor),
             QStringLiteral("No Smoothing: Pixels Kept (Nearest Neighbor)"));
    QCOMPARE(InterpolationLabel(Interpolation::Bilinear), QStringLiteral("Fast (Bilinear)"));
    QCOMPARE(InterpolationLabel(Interpolation::Bicubic), QStringLiteral("High Quality (Bicubic)"));
    QCOMPARE(InterpolationLabel(Interpolation::Lanczos),
             QStringLiteral("Highest Quality (Lanczos)"));
    // Their letters in the menu: A, N, F, H, Q.
    QCOMPARE(InterpolationMenuText(Interpolation::Auto), QStringLiteral("&Auto (Recommended)"));
    QCOMPARE(InterpolationMenuText(Interpolation::NearestNeighbor),
             QStringLiteral("&No Smoothing: Pixels Kept (Nearest Neighbor)"));
    QCOMPARE(InterpolationMenuText(Interpolation::Bilinear), QStringLiteral("&Fast (Bilinear)"));
    QCOMPARE(InterpolationMenuText(Interpolation::Bicubic),
             QStringLiteral("&High Quality (Bicubic)"));
    QCOMPARE(InterpolationMenuText(Interpolation::Lanczos),
             QStringLiteral("Highest &Quality (Lanczos)"));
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
