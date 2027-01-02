#include <QByteArray>
#include <QList>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTest>

#include "archive/FilenameDecoder.h"

namespace tsuzuku {

using Encoding = FilenameDecoder::Encoding;

namespace {

// Names as Japanese and Chinese Windows store them in ZIP archives. In
// 表紙 (Shift-JIS) and 功 (Big5) the trail byte is 0x5C, the backslash.
const QByteArray kShiftJisOnePiece(
    "\x83\x8F\x83\x93\x83\x73\x81\x5B\x83\x58\x20\x91\xE6\x30\x31\x8A\xAA\x2E\x6A\x70\x67");
const QByteArray kShiftJisCover("\x95\x5C\x8E\x86\x2E\x6A\x70\x67");
const QByteArray kShiftJisPath(
    "\x83\x5C\x81\x5B\x83\x68\x2F\x91\xE6\x31\x98\x62\x2F\x30\x30\x31\x2E\x6A\x70\x67");
const QByteArray kShiftJisIndex(
    "\x82\xC6\x82\xA0\x82\xE9\x96\x82\x8F\x70\x82\xCC\x8B\xD6\x8F\x91"
    "\x96\xDA\x98\x5E\x20\x91\xE6\x30\x32\x8A\xAA");
const QByteArray kBig5OnePiece(
    "\xAE\xFC\xB8\xE9\xA4\xFD\x20\xB2\xC4\x30\x31\xA8\xF7\x2E\x6A\x70\x67");
const QByteArray kBig5KungFu("\xA5\x5C\xA4\xD2\x2F\xAB\xCA\xAD\xB1\x2E\x6A\x70\x67");
const QByteArray kBig5Kimetsu("\xB0\xAD\xB7\xC0\xA4\xA7\xA4\x62\x20\xB2\xC4\x30\x31\xB6\xB0");
const QByteArray kGbkOnePiece(
    "\xBA\xA3\xD4\xF4\xCD\xF5\x20\xB5\xDA\x30\x31\xBE\xED\x2E\x6A\x70\x67");
const QByteArray kGbkTitan("\xBD\xF8\xBB\xF7\xB5\xC4\xBE\xDE\xC8\xCB\x20\xB5\xDA\x30\x31\xBE\xED");
// 封面.jpg in GBK, which is 猾醱.jpg in Big5: common characters in both.
const QByteArray kGbkOrBig5("\xB7\xE2\xC3\xE6\x2E\x6A\x70\x67");
// Korean (M17-03), in code page 949: 원피스 제01권.jpg, 진격의 거인 제01권,
// 표지.jpg; 똠 of 똠방각하.jpg is only in Windows' extension of EUC-KR.
const QByteArray kEucKrOnePiece(
    "\xBF\xF8\xC7\xC7\xBD\xBA\x20\xC1\xA6\x30\x31\xB1\xC7\x2E\x6A\x70\x67");
const QByteArray kEucKrTitan(
    "\xC1\xF8\xB0\xDD\xC0\xC7\x20\xB0\xC5\xC0\xCE\x20\xC1\xA6\x30\x31\xB1\xC7");
const QByteArray kEucKrCover("\xC7\xA5\xC1\xF6\x2E\x6A\x70\x67");
const QByteArray kEucKrExtension("\x8C\x63\xB9\xE6\xB0\xA2\xC7\xCF\x2E\x6A\x70\x67");

const QChar kReplacement = QChar::ReplacementCharacter;

}  // namespace

class TestFilenameDecoder : public QObject {
    Q_OBJECT

private slots:
    void isUtf8_bytes_data();
    void isUtf8_bytes();
    void decode_legacyEncodings_giveTheName_data();
    void decode_legacyEncodings_giveTheName();
    void decode_invalidBytes_becomeReplacementCharacters_data();
    void decode_invalidBytes_becomeReplacementCharacters();
    void decode_invalidByteAmongOthers_isReplaced_data();
    void decode_invalidByteAmongOthers_isReplaced();
    void decode_utf8_givesTheName();
    void decode_invalidUtf8_isIncomplete();
    void decode_big5Kana_isTheKana_data();
    void decode_big5Kana_isTheKana();
    void decode_big5EtenSymbols_areTheCharacters_data();
    void decode_big5EtenSymbols_areTheCharacters();
    void decode_userDefinedCharacter_isOneReplacementPerByte_data();
    void decode_userDefinedCharacter_isOneReplacementPerByte();
    void decode_gbkCharacterOfThePrivateUseArea_itsRealCharacter_data();
    void decode_gbkCharacterOfThePrivateUseArea_itsRealCharacter();
    void separatorPositions_undecodablePairWith5C_isNoSeparator();
    void detect_big5NamesWithKanaAmongHanzi_areBig5();
    void detect_big5NameWithTheLongVowelMark_isBig5();
    void separatorPositions_charactersOfTheirOwn_data();
    void separatorPositions_charactersOfTheirOwn();
    void detect_namesInOneEncoding_findsIt_data();
    void detect_namesInOneEncoding_findsIt();
    void detect_big5OrGbk_followsThePreference_data();
    void detect_big5OrGbk_followsThePreference();
    void detect_koreanNotPreferred_takenForGbk();
    void detect_utf8AndAsciiNames_areNotCounted();
    void detect_noLegacyNames_isThePreference();
    void fromName_settingNames_mapToEncodings();
    void nameOf_encodings_roundTrip();
    void displayNameOf_encodings_areTheirCommonNames();
    void isAvailable_thisSystem_hasEveryEncoding();
#ifndef Q_OS_WIN
    void constructor_noConverter_toldOnceAndAsciiStays();
#endif
};

void TestFilenameDecoder::isUtf8_bytes_data()
{
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<bool>("expected");
    QTest::newRow("empty") << QByteArray() << true;
    QTest::newRow("ascii") << QByteArray("001.jpg") << true;
    QTest::newRow("japanese") << QStringLiteral("表紙.jpg").toUtf8() << true;
    QTest::newRow("emoji") << QByteArray("\xF0\x9F\x98\x80") << true;
    QTest::newRow("shift-jis") << kShiftJisCover << false;
    QTest::newRow("big5") << kBig5OnePiece << false;
    QTest::newRow("overlong slash") << QByteArray("\xC0\xAF") << false;
    QTest::newRow("surrogate") << QByteArray("\xED\xA0\x80") << false;
    QTest::newRow("past unicode") << QByteArray("\xF4\x90\x80\x80") << false;
    QTest::newRow("cut short") << QByteArray("\xE6\x97") << false;
    QTest::newRow("lone continuation") << QByteArray("a\x80") << false;
}

void TestFilenameDecoder::isUtf8_bytes()
{
    QFETCH(QByteArray, bytes);
    QFETCH(bool, expected);
    QCOMPARE(FilenameDecoder::IsUtf8(bytes), expected);
}

void TestFilenameDecoder::decode_legacyEncodings_giveTheName_data()
{
    QTest::addColumn<Encoding>("encoding");
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("expected");
    QTest::newRow("shift-jis katakana and kanji")
        << Encoding::ShiftJis << kShiftJisOnePiece << QStringLiteral("ワンピース 第01巻.jpg");
    QTest::newRow("shift-jis trail byte 0x5c")
        << Encoding::ShiftJis << kShiftJisCover << QStringLiteral("表紙.jpg");
    QTest::newRow("shift-jis path")
        << Encoding::ShiftJis << kShiftJisPath << QStringLiteral("ソード/第1話/001.jpg");
    QTest::newRow("big5") << Encoding::Big5 << kBig5OnePiece << QStringLiteral("海賊王 第01卷.jpg");
    QTest::newRow("big5 trail byte 0x5c")
        << Encoding::Big5 << kBig5KungFu << QStringLiteral("功夫/封面.jpg");
    QTest::newRow("gbk") << Encoding::Gbk << kGbkOnePiece << QStringLiteral("海贼王 第01卷.jpg");
    QTest::newRow("euc-kr") << Encoding::EucKr << kEucKrOnePiece
                            << QStringLiteral("원피스 제01권.jpg");
    QTest::newRow("euc-kr, windows' extension")
        << Encoding::EucKr << kEucKrExtension << QStringLiteral("똠방각하.jpg");
    QTest::newRow("ascii") << Encoding::Gbk << QByteArray("001.jpg") << QStringLiteral("001.jpg");
    QTest::newRow("empty") << Encoding::ShiftJis << QByteArray() << QString();
}

void TestFilenameDecoder::decode_legacyEncodings_giveTheName()
{
    QFETCH(Encoding, encoding);
    QFETCH(QByteArray, bytes);
    QFETCH(QString, expected);
    const FilenameDecoder decoder(encoding);
    bool complete = false;
    QCOMPARE(decoder.Decode(bytes, &complete), expected);
    QVERIFY(complete);
    QCOMPARE(decoder.GetEncoding(), encoding);
}

void TestFilenameDecoder::decode_invalidBytes_becomeReplacementCharacters_data()
{
    QTest::addColumn<Encoding>("encoding");
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("expected");
    // A lead byte followed by a space: only the lead byte is replaced.
    QTest::newRow("invalid trail byte")
        << Encoding::ShiftJis << QByteArray("\x81 abc") << kReplacement + QStringLiteral(" abc");
    QTest::newRow("lead byte at the end")
        << Encoding::ShiftJis << QByteArray("abc\x82") << QStringLiteral("abc") + kReplacement;
    QTest::newRow("big5 lead byte alone")
        << Encoding::Big5 << QByteArray("\xA4") << QString(kReplacement);
}

void TestFilenameDecoder::decode_invalidBytes_becomeReplacementCharacters()
{
    QFETCH(Encoding, encoding);
    QFETCH(QByteArray, bytes);
    QFETCH(QString, expected);
    const FilenameDecoder decoder(encoding);
    bool complete = true;
    QCOMPARE(decoder.Decode(bytes, &complete), expected);
    QVERIFY(!complete);
}

void TestFilenameDecoder::decode_invalidByteAmongOthers_isReplaced_data()
{
    // After other characters, the same as at the start: the iconv of macOS
    // 14 and later replaces such a byte and counts it instead of stopping at
    // it (CI, 2026-11-19), which was taken for a name decoded completely.
    QTest::addColumn<Encoding>("encoding");
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("expected");
    QTest::newRow("shift-jis, after ascii")
        << Encoding::ShiftJis << QByteArray("ok/\x81 bad")
        << QStringLiteral("ok/") + kReplacement + QStringLiteral(" bad");
    QTest::newRow("shift-jis, between kanji")
        << Encoding::ShiftJis << QByteArray("\x95\x5C\x81 \x8E\x86")
        << QStringLiteral("表") + kReplacement + QStringLiteral(" 紙");
    QTest::newRow("big5") << Encoding::Big5 << QByteArray("ab\x81 cd")
                          << QStringLiteral("ab") + kReplacement + QStringLiteral(" cd");
    QTest::newRow("gbk") << Encoding::Gbk << QByteArray("ab\x81 cd")
                         << QStringLiteral("ab") + kReplacement + QStringLiteral(" cd");
}

void TestFilenameDecoder::decode_invalidByteAmongOthers_isReplaced()
{
    QFETCH(Encoding, encoding);
    QFETCH(QByteArray, bytes);
    QFETCH(QString, expected);
    const FilenameDecoder decoder(encoding);
    bool complete = true;
    QCOMPARE(decoder.Decode(bytes, &complete), expected);
    QVERIFY(!complete);
}

void TestFilenameDecoder::decode_utf8_givesTheName()
{
    const FilenameDecoder decoder(Encoding::Utf8);
    bool complete = false;
    QCOMPARE(decoder.Decode(QStringLiteral("表紙.jpg").toUtf8(), &complete),
             QStringLiteral("表紙.jpg"));
    QVERIFY(complete);
}

void TestFilenameDecoder::decode_invalidUtf8_isIncomplete()
{
    const FilenameDecoder decoder(Encoding::Utf8);
    bool complete = true;
    const QString text = decoder.Decode(kShiftJisCover, &complete);
    QVERIFY(!complete);
    QVERIFY(text.contains(kReplacement));
    QVERIFY(text.endsWith(QStringLiteral(".jpg")));
}

void TestFilenameDecoder::separatorPositions_charactersOfTheirOwn_data()
{
    // The '/' and '\' bytes that are characters of their own, as Decode()
    // goes: not the second byte of 表 (Shift-JIS) or 功 (Big5).
    QTest::addColumn<Encoding>("encoding");
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QList<int>>("expected");
    QTest::newRow("utf-8") << Encoding::Utf8 << QByteArray("a/b\\c") << QList<int>{1, 3};
    QTest::newRow("invalid utf-8") << Encoding::Utf8 << QByteArray("\x95/\x5C") << QList<int>{1, 2};
    QTest::newRow("shift-jis") << Encoding::ShiftJis << QByteArray("\x95\x5C\\\x8E\x86/a")
                               << QList<int>{2, 5};
    QTest::newRow("shift-jis, a lead byte alone")
        << Encoding::ShiftJis << QByteArray("\x81/a\x81") << QList<int>{1};
    QTest::newRow("shift-jis, none") << Encoding::ShiftJis << kShiftJisCover << QList<int>{};
    QTest::newRow("big5") << Encoding::Big5 << kBig5KungFu << QList<int>{4};
}

void TestFilenameDecoder::separatorPositions_charactersOfTheirOwn()
{
    QFETCH(Encoding, encoding);
    QFETCH(QByteArray, bytes);
    QFETCH(QList<int>, expected);
    QList<qsizetype> positions;
    for (const int position : expected) {
        positions << position;
    }
    QCOMPARE(FilenameDecoder(encoding).SeparatorPositions(bytes), positions);
}

void TestFilenameDecoder::detect_namesInOneEncoding_findsIt_data()
{
    QTest::addColumn<QList<QByteArray>>("names");
    QTest::addColumn<Encoding>("preferred");
    QTest::addColumn<Encoding>("expected");
    const QList<QByteArray> shift_jis = {kShiftJisOnePiece, kShiftJisCover, kShiftJisPath,
                                         kShiftJisIndex};
    const QList<QByteArray> big5 = {kBig5OnePiece, kBig5KungFu, kBig5Kimetsu};
    const QList<QByteArray> gbk = {kGbkOnePiece, kGbkTitan};
    // Preferring Korean (M17-03) does not take Japanese or Chinese names for it.
    for (const Encoding preferred :
         {Encoding::ShiftJis, Encoding::Big5, Encoding::Gbk, Encoding::EucKr}) {
        const QByteArray suffix = " preferring " + FilenameDecoder::NameOf(preferred).toLatin1();
        QTest::newRow(("shift-jis" + suffix).constData())
            << shift_jis << preferred << Encoding::ShiftJis;
        QTest::newRow(("big5" + suffix).constData()) << big5 << preferred << Encoding::Big5;
        QTest::newRow(("gbk" + suffix).constData()) << gbk << preferred << Encoding::Gbk;
    }
    QTest::newRow("euc-kr preferring cp949")
        << QList<QByteArray>{kEucKrOnePiece, kEucKrTitan, kEucKrCover, kEucKrExtension}
        << Encoding::EucKr << Encoding::EucKr;
    // One name is enough when it is clear.
    QTest::newRow("one shift-jis name")
        << QList<QByteArray>{kShiftJisCover} << Encoding::Big5 << Encoding::ShiftJis;
    QTest::newRow("one big5 name")
        << QList<QByteArray>{kBig5KungFu} << Encoding::Gbk << Encoding::Big5;
}

void TestFilenameDecoder::detect_namesInOneEncoding_findsIt()
{
    QFETCH(QList<QByteArray>, names);
    QFETCH(Encoding, preferred);
    QFETCH(Encoding, expected);
    QCOMPARE(FilenameDecoder::Detect(names, preferred), expected);
}

void TestFilenameDecoder::detect_big5OrGbk_followsThePreference_data()
{
    QTest::addColumn<Encoding>("preferred");
    QTest::addColumn<Encoding>("expected");
    QTest::newRow("big5") << Encoding::Big5 << Encoding::Big5;
    QTest::newRow("gbk") << Encoding::Gbk << Encoding::Gbk;
    // Shift-JIS is not a candidate: Big5 goes first.
    QTest::newRow("shift-jis") << Encoding::ShiftJis << Encoding::Big5;
}

void TestFilenameDecoder::detect_big5OrGbk_followsThePreference()
{
    QFETCH(Encoding, preferred);
    QFETCH(Encoding, expected);
    QCOMPARE(FilenameDecoder::Detect({kGbkOrBig5}, preferred), expected);
}

void TestFilenameDecoder::detect_koreanNotPreferred_takenForGbk()
{
    // EUC-KR's syllables are bytes of common hanzi in GBK (GB 2312's first
    // level): the same cost, and ties go to Korean last. Korean names are
    // found when EUC-KR is preferred (the setting), or chosen for the
    // archive (M17-03).
    const QList<QByteArray> korean = {kEucKrOnePiece, kEucKrTitan, kEucKrCover};
    QCOMPARE(FilenameDecoder::Detect(korean, Encoding::ShiftJis), Encoding::Gbk);
    QCOMPARE(FilenameDecoder::Detect(korean, Encoding::EucKr), Encoding::EucKr);
}

void TestFilenameDecoder::detect_utf8AndAsciiNames_areNotCounted()
{
    // Many plain names, one in Shift-JIS: still Shift-JIS, whatever is preferred.
    QList<QByteArray> names;
    for (int i = 1; i <= 50; ++i) {
        names << QByteArray::number(i) + ".jpg";
    }
    names << QStringLiteral("中文檔名.jpg").toUtf8() << kShiftJisCover;
    QCOMPARE(FilenameDecoder::Detect(names, Encoding::Gbk), Encoding::ShiftJis);
}

void TestFilenameDecoder::detect_noLegacyNames_isThePreference()
{
    const QList<QByteArray> names = {"001.jpg", QStringLiteral("表紙.jpg").toUtf8()};
    QCOMPARE(FilenameDecoder::Detect(names, Encoding::Gbk), Encoding::Gbk);
    QCOMPARE(FilenameDecoder::Detect({}, Encoding::ShiftJis), Encoding::ShiftJis);
}

void TestFilenameDecoder::fromName_settingNames_mapToEncodings()
{
    QCOMPARE(FilenameDecoder::FromName(u"cp932").value_or(Encoding::Utf8), Encoding::ShiftJis);
    QCOMPARE(FilenameDecoder::FromName(u"CP950").value_or(Encoding::Utf8), Encoding::Big5);
    QCOMPARE(FilenameDecoder::FromName(u"cp936").value_or(Encoding::Utf8), Encoding::Gbk);
    QCOMPARE(FilenameDecoder::FromName(u"cp949").value_or(Encoding::Utf8), Encoding::EucKr);
    QVERIFY(!FilenameDecoder::FromName(u"utf-8"));
    QVERIFY(!FilenameDecoder::FromName(u"shift_jis"));
    QVERIFY(!FilenameDecoder::FromName(QStringView()));
}

void TestFilenameDecoder::nameOf_encodings_roundTrip()
{
    for (const Encoding encoding :
         {Encoding::ShiftJis, Encoding::Big5, Encoding::Gbk, Encoding::EucKr}) {
        QCOMPARE(
            FilenameDecoder::FromName(FilenameDecoder::NameOf(encoding)).value_or(Encoding::Utf8),
            encoding);
    }
    QCOMPARE(FilenameDecoder::NameOf(Encoding::Utf8), QStringLiteral("utf-8"));
}

void TestFilenameDecoder::displayNameOf_encodings_areTheirCommonNames()
{
    QCOMPARE(FilenameDecoder::DisplayNameOf(Encoding::ShiftJis), QStringLiteral("Shift-JIS"));
    QCOMPARE(FilenameDecoder::DisplayNameOf(Encoding::Big5), QStringLiteral("Big5"));
    QCOMPARE(FilenameDecoder::DisplayNameOf(Encoding::Gbk), QStringLiteral("GBK"));
    QCOMPARE(FilenameDecoder::DisplayNameOf(Encoding::EucKr), QStringLiteral("EUC-KR"));
    QCOMPARE(FilenameDecoder::DisplayNameOf(Encoding::Utf8), QStringLiteral("UTF-8"));
}

void TestFilenameDecoder::isAvailable_thisSystem_hasEveryEncoding()
{
    // As the tests above need them (a minimal Fedora without
    // glibc-gconv-extra has none of them: M24).
    for (const Encoding encoding :
         {Encoding::Utf8, Encoding::ShiftJis, Encoding::Big5, Encoding::Gbk, Encoding::EucKr}) {
        QVERIFY2(FilenameDecoder::IsAvailable(encoding),
                 qPrintable(FilenameDecoder::DisplayNameOf(encoding)));
    }
}

#ifndef Q_OS_WIN
void TestFilenameDecoder::constructor_noConverter_toldOnceAndAsciiStays()
{
    // A system without the converter (M24: the names were wrong without a
    // word): ASCII as it is, each other byte U+FFFD, and the log tells what
    // is missing, once.
    FilenameDecoder::PretendMissingForTesting(Encoding::ShiftJis);
    const auto restore =
        qScopeGuard([] { FilenameDecoder::PretendMissingForTesting(std::nullopt); });
    QVERIFY(!FilenameDecoder::IsAvailable(Encoding::ShiftJis));
    QVERIFY(FilenameDecoder::IsAvailable(Encoding::Big5));
    QTest::ignoreMessage(QtWarningMsg,
                         QRegularExpression(QStringLiteral("Shift-JIS.*CP932.*SHIFT_JIS")));
    const FilenameDecoder first(Encoding::ShiftJis);
    QTest::failOnWarning(QRegularExpression(QStringLiteral("Shift-JIS")));
    const FilenameDecoder second(Encoding::ShiftJis);
    bool complete = true;
    // 表紙: 表 is 0x95 0x5C (the trail byte is the backslash), 紙 0x8E 0x86.
    const QChar none = QChar::ReplacementCharacter;
    QCOMPARE(second.Decode(QByteArray("cover ") + kShiftJisCover, &complete),
             QStringLiteral("cover ") + QString(4, none) + QStringLiteral(".jpg"));
    QVERIFY(!complete);
}
#endif

void TestFilenameDecoder::decode_big5Kana_isTheKana_data()
{
    // The kana of Big5 (ETen's, C6E7-C7F2): the kana, on every system (docs/
    // milestones/M31-bug-fixes.md); Windows' code page gives characters of
    // the private use area, glibc none.
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("expected");
    QTest::newRow("the first hiragana") << QByteArray("\xC6\xE7") << QStringLiteral("\u3041");
    QTest::newRow("no") << QByteArray("\xC7\x55") << QStringLiteral("\u306E");
    QTest::newRow("the last hiragana") << QByteArray("\xC7\x7A") << QStringLiteral("\u3093");
    QTest::newRow("the first katakana") << QByteArray("\xC7\x7B") << QStringLiteral("\u30A1");
    QTest::newRow("the last katakana") << QByteArray("\xC7\xF2") << QStringLiteral("\u30F6");
    QTest::newRow("among hanzi") << QByteArray("\xA7\xDA\xC7\x55\xBA\xA9\xB5\x65.jpg")
                                 << QStringLiteral("我の漫畫.jpg");
}

void TestFilenameDecoder::decode_big5Kana_isTheKana()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QString, expected);
    const FilenameDecoder decoder(Encoding::Big5);
    bool complete = false;
    QCOMPARE(decoder.Decode(bytes, &complete), expected);
    QVERIFY(complete);
}

