// File sizes as the system's file manager writes them (R3-U12,
// docs/milestones/M33-interface-languages.md): KB, MB and GB of 1024.

#include <QTest>

#include "ui/SizeText.h"

namespace tsuzuku {

class TestSizeText : public QObject {
    Q_OBJECT

private slots:
    void fileSizeText_underOneKilobyte_inBytes();
    void fileSizeText_kilobytes_1024BytesEach();
    void fileSizeText_largerSizes_megabytesGigabytesAndTerabytes();
    void fileSizeText_justUnderTheNextUnit_inTheNextUnit();
    void fileSizeText_locale_writesTheNumbersItsWay();
};

void TestSizeText::fileSizeText_underOneKilobyte_inBytes()
{
    QCOMPARE(FileSizeText(0, QLocale::c()), QStringLiteral("0 bytes"));
    QCOMPARE(FileSizeText(1023, QLocale::c()), QStringLiteral("1023 bytes"));
}

void TestSizeText::fileSizeText_kilobytes_1024BytesEach()
{
    QCOMPARE(FileSizeText(1024, QLocale::c()), QStringLiteral("1.00 KB"));
    // 81,295 bytes: 79.39 KB (not KiB).
    QCOMPARE(FileSizeText(81295, QLocale::c()), QStringLiteral("79.39 KB"));
}

void TestSizeText::fileSizeText_largerSizes_megabytesGigabytesAndTerabytes()
{
    QCOMPARE(FileSizeText(qint64(5) * 1024 * 1024 + 512 * 1024, QLocale::c()),
             QStringLiteral("5.50 MB"));
    QCOMPARE(FileSizeText(qint64(3) * 1024 * 1024 * 1024, QLocale::c()), QStringLiteral("3.00 GB"));
    QCOMPARE(FileSizeText(qint64(2) * 1024 * 1024 * 1024 * 1024, QLocale::c()),
             QStringLiteral("2.00 TB"));
}

void TestSizeText::fileSizeText_justUnderTheNextUnit_inTheNextUnit()
{
    // 1,048,575 bytes would read 1024.00 KB.
    QCOMPARE(FileSizeText(1024 * 1024 - 1, QLocale::c()), QStringLiteral("1.00 MB"));
}

void TestSizeText::fileSizeText_locale_writesTheNumbersItsWay()
{
    QCOMPARE(FileSizeText(81295, QLocale(QLocale::German, QLocale::Germany)),
             QStringLiteral("79,39 KB"));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestSizeText)
#include "test_SizeText.moc"
