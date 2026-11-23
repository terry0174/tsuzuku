#pragma once

#include <QByteArray>
#include <QJsonObject>

#include <optional>

namespace tsuzuku {

// The file of keyboard shortcuts exported and imported (docs/project_plan.md,
// 快速鍵設定介面特性; M15): JSON with its format and version, and the
// shortcuts as settings.json has them (keyboard_shortcuts: those changed, so
// that a later version's new defaults apply to the others).
QByteArray WriteShortcutFile(const QJsonObject& shortcuts);

// What is wrong with a file that has no shortcuts to import.
enum class ShortcutFileError {
    NotJson,      // not read as JSON
    NoShortcuts,  // no keyboard_shortcuts object in it
};

// The shortcuts of such a file, or of settings.json itself (its
// keyboard_shortcuts). A byte order mark at its start is skipped (Notepad,
// PowerShell's Set-Content -Encoding utf8). Nothing, with what is wrong in
// error, when it has none.
std::optional<QJsonObject> ReadShortcutFile(const QByteArray& content,
                                            ShortcutFileError* error = nullptr);

}  // namespace tsuzuku