void TestFilenameDecoder::decode_big5EtenSymbols_areTheCharacters_data()
{
    // The rest of ETen's extension before the kana (C6A1-C6E6), the long
    // vowel mark of katakana among them: as the WHATWG Encoding Standard's
    // index of Big5 gives them, on every system (docs/milestones/
    // M33.5-bug-fixes.md).
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("expected");
    QTest::newRow("the first, a circled 1") << QByteArray("\xC6\xA1") << QStringLiteral("\u2460");
    QTest::newRow("a radical") << QByteArray("\xC6\xCF") << QStringLiteral("\u5EF4");
    QTest::newRow("an iteration mark") << QByteArray("\xC6\xE0") << QStringLiteral("\u3005");
    QTest::newRow("the long vowel mark") << QByteArray("\xC6\xE3") << QStringLiteral("\u30FC");
    QTest::newRow("the last") << QByteArray("\xC6\xE6") << QStringLiteral("\u273D");
    QTest::newRow("among katakana") << QByteArray("\xC7\xEB\xC7\xEF\xC7\xD0\xC6\xE3\xC7\xB5")
                                    << QStringLiteral("\u30EF\u30F3\u30D4\u30FC\u30B9");
}

void TestFilenameDecoder::decode_big5EtenSymbols_areTheCharacters()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QString, expected);
    const FilenameDecoder decoder(Encoding::Big5);
    bool complete = false;
    QCOMPARE(decoder.Decode(bytes, &complete), expected);
    QVERIFY(complete);
}

