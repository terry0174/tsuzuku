// Checks the zh-TW translation file: every message is translated, keeps the
// placeholders (%1, %2, ...) and keeps the menu shortcut (&).
// After changing UI texts, refresh the file with the update_translations
// target and translate the new messages.

#include <QFile>
#include <QRegularExpression>
#include <QSet>
#include <QTest>
#include <QXmlStreamReader>

namespace tsuzuku {

class TestTranslations : public QObject {
    Q_OBJECT

private slots:
    void zhTW_everyMessageIsTranslated();
};

namespace {

// The letter after the "&" of a menu's text, in upper case; none without one
// ("&&" is an ampersand).
QChar MenuLetter(const QString& text)
{
    for (qsizetype i = 0; i + 1 < text.size(); ++i) {
        if (text[i] == u'&') {
            if (text[i + 1] != u'&') {
                return text[i + 1].toUpper();
            }
            ++i;
        }
    }
    return {};
}

QSet<QString> Placeholders(const QString& text)
{
    static const QRegularExpression pattern(QStringLiteral(R"(%\d)"));
    QSet<QString> found;
    for (const QRegularExpressionMatch& match : pattern.globalMatch(text)) {
        found.insert(match.captured());
    }
    return found;
}

}  // namespace

void TestTranslations::zhTW_everyMessageIsTranslated()
{
    QFile file(QStringLiteral(TSUZUKU_SOURCE_DIR "/resources/translations/tsuzuku_zh_TW.ts"));
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));

    QXmlStreamReader xml(&file);
    QString context;
    QString source;
    int messages = 0;
    QStringList problems;
    while (!xml.atEnd()) {
        xml.readNext();
        if (!xml.isStartElement()) {
            continue;
        }
        if (xml.name() == u"name") {
            context = xml.readElementText();
        } else if (xml.name() == u"source") {
            source = xml.readElementText();
        } else if (xml.name() == u"translation") {
            ++messages;
            const QString type = xml.attributes().value(u"type").toString();
            const QString translation = xml.readElementText();
            const QString where = context + QStringLiteral(": \"") + source + QLatin1Char('"');
            if (!type.isEmpty() || translation.isEmpty()) {
                problems << where + QStringLiteral(" is not translated");
            } else if (Placeholders(source) != Placeholders(translation)) {
                problems << where + QStringLiteral(" has different placeholders");
            } else if (source.contains(QLatin1Char('&')) !=
                       translation.contains(QLatin1Char('&'))) {
                problems << where + QStringLiteral(" lost or gained the shortcut (&)");
            } else if (MenuLetter(source) != MenuLetter(translation)) {
                // The same letter in either language (R3-U01, M31.5): the
                // letters of a menu are chosen together, in English.
                problems << where + QStringLiteral(" has another letter after the &");
            }
        }
    }
    QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));
    QVERIFY(messages > 0);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join(QLatin1Char('\n'))));
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestTranslations)
#include "test_Translations.moc"
