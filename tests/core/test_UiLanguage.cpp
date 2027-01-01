// The interface's language and a new settings file's fallback encoding, from
// the system's languages (docs/milestones/M33-interface-languages.md,
// 設計重點 1、2).

#include <optional>

#include <QScopeGuard>
#include <QTest>

#include "core/UiLanguage.h"

namespace tsuzuku {

class TestUiLanguage : public QObject {
    Q_OBJECT

private slots:
    void systemUiLanguage_preferredLanguages_theFirstAvailable_data();
    void systemUiLanguage_preferredLanguages_theFirstAvailable();
    void systemUiLanguage_aLanguageWithoutTranslation_theNextOrEnglish();
    void effectiveUiLanguage_system_isResolvedOthersStay();
    void effectiveUiLanguage_withoutItsTranslation_isEnglish();
    void effectiveUiLanguage_systemLanguagesForTesting_areUsed();
    void availableUiLanguages_englishFirstThenTheTranslations();
    void fallbackEncodingForSystem_theFirstLanguage_data();
    void fallbackEncodingForSystem_theFirstLanguage();
};

namespace {

const QStringList kAll{QStringLiteral("en"), QStringLiteral("zh-TW"), QStringLiteral("zh-CN")};

}  // namespace

void TestUiLanguage::systemUiLanguage_preferredLanguages_theFirstAvailable_data()
{
    QTest::addColumn<QStringList>("preferred");
    QTest::addColumn<QString>("expected");
    const QString traditional = QStringLiteral("zh-TW");
    const QString simplified = QStringLiteral("zh-CN");
    const QString english = QStringLiteral("en");
    // As QLocale::uiLanguages() gives them: the script, then the country.
    QTest::newRow("Taiwan") << QStringList{QStringLiteral("zh-Hant-TW"), QStringLiteral("zh-TW"),
                                           QStringLiteral("zh-Hant")}
                            << traditional;
    QTest::newRow("zh-TW") << QStringList{QStringLiteral("zh-TW")} << traditional;
    QTest::newRow("Hong Kong") << QStringList{QStringLiteral("zh-HK")} << traditional;
    QTest::newRow("Macao") << QStringList{QStringLiteral("zh-MO")} << traditional;
    QTest::newRow("Traditional script") << QStringList{QStringLiteral("zh-Hant")} << traditional;
    QTest::newRow("underscore") << QStringList{QStringLiteral("zh_TW")} << traditional;
    QTest::newRow("China") << QStringList{QStringLiteral("zh-Hans-CN"), QStringLiteral("zh-CN")}
                           << simplified;
    QTest::newRow("Singapore") << QStringList{QStringLiteral("zh-SG")} << simplified;
    QTest::newRow("Chinese alone") << QStringList{QStringLiteral("zh")} << simplified;
    // The script before the country.
    QTest::newRow("Simplified in Hong Kong")
        << QStringList{QStringLiteral("zh-Hans-HK")} << simplified;
    QTest::newRow("English") << QStringList{QStringLiteral("en-US")} << english;
    QTest::newRow("English first")
        << QStringList{QStringLiteral("en-GB"), QStringLiteral("zh-TW")} << english;
    // Japanese has no translation (另行規劃): the next one, else English.
    QTest::newRow("Japanese") << QStringList{QStringLiteral("ja-JP"), QStringLiteral("ja")}
                              << english;
    QTest::newRow("Japanese then Chinese")
        << QStringList{QStringLiteral("ja-JP"), QStringLiteral("zh-TW"), QStringLiteral("en-US")}
        << traditional;
    QTest::newRow("Korean then English")
        << QStringList{QStringLiteral("ko-KR"), QStringLiteral("en-US")} << english;
    QTest::newRow("none") << QStringList() << english;
}

void TestUiLanguage::systemUiLanguage_preferredLanguages_theFirstAvailable()
{
    QFETCH(QStringList, preferred);
    QFETCH(QString, expected);
    QCOMPARE(SystemUiLanguage(preferred, kAll), expected);
}

void TestUiLanguage::systemUiLanguage_aLanguageWithoutTranslation_theNextOrEnglish()
{
    const QStringList without_simplified{QStringLiteral("en"), QStringLiteral("zh-TW")};
    QCOMPARE(SystemUiLanguage({QStringLiteral("zh-CN")}, without_simplified), QStringLiteral("en"));
    QCOMPARE(
        SystemUiLanguage({QStringLiteral("zh-CN"), QStringLiteral("zh-TW")}, without_simplified),
        QStringLiteral("zh-TW"));
}

void TestUiLanguage::effectiveUiLanguage_system_isResolvedOthersStay()
{
    const QStringList taiwan{QStringLiteral("zh-TW")};
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("system"), taiwan, kAll), QStringLiteral("zh-TW"));
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("system"), {QStringLiteral("zh-CN")}, kAll),
             QStringLiteral("zh-CN"));
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("en"), taiwan, kAll), QStringLiteral("en"));
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("zh-CN"), taiwan, kAll), QStringLiteral("zh-CN"));
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("zh-TW"), {QStringLiteral("en-US")}, kAll),
             QStringLiteral("zh-TW"));
}

