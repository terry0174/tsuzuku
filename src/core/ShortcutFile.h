#pragma once

#include <QByteArray>
#include <QJsonObject>
#include <QString>

#include <optional>

namespace tsuzuku {

// The file of keyboard shortcuts exported and imported (docs/project_plan.md,
// 快速鍵設定介面特性; M15): JSON with its format and version (2 since M26,
// for the arrays of keys; 3 since M26.5, the names of 1.2.0), and the
// shortcuts as settings.json has them (keyboard_shortcuts: those changed, so
// that a later version's new defaults apply to the others; with their
// version since M26.5, which the shortcuts of versions 1 and 2 do not have:
// KeyboardShortcutManager::Load() converts them).
QByteArray WriteShortcutFile(const QJsonObject& shortcuts);

// What is wrong with a file that has no shortcuts to import.
enum class ShortcutFileError {
    CannotRead,   // not opened
    Folder,       // a folder, not a file
    TooLarge,     // larger than kMaxShortcutFileSize: not read
    NotJson,      // not read as JSON
    NoShortcuts,  // no keyboard_shortcuts object in it
};

// The largest file of shortcuts read, as the bookmarks' (M18-R1): a video
// chosen by mistake is refused unread, not read into memory to be found no
// JSON.
inline constexpr qint64 kMaxShortcutFileSize = qint64(16) << 20;

// The shortcuts of such a file, or of settings.json itself (its
// keyboard_shortcuts). A byte order mark at its start is skipped (Notepad,
// PowerShell's Set-Content -Encoding utf8). Nothing, with what is wrong in
// error, when it has none.
std::optional<QJsonObject> ReadShortcutFile(const QByteArray& content,
                                            ShortcutFileError* error = nullptr);
// The same of the file at path, unless it cannot be read or is larger than
// kMaxShortcutFileSize. When it has none, reason says why (in English, for
// the log; when it cannot be read, as the system says it).
std::optional<QJsonObject> ReadShortcutFileAt(const QString& path,
                                              ShortcutFileError* error = nullptr,
                                              QString* reason = nullptr);

}  // namespace tsuzuku
