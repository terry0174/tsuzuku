#include "core/ShortcutFile.h"

#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>

namespace tsuzuku {

namespace {

const QString kShortcuts = QStringLiteral("keyboard_shortcuts");
constexpr char kByteOrderMark[] = "\xEF\xBB\xBF";

}  // namespace

QByteArray WriteShortcutFile(const QJsonObject& shortcuts)
{
    const QJsonObject file{
        {QStringLiteral("format"), QStringLiteral("tsuzuku-keyboard-shortcuts")},
        // 2 since M26: a value can be an array of keys. 3 since M26.5: the
        // names of 1.2.0, the shortcuts with their version (keyboard_shortcuts
        // .version), which tells KeyboardShortcutManager::Load() whether to
        // convert them. Not checked when read.
        {QStringLiteral("version"), 3},
        {kShortcuts, shortcuts},
    };
    return QJsonDocument(file).toJson(QJsonDocument::Indented);
}

std::optional<QJsonObject> ReadShortcutFile(const QByteArray& content, ShortcutFileError* error)
{
    const QByteArray json = content.startsWith(kByteOrderMark)
                                ? content.mid(qsizetype(sizeof(kByteOrderMark)) - 1)
                                : content;
    QJsonParseError parse_error{};
    const QJsonDocument document = QJsonDocument::fromJson(json, &parse_error);
    if (parse_error.error != QJsonParseError::NoError) {
        if (error != nullptr) {
            *error = ShortcutFileError::NotJson;
        }
        return std::nullopt;
    }
    const QJsonValue shortcuts = document.object().value(kShortcuts);
    if (!document.isObject() || !shortcuts.isObject()) {
        if (error != nullptr) {
            *error = ShortcutFileError::NoShortcuts;
        }
        return std::nullopt;
    }
    return shortcuts.toObject();
}

std::optional<QJsonObject> ReadShortcutFileAt(const QString& path, ShortcutFileError* error,
                                              QString* reason)
{
    const auto refuse = [error, reason](ShortcutFileError why, const QString& message) {
        if (error != nullptr) {
            *error = why;
        }
        if (reason != nullptr) {
            *reason = message;
        }
        return std::nullopt;
    };
    if (QFileInfo(path).isDir()) {
        return refuse(ShortcutFileError::Folder, QStringLiteral("it is a folder"));
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        return refuse(ShortcutFileError::CannotRead, file.errorString());
    }
    const qint64 size = file.size();
    if (size > kMaxShortcutFileSize) {
        return refuse(ShortcutFileError::TooLarge,
                      QStringLiteral("%1 bytes, more than %2").arg(size).arg(kMaxShortcutFileSize));
    }
    // As much as it had then, not more if it grows meanwhile.
    const QByteArray content = file.read(size);
    if (file.error() != QFileDevice::NoError) {
        return refuse(ShortcutFileError::CannotRead, file.errorString());
    }
    ShortcutFileError content_error = ShortcutFileError::NotJson;
    std::optional<QJsonObject> shortcuts = ReadShortcutFile(content, &content_error);
    if (!shortcuts) {
        return refuse(content_error, content_error == ShortcutFileError::NotJson
                                         ? QStringLiteral("not JSON")
                                         : QStringLiteral("no keyboard_shortcuts in it"));
    }
    return shortcuts;
}

}  // namespace tsuzuku
