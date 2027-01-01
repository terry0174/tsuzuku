#include "core/UiLanguage.h"

#include <QDir>
#include <QFileInfo>
#include <QLocale>

#include <utility>

namespace tsuzuku {

namespace {

std::optional<QStringList>& LanguagesForTesting()
{
    static std::optional<QStringList> languages;
    return languages;
}

// What a preferred language (a BCP 47 name, such as "zh-Hant-TW") stands
// for: "zh-TW" or "zh-CN" for Chinese, else its language, such as "en".
QString LanguageOf(const QString& preferred)
{
    const QStringList parts =
        preferred.toLower().replace(u'_', u'-').split(u'-', Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        return QString();
    }
    if (parts.first() != u"zh") {
        return parts.first();
    }
    const QStringList rest = parts.mid(1);
    if (rest.contains(QLatin1String("hant"))) {
        return QStringLiteral("zh-TW");
    }
    if (rest.contains(QLatin1String("hans"))) {
        return QStringLiteral("zh-CN");
    }
    for (const QString& country :
         {QStringLiteral("tw"), QStringLiteral("hk"), QStringLiteral("mo")}) {
        if (rest.contains(country)) {
            return QStringLiteral("zh-TW");
        }
    }
    return QStringLiteral("zh-CN");
}

}  // namespace

QStringList AvailableUiLanguages()
{
    QStringList languages{QStringLiteral("en")};
    const QStringList files =
        QDir(QStringLiteral(":/i18n"))
            .entryList({QStringLiteral("tsuzuku_*.qm")}, QDir::Files, QDir::Name);
    for (const QString& file : files) {
        // tsuzuku_zh_TW.qm: zh-TW.
        const QString language = QFileInfo(file).completeBaseName().mid(8).replace(u'_', u'-');
        if (!language.isEmpty() && !languages.contains(language)) {
            languages << language;
        }
    }
    return languages;
}

QString UiLanguageName(const QString& language)
{
    if (language == u"zh-TW") {
        return QStringLiteral("繁體中文");
    }
    if (language == u"zh-CN") {
        return QStringLiteral("简体中文");
    }
    if (language == u"en") {
        return QStringLiteral("English");
    }
    return language;
}

QStringList SystemPreferredLanguages()
{
    if (LanguagesForTesting()) {
        return *LanguagesForTesting();
    }
    return QLocale::system().uiLanguages();
}

void SetSystemLanguagesForTesting(std::optional<QStringList> languages)
{
    LanguagesForTesting() = std::move(languages);
}

QString SystemUiLanguage(const QStringList& preferred, const QStringList& available)
{
    for (const QString& language : preferred) {
        const QString ui = LanguageOf(language);
        if (available.contains(ui)) {
            return ui;
        }
    }
    return QStringLiteral("en");
}

QString EffectiveUiLanguage(const QString& setting, const QStringList& preferred,
                            const QStringList& available)
{
    if (setting == u"system") {
        return SystemUiLanguage(preferred, available);
    }
    return available.contains(setting) ? setting : QStringLiteral("en");
}

QString EffectiveUiLanguage(const QString& setting)
{
    return EffectiveUiLanguage(setting, SystemPreferredLanguages(), AvailableUiLanguages());
}

FilenameDecoder::Encoding FallbackEncodingForSystem(const QStringList& preferred)
{
    const QString language = preferred.isEmpty() ? QString() : LanguageOf(preferred.first());
    if (language == u"zh-TW") {
        return FilenameDecoder::Encoding::Big5;
    }
    if (language == u"zh-CN") {
        return FilenameDecoder::Encoding::Gbk;
    }
    if (language == u"ko") {
        return FilenameDecoder::Encoding::EucKr;
    }
    return FilenameDecoder::Encoding::ShiftJis;  // Japanese, and the others as before
}

}  // namespace tsuzuku
