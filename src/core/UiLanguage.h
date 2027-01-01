#pragma once

#include <optional>

#include <QString>
#include <QStringList>

#include "archive/FilenameDecoder.h"

namespace tsuzuku {

// The interface's languages (docs/milestones/M33-interface-languages.md,
// 設計重點 1、2). The setting ui.language is "system", "en", "zh-TW" or
// "zh-CN"; "system" stands for the system's language, resolved at start.

// The languages Tsuzuku has: English, in which the texts are written, then
// those with a translation built in (:/i18n/tsuzuku_<locale>.qm).
QStringList AvailableUiLanguages();

// A language's name in its own words: "English", "繁體中文", "简体中文".
QString UiLanguageName(const QString& language);

// The system's preferred languages, the first first (QLocale::system().
// uiLanguages()); the ones set for testing while they are set.
QStringList SystemPreferredLanguages();
void SetSystemLanguagesForTesting(std::optional<QStringList> languages);

// The first of the preferred languages that is available, English when none
// is. Chinese by its script, or else its country: zh-Hant, Taiwan, Hong Kong
// and Macao are zh-TW; zh-Hans, the other countries and zh alone are zh-CN.
QString SystemUiLanguage(const QStringList& preferred, const QStringList& available);

// The language the interface uses for the setting: "system" resolved as
// above; a language without its translation, English.
QString EffectiveUiLanguage(const QString& setting, const QStringList& preferred,
                            const QStringList& available);
// The same with the system's preferred languages and those available.
QString EffectiveUiLanguage(const QString& setting);

// A new settings file's fallback encoding of the names in archives, by the
// system's language (the first preferred): Traditional Chinese Big5,
// Simplified Chinese GBK, Japanese Shift-JIS, Korean EUC-KR; Shift-JIS for
// the others, as before.
FilenameDecoder::Encoding FallbackEncodingForSystem(const QStringList& preferred);

}  // namespace tsuzuku
