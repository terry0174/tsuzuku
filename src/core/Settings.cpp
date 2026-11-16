#include "core/Settings.h"

#include <cmath>
#include <initializer_list>
#include <utility>

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QList>
#include <QSaveFile>

namespace tsuzuku {

namespace {

const QString kLanguage = QStringLiteral("ui.language");
const QString kWindowGeometry = QStringLiteral("ui.window_geometry");
const QString kLogLevel = QStringLiteral("diagnostics.log_level");
const QString kMaxLogFiles = QStringLiteral("diagnostics.max_log_files");
const QString kFontSize = QStringLiteral("ui.font_size");
const QString kTheme = QStringLiteral("ui.theme");
const QString kSortKey = QStringLiteral("viewer.sort.key");
const QString kSortDescending = QStringLiteral("viewer.sort.descending");
const QString kLastLocationHost = QStringLiteral("viewer.last_location.host");
const QString kLastLocationInner = QStringLiteral("viewer.last_location.inner");
const QString kThumbnailSize = QStringLiteral("viewer.thumbnail_mode.thumbnail_size");
const QString kMaxImageMegapixels = QStringLiteral("performance.max_image_megapixels");
const QString kThreadCount = QStringLiteral("performance.thread_count");
const QString kKeyboardShortcuts = QStringLiteral("keyboard_shortcuts");

constexpr int kDefaultMaxLogFiles = 10;
constexpr int kLargestMaxLogFiles = 100;
constexpr int kSmallestFontSize = 8;
constexpr int kLargestFontSize = 32;
constexpr int kDefaultThumbnailSize = 200;
constexpr int kSmallestThumbnailSize = 64;
constexpr int kLargestThumbnailSize = 512;
constexpr int kDefaultMaxImageMegapixels = 100;
constexpr int kSmallestMaxImageMegapixels = 10;
constexpr int kLargestMaxImageMegapixels = 1000;
constexpr int kLargestThreadCount = 64;

bool IsOneOf(const QJsonValue& value, std::initializer_list<const char*> allowed)
{
    if (!value.isString()) {
        return false;
    }
    const QString text = value.toString();
    for (const char* item : allowed) {
        if (text == QLatin1String(item)) {
            return true;
        }
    }
    return false;
}

bool IsLanguage(const QJsonValue& value)
{
    return IsOneOf(value, {"zh-TW", "en"});
}

bool IsBase64(const QJsonValue& value)
{
    return value.isString() &&
           QByteArray::fromBase64Encoding(value.toString().toLatin1(),
                                          QByteArray::AbortOnBase64DecodingErrors)
                   .decodingStatus == QByteArray::Base64DecodingStatus::Ok;
}

bool IsLogLevel(const QJsonValue& value)
{
    return IsOneOf(value, {"debug", "info", "warning"});
}

// A whole number from low to high.
bool IsWholeNumber(const QJsonValue& value, int low, int high)
{
    if (!value.isDouble()) {
        return false;
    }
    const double number = value.toDouble();
    return number == std::floor(number) && number >= low && number <= high;
}

bool IsMaxLogFiles(const QJsonValue& value)
{
    return IsWholeNumber(value, 1, kLargestMaxLogFiles);
}

bool IsFontSize(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, 0) || IsWholeNumber(value, kSmallestFontSize, kLargestFontSize);
}

bool IsTheme(const QJsonValue& value)
{
    return IsOneOf(value, {"dark", "light", "system"});
}

bool IsThumbnailSize(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestThumbnailSize, kLargestThumbnailSize);
}

bool IsMaxImageMegapixels(const QJsonValue& value)
{
    return IsWholeNumber(value, kSmallestMaxImageMegapixels, kLargestMaxImageMegapixels);
}

bool IsThreadCount(const QJsonValue& value)
{
    return IsWholeNumber(value, 0, kLargestThreadCount);
}

bool IsSortKey(const QJsonValue& value)
{
    return IsOneOf(value, {"name", "modified", "size"});
}

bool IsBool(const QJsonValue& value)
{
    return value.isBool();
}

bool IsString(const QJsonValue& value)
{
    return value.isString();
}

bool IsObject(const QJsonValue& value)
{
    return value.isObject();
}

// A setting this version knows: where it is, its default and how to check it.
struct KnownKey {
    QString path;
    QJsonValue default_value;
    bool (*is_valid)(const QJsonValue&);
};

