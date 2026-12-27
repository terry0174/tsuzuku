#include <QTest>

#include "PlainTextCheck.h"
#include "ui/PlainText.h"

namespace tsuzuku {

class TestPlainText : public QObject {
    Q_OBJECT

private slots:
    void plainToolTip_text_shownAsWritten_data();
    void plainToolTip_text_shownAsWritten();
};

void TestPlainText::plainToolTip_text_shownAsWritten_data()
{
    // Names of files (inside archives anyone can make) and paths, shown as
    // written though they look like rich text (docs/milestones/
    // M31-bug-fixes.md); left as they are otherwise.
    QTest::addColumn<QString>("text");
    QTest::addColumn<bool>("unchanged");
    QTest::newRow("a name") << QStringLiteral("第01卷.cbz") << true;
    QTest::newRow("a name with <") << QStringLiteral("a < b.jpg") << true;
    QTest::newRow("a tag") << QStringLiteral("<b>連載</b>.jpg") << false;
    QTest::newRow("an image") << QStringLiteral("<img src=\"x.png\">.jpg") << false;
    QTest::newRow("two lines, two spaces")
        << QStringLiteral("<b>連載</b>.jpg\nD:/漫畫/a  b.zip") << false;
}

void TestPlainText::plainToolTip_text_shownAsWritten()
{
    QFETCH(QString, text);
    QFETCH(bool, unchanged);
    const QString tip = PlainToolTip(text);
    QVERIFY2(ShowsAsWritten(tip, text), qPrintable(tip));
    QCOMPARE(tip == text, unchanged);
}

}  // namespace tsuzuku

QTEST_MAIN(tsuzuku::TestPlainText)
#include "test_PlainText.moc"
