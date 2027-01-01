// Checks every translation file (resources/translations/tsuzuku_*.ts,
// M33): every message is translated, keeps the placeholders (%1, %2, ...)
// and keeps the menu shortcut (&) with the same letter; and every one is
// built in. After changing UI texts, refresh the files with the
// update_translations target and translate the new messages in each.

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>
#include <QTest>
#include <QXmlStreamReader>

#include "core/UiLanguage.h"

namespace tsuzuku {

class TestTranslations : public QObject {
    Q_OBJECT

private slots:
    void translationFiles_traditionalAndSimplifiedChinese_areThere();
    void everyTranslation_everyMessageIsTranslated_data();
    void everyTranslation_everyMessageIsTranslated();
    void everyTranslation_isBuiltIn();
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

// The translation files, e.g. tsuzuku_zh_TW.ts.
QStringList TranslationFiles()
{
    return QDir(QStringLiteral(TSUZUKU_SOURCE_DIR "/resources/translations"))
        .entryList({QStringLiteral("tsuzuku_*.ts")}, QDir::Files, QDir::Name);
}

}  // namespace

void TestTranslations::translationFiles_traditionalAndSimplifiedChinese_areThere()
{
    QVERIFY2(TranslationFiles().contains(QStringLiteral("tsuzuku_zh_TW.ts")),
             qPrintable(TranslationFiles().join(u' ')));
    QVERIFY2(TranslationFiles().contains(QStringLiteral("tsuzuku_zh_CN.ts")),  // M33
             qPrintable(TranslationFiles().join(u' ')));
}

void TestTranslations::everyTranslation_everyMessageIsTranslated_data()
{
    QTest::addColumn<QString>("name");
    for (const QString& name : TranslationFiles()) {
        QTest::newRow(qPrintable(name)) << name;
    }
}

void TestTranslations::everyTranslation_everyMessageIsTranslated()
{
    QFETCH(QString, name);
    QFile file(QStringLiteral(TSUZUKU_SOURCE_DIR "/resources/translations/") + name);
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

void TestTranslations::everyTranslation_isBuiltIn()
{
    // Each file in qt_add_translations() (src/CMakeLists.txt): built into
    // the program, its language one to choose (AvailableUiLanguages()).
    const QStringList languages = AvailableUiLanguages();
    for (const QString& name : TranslationFiles()) {
        const QString language = QFileInfo(name).completeBaseName().mid(8).replace(u'_', u'-');
        QVERIFY2(languages.contains(language),
                 qPrintable(name + QStringLiteral(": ") + languages.join(u' ')));
    }
    QCOMPARE(languages.size(), TranslationFiles().size() + 1);  // and English
}

}  // namespace tsuzuku

QTEST_GUILESS_MAIN(tsuzuku::TestTranslations)
#include "test_Translations.moc"