const QList<KnownKey>& KnownKeys()
{
    static const QList<KnownKey> keys{
        {kLanguage, QStringLiteral("zh-TW"), IsLanguage},
        {kWindowGeometry, QString(), IsBase64},
        {kLogLevel, QStringLiteral("info"), IsLogLevel},
        {kMaxLogFiles, kDefaultMaxLogFiles, IsMaxLogFiles},
        {kFontSize, 0, IsFontSize},
        {kTheme, QStringLiteral("dark"), IsTheme},
        {kSortKey, QStringLiteral("name"), IsSortKey},
        {kSortDescending, false, IsBool},
        {kLastLocationHost, QString(), IsString},
        {kLastLocationInner, QString(), IsString},
        {kThumbnailSize, kDefaultThumbnailSize, IsThumbnailSize},
        {kMaxImageMegapixels, kDefaultMaxImageMegapixels, IsMaxImageMegapixels},
        {kThreadCount, 0, IsThreadCount},
        {kKeyboardShortcuts, QJsonObject(), IsObject},
    };
    return keys;
}

// Value at a dotted path such as "ui.language"; undefined when missing.
QJsonValue ValueAt(const QJsonObject& root, const QString& path)
{
    QJsonValue value = root;
    for (const QString& key : path.split(QLatin1Char('.'))) {
        if (!value.isObject()) {
            return QJsonValue(QJsonValue::Undefined);
        }
        value = value.toObject().value(key);
    }
    return value;
}

// Sets the value at a dotted path, creating the objects on the way. An
// undefined value removes the key.
void SetValueAt(QJsonObject& root, QStringView path, const QJsonValue& value)
{
    const qsizetype dot = path.indexOf(QLatin1Char('.'));
    if (dot < 0) {
        if (value.isUndefined()) {
            root.remove(path.toString());
        } else {
            root.insert(path.toString(), value);
        }
        return;
    }
    const QString key = path.left(dot).toString();
    QJsonObject child = root.value(key).toObject();
    SetValueAt(child, path.mid(dot + 1), value);
    root.insert(key, child);
}

// The stored value when it is valid, otherwise the default.
QJsonValue ValidValue(const QJsonObject& root, const QString& path)
{
    for (const KnownKey& key : KnownKeys()) {
        if (key.path == path) {
            const QJsonValue value = ValueAt(root, path);
            return key.is_valid(value) ? value : key.default_value;
        }
    }
    return {};
}

// A JSON value in short form for messages.
QString Describe(const QJsonValue& value)
{
    switch (value.type()) {
        case QJsonValue::String:
            return QLatin1Char('"') + value.toString() + QLatin1Char('"');
        case QJsonValue::Double:
            return QString::number(value.toDouble());
        case QJsonValue::Bool:
            return value.toBool() ? QStringLiteral("true") : QStringLiteral("false");
        case QJsonValue::Null:
            return QStringLiteral("null");
        case QJsonValue::Array:
            return QStringLiteral("[...]");
        case QJsonValue::Object:
            return QStringLiteral("{...}");
        case QJsonValue::Undefined:
            break;
    }
    return QStringLiteral("undefined");
}

}  // namespace

Settings::Settings(QString file_path) : file_path_(std::move(file_path)) {}

Settings::LoadResult Settings::Load()
{
    LoadResult result;
    root_ = {};
    save_refused_ = false;
    loaded_ = true;

    const QFileInfo info(file_path_);
    if (!info.exists()) {
        return result;
    }
    result.file_existed = true;
    const QString native_path = QDir::toNativeSeparators(file_path_);

    QFile file(file_path_);
    if (info.isDir() || !file.open(QIODevice::ReadOnly)) {
        result.warnings << QStringLiteral(
                               "cannot read the settings file %1 (%2); using the defaults and "
                               "not saving, so that the file is not replaced")
                               .arg(native_path, info.isDir() ? QStringLiteral("it is a folder")
                                                              : file.errorString());
        save_refused_ = true;
        return result;
    }

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parse_error);
    file.close();
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        const QString reason = parse_error.error != QJsonParseError::NoError
                                   ? QStringLiteral("%1 at offset %2")
                                         .arg(parse_error.errorString())
                                         .arg(parse_error.offset)
                                   : QStringLiteral("the top level is not a JSON object");
        const QString stamp =
            QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
        QString backup = file_path_ + QStringLiteral(".bad-") + stamp;
        for (int n = 2; QFileInfo::exists(backup); ++n) {
            backup = file_path_ + QStringLiteral(".bad-") + stamp + QStringLiteral("-%1").arg(n);
        }
        if (QFile::rename(file_path_, backup)) {
            result.backup_file = backup;
            result.warnings << QStringLiteral(
                                   "the settings file %1 is not valid (%2); it was renamed to %3 "
                                   "and the defaults are used")
                                   .arg(native_path, reason, QDir::toNativeSeparators(backup));
        } else {
            result.warnings << QStringLiteral(
                                   "the settings file %1 is not valid (%2) and cannot be renamed; "
                                   "using the defaults and not saving, so that the file is not "
                                   "replaced")
                                   .arg(native_path, reason);
            save_refused_ = true;
        }
        return result;
    }

    root_ = document.object();
    for (const KnownKey& key : KnownKeys()) {
        const QJsonValue value = ValueAt(root_, key.path);
        if (!value.isUndefined() && !key.is_valid(value)) {
            result.warnings << QStringLiteral(
                                   "setting %1 has an invalid value %2; using the default")
                                   .arg(key.path, Describe(value));
            SetValueAt(root_, key.path, QJsonValue(QJsonValue::Undefined));
        }
    }
    return result;
}

