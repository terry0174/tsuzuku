#include <QCollator>
#include <QTest>

#include <algorithm>

#include "utils/NaturalSort.h"

namespace tsuzuku {

class TestNaturalSort : public QObject {
    Q_OBJECT

private slots:
    void compare_numbers_compareByValue_data();
    void compare_numbers_compareByValue();
    void compare_identicalNames_returnsZero();
    void compare_leadingZeros_sameValueStillOrdered();
    void compare_fullWidthDigits_compareByValue();
    void compare_fullWidthAndHalfWidth_halfWidthFirst();
    void compare_differentCase_ignoredExceptAsTieBreaker();
    void compare_prefix_shorterFirst();
    void compare_numbersLongerThan64Bits_compareByValue();
    void compare_manyPairs_isAntisymmetric();
    void compare_manyTriples_isTransitive();
    void compare_textAgainstNumbers_sameSideOfEveryNumber();
    void compare_usualNames_onTheSameSideOfTheNumbersAsBefore();
    void sort_mangaNames_naturalOrder();
    void compare_numbersNotByValue_characterByCharacter();
};

namespace {

// Names in many scripts, mixed with numbers; used for consistency checks.
QStringList SampleNames()
{
    return {
        QStringLiteral("1.jpg"),
        QStringLiteral("2.jpg"),
        QStringLiteral("10.jpg"),
        QStringLiteral("001.jpg"),
        QStringLiteral("01.jpg"),
        QStringLiteral("a.jpg"),
        QStringLiteral("A.jpg"),
        QStringLiteral("b2.jpg"),
        QStringLiteral("B10.jpg"),
        QStringLiteral("第1話"),
        QStringLiteral("第2話"),
        QStringLiteral("第10話"),
        QStringLiteral("第１巻"),
        QStringLiteral("第２巻"),
        QStringLiteral("第１０巻"),
        QStringLiteral("第2巻"),
        QStringLiteral("日本語のファイル"),
        QStringLiteral("中文檔名"),
        QStringLiteral("한국어"),
        QStringLiteral("😀 2.jpg"),
        QStringLiteral("😀 10.jpg"),
        QStringLiteral("(1).jpg"),
        QStringLiteral("-1.jpg"),
        QStringLiteral("Vol 2"),
        QStringLiteral("Vol 10"),
        QStringLiteral("vol.2"),
        QStringLiteral(""),
    };
}

// Names whose first character told text from numbers wrongly before M24:
// ranked as a digit (②, ², ½ by ICU), ignored in words (a hyphen or an
// apostrophe by Windows) or ignorable (a zero-width space).
QStringList OddNames()
{
    return {
        QStringLiteral("9.jpg"),      QStringLiteral("12.jpg"),    QStringLiteral("②.jpg"),
        QStringLiteral("²x.jpg"),     QStringLiteral("½.jpg"),     QStringLiteral("-omake.jpg"),
        QStringLiteral("'cover.jpg"), QStringLiteral("cover.jpg"), QStringLiteral("abc.jpg"),
        QStringLiteral("​zz.jpg"),
    };
}

}  // namespace

void TestNaturalSort::compare_numbers_compareByValue_data()
{
    QTest::addColumn<QString>("smaller");
    QTest::addColumn<QString>("larger");
    QTest::newRow("plain") << QStringLiteral("2") << QStringLiteral("10");
    QTest::newRow("file names") << QStringLiteral("2.jpg") << QStringLiteral("10.jpg");
    QTest::newRow("prefix") << QStringLiteral("page2.png") << QStringLiteral("page10.png");
    QTest::newRow("japanese") << QStringLiteral("第2話") << QStringLiteral("第10話");
    QTest::newRow("leading zeros") << QStringLiteral("002") << QStringLiteral("10");
    QTest::newRow("second number") << QStringLiteral("v1 p2") << QStringLiteral("v1 p10");
    QTest::newRow("emoji") << QStringLiteral("😀 2.jpg") << QStringLiteral("😀 10.jpg");
    QTest::newRow("space") << QStringLiteral("Vol 2") << QStringLiteral("Vol 10");
}

void TestNaturalSort::compare_numbers_compareByValue()
{
    QFETCH(QString, smaller);
    QFETCH(QString, larger);
    const NaturalCollator collator;
    QVERIFY(collator.Compare(smaller, larger) < 0);
    QVERIFY(collator.Compare(larger, smaller) > 0);
}

void TestNaturalSort::compare_identicalNames_returnsZero()
{
    const NaturalCollator collator;
    QCOMPARE(collator.Compare(QStringLiteral("第10話.jpg"), QStringLiteral("第10話.jpg")), 0);
    QCOMPARE(collator.Compare(QString(), QString()), 0);
}

void TestNaturalSort::compare_leadingZeros_sameValueStillOrdered()
{
    // 001 and 1 have the same value: they are still ordered, never equal, and
    // the order is the same both ways.
    const NaturalCollator collator;
    const int forward = collator.Compare(QStringLiteral("001.jpg"), QStringLiteral("1.jpg"));
    const int backward = collator.Compare(QStringLiteral("1.jpg"), QStringLiteral("001.jpg"));
    QVERIFY(forward != 0);
    QCOMPARE(forward, -backward);
    // Both come before 2.
    QVERIFY(collator.Compare(QStringLiteral("001.jpg"), QStringLiteral("2.jpg")) < 0);
    QVERIFY(collator.Compare(QStringLiteral("1.jpg"), QStringLiteral("2.jpg")) < 0);
}

void TestNaturalSort::compare_fullWidthDigits_compareByValue()
{
    const NaturalCollator collator;
    QVERIFY(collator.Compare(QStringLiteral("第２巻"), QStringLiteral("第１０巻")) < 0);
    QVERIFY(collator.Compare(QStringLiteral("第２巻"), QStringLiteral("第10巻")) < 0);
    QVERIFY(collator.Compare(QStringLiteral("第１０巻"), QStringLiteral("第3巻")) > 0);
}

void TestNaturalSort::compare_fullWidthAndHalfWidth_halfWidthFirst()
{
    // The same value: the tie is broken by code units, so half-width comes first.
    const NaturalCollator collator;
    QVERIFY(collator.Compare(QStringLiteral("第2巻"), QStringLiteral("第２巻")) < 0);
}

void TestNaturalSort::compare_differentCase_ignoredExceptAsTieBreaker()
{
    const NaturalCollator collator;
    QVERIFY(collator.Compare(QStringLiteral("a.jpg"), QStringLiteral("B.jpg")) < 0);
    QVERIFY(collator.Compare(QStringLiteral("A.jpg"), QStringLiteral("b.jpg")) < 0);
    QVERIFY(collator.Compare(QStringLiteral("File2"), QStringLiteral("file10")) < 0);
    QVERIFY(collator.Compare(QStringLiteral("file2"), QStringLiteral("File10")) < 0);
    // Same letters: ordered, never equal, consistent both ways.
    const int forward = collator.Compare(QStringLiteral("A.jpg"), QStringLiteral("a.jpg"));
    QVERIFY(forward != 0);
    QCOMPARE(forward, -collator.Compare(QStringLiteral("a.jpg"), QStringLiteral("A.jpg")));
}

void TestNaturalSort::compare_prefix_shorterFirst()
{
    const NaturalCollator collator;
    QVERIFY(collator.Compare(QStringLiteral("file"), QStringLiteral("file1")) < 0);
    QVERIFY(collator.Compare(QStringLiteral("1"), QStringLiteral("1a")) < 0);
    QVERIFY(collator.Compare(QString(), QStringLiteral("a")) < 0);
}

void TestNaturalSort::compare_numbersLongerThan64Bits_compareByValue()
{
    const NaturalCollator collator;
    QVERIFY(collator.Compare(QStringLiteral("x99999999999999999999"),
                             QStringLiteral("x100000000000000000000")) < 0);
    QVERIFY(collator.Compare(QStringLiteral("x123456789012345678901"),
                             QStringLiteral("x123456789012345678902")) < 0);
}

void TestNaturalSort::compare_manyPairs_isAntisymmetric()
{
    // A sort needs a consistent order: a < b exactly when b > a, and equal only
    // for identical names. The relative order of different scripts depends on
    // the locale, so it is not checked here.
    const NaturalCollator collator;
    const QStringList names = SampleNames();
    for (const QString& a : names) {
        for (const QString& b : names) {
            const int forward = collator.Compare(a, b);
            const int backward = collator.Compare(b, a);
            QVERIFY2(
                (forward < 0) == (backward > 0) && (forward == 0) == (a == b),
                qPrintable(QStringLiteral("%1 | %2: %3 %4").arg(a, b).arg(forward).arg(backward)));
        }
    }
}

void TestNaturalSort::compare_manyTriples_isTransitive()
{
    // A sort needs a strict weak order: a < b and b < c give a < c
    // (docs/milestones/M24-core-fixes.md: text against a number was decided
    // by the text's first character, against the number's first digit).
    const NaturalCollator collator;
    const QStringList names = SampleNames() + OddNames();
    for (const QString& a : names) {
        for (const QString& b : names) {
            if (collator.Compare(a, b) >= 0) {
                continue;
            }
            for (const QString& c : names) {
                if (collator.Compare(b, c) < 0 && collator.Compare(a, c) >= 0) {
                    QFAIL(qPrintable(QStringLiteral("%1 < %2 < %3, but not %1 < %3").arg(a, b, c)));
                }
            }
        }
    }
}

void TestNaturalSort::compare_textAgainstNumbers_sameSideOfEveryNumber()
{
    // A name starting with text goes before every number or after every
    // number; which side is the locale's (docs/milestones/M24-core-fixes.md).
    const NaturalCollator collator;
    const QStringList numbers{QStringLiteral("0.jpg"),  QStringLiteral("1.jpg"),
                              QStringLiteral("2.jpg"),  QStringLiteral("9.jpg"),
                              QStringLiteral("10.jpg"), QStringLiteral("12.jpg"),
                              QStringLiteral("20.jpg")};
    for (const QString& text : OddNames()) {
        if (text.front().isDigit()) {
            continue;
        }
        const bool before = collator.Compare(text, numbers.first()) < 0;
        for (const QString& number : numbers) {
            QVERIFY2((collator.Compare(text, number) < 0) == before,
                     qPrintable(QStringLiteral("%1 against %2").arg(text, number)));
        }
    }
}

void TestNaturalSort::compare_usualNames_onTheSameSideOfTheNumbersAsBefore()
{
    // What M24 keeps: a name of usual text goes on the side of the numbers
    // that its first character went to before, against the first digit by
    // the same rules. Which side that is, is the locale's (in the C locale,
    // [ comes after the digits).
    const NaturalCollator collator;
    QCollator rules;  // NaturalCollator's
    rules.setCaseSensitivity(Qt::CaseInsensitive);
    for (const QString& name :
         {QStringLiteral("(1).jpg"), QStringLiteral("[作者] 作品"), QStringLiteral("_x.jpg"),
          QStringLiteral("a.jpg"), QStringLiteral("cover.jpg"), QStringLiteral("あ.jpg")}) {
        const bool before = rules.compare(name.left(1), QStringLiteral("0")) < 0;
        QVERIFY2((collator.Compare(name, QStringLiteral("001.jpg")) < 0) == before,
                 qPrintable(name));
    }
}

void TestNaturalSort::sort_mangaNames_naturalOrder()
{
    QStringList names{
        QStringLiteral("第10話"), QStringLiteral("第2話"), QStringLiteral("第1話"),
        QStringLiteral("第11話"), QStringLiteral("第3話"),
    };
    const NaturalCollator collator;
    std::sort(names.begin(), names.end(),
              [&](const QString& a, const QString& b) { return collator.Compare(a, b) < 0; });
    const QStringList expected{
        QStringLiteral("第1話"),  QStringLiteral("第2話"),  QStringLiteral("第3話"),
        QStringLiteral("第10話"), QStringLiteral("第11話"),
    };
    QCOMPARE(names, expected);
}

// viewer.sort.natural off (docs/milestones/M29-search-covers-sort.md, 設計
// 重點 5): digits are text, compared character by character by the rules of
// the system; case is still ignored but for the tie.
void TestNaturalSort::compare_numbersNotByValue_characterByCharacter()
{
    const NaturalCollator collator(false);
    QVERIFY(collator.Compare(u"10.jpg", u"2.jpg") < 0);
    QVERIFY(collator.Compare(u"第10話", u"第2話") < 0);
    QVERIFY(collator.Compare(u"Vol 10", u"Vol 9") < 0);
    QVERIFY(collator.Compare(u"a.jpg", u"B.jpg") < 0);
    QVERIFY(collator.Compare(u"A.jpg", u"a.jpg") != 0);
    QCOMPARE(collator.Compare(u"A.jpg", u"a.jpg"), -collator.Compare(u"a.jpg", u"A.jpg"));
    QCOMPARE(collator.Compare(u"same", u"same"), 0);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestNaturalSort)
#include "test_NaturalSort.moc"
