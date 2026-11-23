#include "core/ShortcutFile.h"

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
        {QStringLiteral("version"), 1},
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

}  // namespace tsuzuku