void TestFilenameDecoder::decode_userDefinedCharacter_isOneReplacementPerByte_data()
{
    // A character of a user-defined area (EUDC): nothing to show, on every
    // system the same (spec 4.3; docs/milestones/M31-bug-fixes.md): each of
    // its two bytes U+FFFD, the name not decoded completely. Windows' code
    // pages give characters of the private use area, glibc none.
    QTest::addColumn<Encoding>("encoding");
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("expected");
    const QString two(2, QChar::ReplacementCharacter);
    QTest::newRow("big5 9ea2") << Encoding::Big5
                               << QByteArray(
                                      "a\x9E\xA2"
                                      "b")
                               << u'a' + two + u'b';
    QTest::newRow("big5 fa40") << Encoding::Big5
                               << QByteArray(
                                      "a\xFA\x40"
                                      "b")
                               << u'a' + two + u'b';
    QTest::newRow("gbk a462") << Encoding::Gbk
                              << QByteArray(
                                     "a\xA4\x62"
                                     "b")
                              << u'a' + two + u'b';
    QTest::newRow("gbk aefc") << Encoding::Gbk
                              << QByteArray(
                                     "a\xAE\xFC"
                                     "b")
                              << u'a' + two + u'b';
    QTest::newRow("gbk a4fd") << Encoding::Gbk
                              << QByteArray(
                                     "a\xA4\xFD"
                                     "b")
                              << u'a' + two + u'b';
    QTest::newRow("shift-jis f040") << Encoding::ShiftJis
                                    << QByteArray(
                                           "a\xF0\x40"
                                           "b")
                                    << u'a' + two + u'b';
    // Its second byte the backslash: no backslash, no folder more.
    QTest::newRow("big5 9e5c") << Encoding::Big5
                               << QByteArray(
                                      "\x9E\x5C"
                                      "001")
                               << two + QStringLiteral("001");
}