bool Settings::Save(QString* error)
{
    const auto fail = [error](const QString& message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    if (!loaded_) {
        return fail(QStringLiteral("the settings were not loaded, so the file is not replaced"));
    }
    if (save_refused_) {
        return fail(QStringLiteral("the settings file could not be read, so it is not replaced"));
    }
    // Write every known key, so that the file shows all the settings.
    for (const KnownKey& key : KnownKeys()) {
        SetValueAt(root_, key.path, ValidValue(root_, key.path));
    }
    const QString folder = QFileInfo(file_path_).absolutePath();
    if (!QDir().mkpath(folder)) {
        return fail(
            QStringLiteral("cannot create the folder %1").arg(QDir::toNativeSeparators(folder)));
    }
    QSaveFile file(file_path_);
    if (!file.open(QIODevice::WriteOnly)) {
        return fail(file.errorString());
    }
    file.write(QJsonDocument(root_).toJson(QJsonDocument::Indented));
    if (!file.commit()) {
        return fail(file.errorString());
    }
    return true;
}

QString Settings::GetLanguage() const
{
    return ValidValue(root_, kLanguage).toString();
}

void Settings::SetLanguage(const QString& language)
{
    SetValueAt(root_, kLanguage, language);
}

QByteArray Settings::GetWindowGeometry() const
{
    return QByteArray::fromBase64(ValidValue(root_, kWindowGeometry).toString().toLatin1());
}

void Settings::SetWindowGeometry(const QByteArray& geometry)
{
    SetValueAt(root_, kWindowGeometry, QString::fromLatin1(geometry.toBase64()));
}

LogLevel Settings::GetLogLevel() const
{
    const QString level = ValidValue(root_, kLogLevel).toString();
    if (level == QLatin1String("debug")) {
        return LogLevel::Debug;
    }
    if (level == QLatin1String("warning")) {
        return LogLevel::Warning;
    }
    return LogLevel::Info;
}

int Settings::GetMaxLogFiles() const
{
    return ValidValue(root_, kMaxLogFiles).toInt();
}

int Settings::GetFontSize() const
{
    return ValidValue(root_, kFontSize).toInt();
}

ThemePreference Settings::GetTheme() const
{
    const QString theme = ValidValue(root_, kTheme).toString();
    if (theme == QLatin1String("light")) {
        return ThemePreference::Light;
    }
    if (theme == QLatin1String("system")) {
        return ThemePreference::System;
    }
    return ThemePreference::Dark;
}

SortOptions Settings::GetSortOptions() const
{
    SortOptions sort;
    const QString key = ValidValue(root_, kSortKey).toString();
    if (key == QLatin1String("modified")) {
        sort.key = SortKey::Modified;
    } else if (key == QLatin1String("size")) {
        sort.key = SortKey::Size;
    }
    sort.descending = ValidValue(root_, kSortDescending).toBool();
    return sort;
}

void Settings::SetSortOptions(const SortOptions& sort)
{
    QString key = QStringLiteral("name");
    if (sort.key == SortKey::Modified) {
        key = QStringLiteral("modified");
    } else if (sort.key == SortKey::Size) {
        key = QStringLiteral("size");
    }
    SetValueAt(root_, kSortKey, key);
    SetValueAt(root_, kSortDescending, sort.descending);
}

VfsPath Settings::GetLastLocation() const
{
    return VfsPath{ValidValue(root_, kLastLocationHost).toString(),
                   ValidValue(root_, kLastLocationInner).toString()};
}

void Settings::SetLastLocation(const VfsPath& location)
{
    SetValueAt(root_, kLastLocationHost, location.host);
    SetValueAt(root_, kLastLocationInner, location.inner);
}

int Settings::GetThumbnailSize() const
{
    return ValidValue(root_, kThumbnailSize).toInt();
}

int Settings::GetMaxImageMegapixels() const
{
    return ValidValue(root_, kMaxImageMegapixels).toInt();
}

int Settings::GetThreadCount() const
{
    return ValidValue(root_, kThreadCount).toInt();
}

QJsonObject Settings::GetKeyboardShortcuts() const
{
    return ValidValue(root_, kKeyboardShortcuts).toObject();
}

}  // namespace tsuzuku
