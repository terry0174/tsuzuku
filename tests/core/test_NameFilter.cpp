#include <QTest>

#include "core/NameFilter.h"

namespace tsuzuku {

// The search of the thumbnail view (docs/milestones/M16.6-thumbnail-search.md,
// 比對).
class TestNameFilter : public QObject {
    Q_OBJECT

private slots:
    void matches_noText_everyName();
    void matches_onlySpaces_everyName();
    void matches_partOfTheName_matches();
    void matches_otherCase_matches();
    void matches_fullWidthOrHalfWidth_same();
    void matches_severalWords_eachInAnyOrder();
    void matches_aWordMissing_noMatch();
    void matches_extension_partOfTheName();
    void matches_ideographicSpace_separatesWords();
    void matchesNormalized_nameNormalizedOnce_sameAsMatches();
};

void TestNameFilter::matches_noText_everyName()
{
    const NameFilter filter;
    QVERIFY(filter.IsEmpty());
    QVERIFY(filter.Matches(QStringLiteral("Vol 10")));
    QVERIFY(filter.Matches(QString()));
    QVERIFY(NameFilter(QString()).IsEmpty());
}

void TestNameFilter::matches_onlySpaces_everyName()
{
    // The spaces at the ends do not count; the ideographic one neither.
    const NameFilter filter(QStringLiteral(" \t　 "));
    QVERIFY(filter.IsEmpty());
    QVERIFY(filter.Matches(QStringLiteral("Vol 10")));
}

void TestNameFilter::matches_partOfTheName_matches()
{
    const NameFilter filter(QStringLiteral("road"));
    QVERIFY(!filter.IsEmpty());
    QVERIFY(filter.Matches(QStringLiteral("star road 01.zip")));
    QVERIFY(filter.Matches(QStringLiteral("road")));
    QVERIFY(!filter.Matches(QStringLiteral("star roa.zip")));
    QVERIFY(NameFilter(QStringLiteral("  road  ")).Matches(QStringLiteral("star road 01.zip")));
}

void TestNameFilter::matches_otherCase_matches()
{
    QVERIFY(NameFilter(QStringLiteral("VOL")).Matches(QStringLiteral("Vol 10")));
    QVERIFY(NameFilter(QStringLiteral("vol")).Matches(QStringLiteral("VOL 2")));
    QVERIFY(NameFilter(QStringLiteral("ünïcödé")).Matches(QStringLiteral("ÜNÏCÖDÉ.bmp")));
}

void TestNameFilter::matches_fullWidthOrHalfWidth_same()
{
    // Digits and Latin letters (docs/milestones/M16.6-thumbnail-search.md,
    // 圖 1: 1 巻 finds 第１巻).
    QVERIFY(NameFilter(QStringLiteral("1巻")).Matches(QStringLiteral("第１巻")));
    QVERIFY(NameFilter(QStringLiteral("１巻")).Matches(QStringLiteral("第1巻")));
    QVERIFY(NameFilter(QStringLiteral("ABC")).Matches(QStringLiteral("ＡＢＣ")));
    QVERIFY(NameFilter(QStringLiteral("ａｂｃ")).Matches(QStringLiteral("ABC.jpg")));
    QVERIFY(NameFilter(QStringLiteral("ＶＯＬ　１０")).Matches(QStringLiteral("Vol 10")));
    // Katakana, the voiced marks of the half-width ones joined.
    QVERIFY(NameFilter(QStringLiteral("カタカナ")).Matches(QStringLiteral("ｶﾀｶﾅ.png")));
    QVERIFY(NameFilter(QStringLiteral("ｶﾀｶﾅ")).Matches(QStringLiteral("カタカナ.png")));
    QVERIFY(NameFilter(QStringLiteral("パンダ")).Matches(QStringLiteral("ﾊﾟﾝﾀﾞ")));
    // Other letters stay apart: hiragana is not katakana.
    QVERIFY(!NameFilter(QStringLiteral("かたかな")).Matches(QStringLiteral("カタカナ.png")));
}

void TestNameFilter::matches_severalWords_eachInAnyOrder()
{
    const NameFilter volume_ten(QStringLiteral("vol 10"));
    QVERIFY(volume_ten.Matches(QStringLiteral("Vol 10")));
    QVERIFY(!volume_ten.Matches(QStringLiteral("Vol 2")));
    QVERIFY(NameFilter(QStringLiteral("10 vol")).Matches(QStringLiteral("Vol 10")));
    QVERIFY(NameFilter(QStringLiteral("star  road")).Matches(QStringLiteral("Road to the Star")));
    // 圖 1: two words, the digit full-width in the names.
    const NameFilter first(QStringLiteral("1 巻"));
    QVERIFY(first.Matches(QStringLiteral("第１巻")));
    QVERIFY(first.Matches(QStringLiteral("第１０巻")));
    QVERIFY(!first.Matches(QStringLiteral("第２巻")));
    QVERIFY(!first.Matches(QStringLiteral("第1話")));
}

void TestNameFilter::matches_aWordMissing_noMatch()
{
    QVERIFY(!NameFilter(QStringLiteral("xyz")).Matches(QStringLiteral("Vol 10")));
    QVERIFY(!NameFilter(QStringLiteral("vol xyz")).Matches(QStringLiteral("Vol 10")));
    QVERIFY(!NameFilter(QStringLiteral("vol")).Matches(QString()));
}

void TestNameFilter::matches_extension_partOfTheName()
{
    const NameFilter zip(QStringLiteral(".zip"));
    QVERIFY(zip.Matches(QStringLiteral("第01卷.zip")));
    QVERIFY(zip.Matches(QStringLiteral("第01卷.ZIP")));
    QVERIFY(!zip.Matches(QStringLiteral("第01卷.cbz")));
}

void TestNameFilter::matches_ideographicSpace_separatesWords()
{
    // As typed with a Chinese or Japanese input method.
    const NameFilter filter(QStringLiteral("第　巻"));
    QVERIFY(filter.Matches(QStringLiteral("第１０巻")));
    QVERIFY(!filter.Matches(QStringLiteral("第1話")));
}

void TestNameFilter::matchesNormalized_nameNormalizedOnce_sameAsMatches()
{
    // The names are normalized once, when listed, and matched as typed.
    QCOMPARE(NameFilter::Normalize(QStringLiteral("第１巻")), QStringLiteral("第1巻"));
    QCOMPARE(NameFilter::Normalize(QStringLiteral("ＶＯＬ 10")), QStringLiteral("vol 10"));
    const NameFilter filter(QStringLiteral("1 巻"));
    for (const QString& name : {QStringLiteral("第１巻"), QStringLiteral("第２巻"),
                                QStringLiteral("第１０巻"), QStringLiteral("Vol 10")}) {
        QCOMPARE(filter.MatchesNormalized(NameFilter::Normalize(name)), filter.Matches(name));
    }
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestNameFilter)
#include "test_NameFilter.moc"