void TestUiLanguage::effectiveUiLanguage_withoutItsTranslation_isEnglish()
{
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("zh-CN"), {QStringLiteral("zh-CN")},
                                 {QStringLiteral("en"), QStringLiteral("zh-TW")}),
             QStringLiteral("en"));
}

void TestUiLanguage::effectiveUiLanguage_systemLanguagesForTesting_areUsed()
{
    // For the tests of the interface: they do not depend on the system's
    // language.
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("zh-TW")});
    const auto restore = qScopeGuard([] { SetSystemLanguagesForTesting(std::nullopt); });
    QCOMPARE(SystemPreferredLanguages(), QStringList{QStringLiteral("zh-TW")});
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("system")), QStringLiteral("zh-TW"));
    SetSystemLanguagesForTesting(QStringList{QStringLiteral("en-US")});
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("system")), QStringLiteral("en"));
    QCOMPARE(EffectiveUiLanguage(QStringLiteral("zh-TW")), QStringLiteral("zh-TW"));
}

void TestUiLanguage::availableUiLanguages_englishFirstThenTheTranslations()
{
    // English is written in the sources; the others are the translations
    // built in (:/i18n).
    const QStringList available = AvailableUiLanguages();
    QVERIFY2(!available.isEmpty() && available.first() == QLatin1String("en"),
             qPrintable(available.join(u' ')));
    QVERIFY2(available.contains(QLatin1String("zh-TW")), qPrintable(available.join(u' ')));
    QVERIFY2(available.contains(QLatin1String("zh-CN")), qPrintable(available.join(u' ')));
    QCOMPARE(available.count(QStringLiteral("en")), 1);
}

void TestUiLanguage::fallbackEncodingForSystem_theFirstLanguage_data()
{
    QTest::addColumn<QStringList>("preferred");
    QTest::addColumn<FilenameDecoder::Encoding>("expected");
    using Encoding = FilenameDecoder::Encoding;
    QTest::newRow("Taiwan") << QStringList{QStringLiteral("zh-Hant-TW"), QStringLiteral("zh-TW")}
                            << Encoding::Big5;
    QTest::newRow("Hong Kong") << QStringList{QStringLiteral("zh-HK")} << Encoding::Big5;
    QTest::newRow("Macao") << QStringList{QStringLiteral("zh-MO")} << Encoding::Big5;
    QTest::newRow("China") << QStringList{QStringLiteral("zh-Hans-CN"), QStringLiteral("zh-CN")}
                           << Encoding::Gbk;
    QTest::newRow("Singapore") << QStringList{QStringLiteral("zh-SG")} << Encoding::Gbk;
    QTest::newRow("Chinese alone") << QStringList{QStringLiteral("zh")} << Encoding::Gbk;
    QTest::newRow("Japan") << QStringList{QStringLiteral("ja-JP")} << Encoding::ShiftJis;
    QTest::newRow("Korea") << QStringList{QStringLiteral("ko-KR")} << Encoding::EucKr;
    // The system's language is the first: others Shift-JIS, as before.
    QTest::newRow("English first")
        << QStringList{QStringLiteral("en-US"), QStringLiteral("zh-TW")} << Encoding::ShiftJis;
    QTest::newRow("German") << QStringList{QStringLiteral("de-DE")} << Encoding::ShiftJis;
    QTest::newRow("none") << QStringList() << Encoding::ShiftJis;
}

void TestUiLanguage::fallbackEncodingForSystem_theFirstLanguage()
{
    QFETCH(QStringList, preferred);
    QFETCH(FilenameDecoder::Encoding, expected);
    QCOMPARE(FallbackEncodingForSystem(preferred), expected);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestUiLanguage)
#include "test_UiLanguage.moc"