void TestFilenameDecoder::decode_userDefinedCharacter_isOneReplacementPerByte()
{
    QFETCH(Encoding, encoding);
    QFETCH(QByteArray, bytes);
    QFETCH(QString, expected);
    const FilenameDecoder decoder(encoding);
    bool complete = true;
    QCOMPARE(decoder.Decode(bytes, &complete), expected);
    QVERIFY(!complete);
}

void TestFilenameDecoder::decode_gbkCharacterOfThePrivateUseArea_itsRealCharacter_data()
{
    // Characters of GBK that Windows' code page 936 gives from the private
    // use area, though GB18030 gives them real ones: taken for user-defined
    // characters, they were U+FFFD (code review). The real ones, on every
    // system the same; an unassigned code stays U+FFFD (the test above).
    QTest::addColumn<QByteArray>("bytes");
    QTest::addColumn<QString>("expected");
    QTest::newRow("a8bc") << QByteArray("\xA8\xBC") << QString(QChar(0x1E3F));  // ḿ
    QTest::newRow("a6d9") << QByteArray("\xA6\xD9") << QString(QChar(0xFE10));  // ︐
    QTest::newRow("a989") << QByteArray("\xA9\x89") << QString(QChar(0x303E));
    QTest::newRow("fe50") << QByteArray("\xFE\x50") << QString(QChar(0x2E81));
    QTest::newRow("fea0") << QByteArray("\xFE\xA0") << QString(QChar(0x9FBB));
    QTest::newRow("a2e3") << QByteArray("\xA2\xE3") << QString(QChar(0x20AC));  // €
}

