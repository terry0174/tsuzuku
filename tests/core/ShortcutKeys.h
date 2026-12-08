#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QKeySequence>
#include <QList>
#include <QString>

#include <algorithm>
#include <iterator>
#include <map>
#include <utility>

#include "core/KeyAction.h"
#include "core/KeyboardShortcutManager.h"

namespace tsuzuku {

// For the round trips of the keyboard shortcuts through settings.json and
// the shortcut file (docs/milestones/M26-shortcuts-and-mouse.md, 設計重點
// 1.6): keys of every kind for every action, none, one or more.

// The keys of each action of each context.
using ShortcutsOfEveryAction = std::map<std::pair<KeyContext, KeyAction>, QList<QKeySequence>>;

inline QList<KeyContext> EveryKeyContext()
{
    return {KeyContext::Global, KeyContext::PreviewMode, KeyContext::ThumbnailMode,
            KeyContext::ReadingMode, KeyContext::Animation};
}

// count keys, those of every kind first: with modifiers, of the keypad, the
// punctuation, also what the text of keys uses itself ("," between the keys
// of a chord, "+" between the modifiers, ";" between keys in a list), Space,
// F keys, chords; then letters and digits with modifiers. None is another
// or starts as another does: an action can have any of them with any others,
// none conflicting. Fewer when there are not that many.
inline QList<QKeySequence> KeysOfEveryKind(qsizetype count)
{
    static const char* const kEveryKind[] = {
        // Modifiers
        "Ctrl+Alt+A", "Alt+Shift+B", "Meta+C", "Ctrl+Alt+Shift+D", "Meta+Ctrl+E", "Shift+F",
        // The keypad
        "Num+9", "Num++", "Num+-", "Num+*", "Num+/", "Num+.", "Num+5", "Ctrl+Num++", "Ctrl+Num+-",
        "Alt+Num+0",
        // Punctuation
        ",", ".", "[", "]", "\\", "=", "-", "+", ";", "'", "/", "`", "Ctrl+,", "Ctrl+.", "Alt+[",
        "Alt+]", "Ctrl+\\", "Ctrl+=", "Ctrl+-", "Ctrl++", "Alt++", "Shift+,",
        "Ctrl+Shift+=", "Ctrl+;",
        // Space, F keys
        "Space", "Ctrl+Space", "Shift+Space", "F1", "F12", "Ctrl+F4", "Shift+F10", "Alt+F24",
        // Chords
        "Ctrl+K, Ctrl+E", "Ctrl+J, ,", "Ctrl+Alt+K, Ctrl+Alt+L, Ctrl+Alt+M",
        // Others
        "Return", "Alt+Return", "Esc", "Backspace", "Del", "Ins", "Home", "End", "PgUp", "PgDown",
        "Left", "Right", "Up", "Down", "Tab", "Ctrl+Tab"};
    static const char* const kModifiers[] = {"Ctrl+Alt+",   "Ctrl+Alt+Shift+", "Meta+",
                                             "Meta+Shift+", "Meta+Ctrl+",      "Meta+Alt+"};
    static const char kKeys[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";

    QList<QKeySequence> keys;
    const auto add = [&keys, count](const QString& text) {
        const QKeySequence key = QKeySequence::fromString(text, QKeySequence::PortableText);
        const bool overlaps =
            std::any_of(keys.cbegin(), keys.cend(), [&key](const QKeySequence& other) {
                return key.matches(other) != QKeySequence::NoMatch ||
                       other.matches(key) != QKeySequence::NoMatch;
            });
        if (keys.size() < count && !overlaps) {
            keys.append(key);
        }
    };
    for (const char* text : kEveryKind) {
        add(QString::fromLatin1(text));
    }
    for (const char* modifiers : kModifiers) {
        for (auto key = std::cbegin(kKeys); key != std::cend(kKeys) - 1; ++key) {
            add(QString::fromLatin1(modifiers) + QChar::fromLatin1(*key));
        }
    }
    return keys;
}

// Keys for every action of every context, of KeysOfEveryKind(), none of
// them used twice: none, one, two, three in turn.
inline ShortcutsOfEveryAction KeysForEveryAction()
{
    QList<std::pair<KeyContext, KeyAction>> actions;
    const KeyboardShortcutManager manager;
    for (const KeyContext context : EveryKeyContext()) {
        for (const auto& [action, sequences] : manager.GetAllShortcuts(context)) {
            actions.append({context, action});
        }
    }
    qsizetype needed = 0;
    for (qsizetype i = 0; i < actions.size(); ++i) {
        needed += i % (KeyboardShortcutManager::kMaxShortcuts + 1);
    }
    const QList<QKeySequence> keys = KeysOfEveryKind(needed);
    ShortcutsOfEveryAction shortcuts;
    qsizetype next = 0;
    for (qsizetype i = 0; i < actions.size(); ++i) {
        const qsizetype count =
            std::min(i % (KeyboardShortcutManager::kMaxShortcuts + 1), keys.size() - next);
        shortcuts[actions[i]] = keys.mid(next, count);
        next += count;
    }
    return shortcuts;
}

// keyboard_shortcuts as settings.json and the shortcut file have it
// (docs/project_plan.md, 設定項目): the actions whose keys are not their
// defaults, by context and action names; an empty string for none, a string
// for one key, an array for more, as PortableText. With this version's
// version (M26.5), unless there are none.
inline QJsonObject SettingsOf(const ShortcutsOfEveryAction& shortcuts)
{
    QJsonObject settings;
    for (const auto& [where, sequences] : shortcuts) {
        const auto& [context, action] = where;
        if (sequences == KeyboardShortcutManager::GetDefaultShortcuts(context, action)) {
            continue;
        }
        QJsonValue value = QString();
        if (sequences.size() == 1) {
            value = sequences[0].toString(QKeySequence::PortableText);
        } else if (sequences.size() > 1) {
            QJsonArray texts;
            for (const QKeySequence& sequence : sequences) {
                texts.append(sequence.toString(QKeySequence::PortableText));
            }
            value = texts;
        }
        QJsonObject actions = settings.value(KeyContextName(context)).toObject();
        actions.insert(KeyActionName(action), value);
        settings.insert(KeyContextName(context), actions);
    }
    if (!settings.isEmpty()) {
        settings.insert(QStringLiteral("version"), KeyboardShortcutManager::kVersion);
    }
    return settings;
}

}  // namespace tsuzuku