void TestFilenameDecoder::decode_gbkCharacterOfThePrivateUseArea_itsRealCharacter()
{
    QFETCH(QByteArray, bytes);
    QFETCH(QString, expected);
    const FilenameDecoder decoder(Encoding::Gbk);
    bool complete = false;
    // Among other characters: 拼音 (C6B4 D2F4)
    const QByteArray name = bytes + QByteArray("\xC6\xB4\xD2\xF4.jpg");
    QCOMPARE(decoder.Decode(name, &complete), expected + QStringLiteral("拼音.jpg"));
    QVERIFY(complete);
}

void TestFilenameDecoder::separatorPositions_undecodablePairWith5C_isNoSeparator()
{
    // A lead byte and a trail byte are one character, decoded or not (docs/
    // milestones/M31-bug-fixes.md): its 0x5C is no separator.
    const FilenameDecoder decoder(Encoding::Big5);
    QCOMPARE(decoder.SeparatorPositions(QByteArray("\x9E\x5C\x5C"
                                                   "001")),
             QList<qsizetype>{2});
}

void TestFilenameDecoder::detect_big5NamesWithKanaAmongHanzi_areBig5()
{
    // Kana among hanzi, read as GBK: rarer characters than as Big5, whose
    // kana count as rare ones (docs/milestones/M31-bug-fixes.md); GBK
    // preferred too.
    const QList<QByteArray> names{QByteArray("\xA7\xDA\xC7\x55\xBA\xA9\xB5\x65.jpg")};
    QCOMPARE(FilenameDecoder::Detect(names, Encoding::Gbk), Encoding::Big5);
}

void TestFilenameDecoder::detect_big5NameWithTheLongVowelMark_isBig5()
{
    // Katakana with the long vowel mark among hanzi: the mark is a character,
    // rare as the kana, no longer two that are not (docs/milestones/
    // M33.5-bug-fixes.md). 我的ヒーロー學院; GBK preferred.
    const QList<QByteArray> names{
        QByteArray("\xA7\xDA\xAA\xBA\xC7\xCE\xC6\xE3\xC7\xE9\xC6\xE3\xBE\xC7\xB0\x7C")};
    QCOMPARE(FilenameDecoder::Detect(names, Encoding::Gbk), Encoding::Big5);
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestFilenameDecoder)
#include "test_FilenameDecoder.moc"
