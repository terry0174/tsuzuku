#pragma once

#include <QJsonObject>
#include <QKeySequence>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QStringList>

#include <map>
#include <optional>
#include <utility>

#include "core/KeyAction.h"

class QAction;
class QKeyEvent;

namespace tsuzuku {

// An action whose shortcut collides with the one being checked.
struct ShortcutConflict {
    KeyContext context;
    KeyAction action;
};

// What loading the shortcuts left out or changed (M15): for the log
// (LoadFromSettings()), and for what an import tells the user.
struct ShortcutLoadIssue {
    enum class Kind {
        UnknownContext,   // name: the context's, not known
        NotAnObject,      // name: the context's, whose value is not an object
        UnknownAction,    // name: an action the context does not have
        NotAString,       // name: the action's, its default kept
        NotAKeySequence,  // name, value: what is written, the default kept
        // context, action (name): a change back to its default, as
        // other_context, other_action (a change too) has value
        Conflict,
        // context, action (name): no shortcut now, other_context,
        // other_action (a change) took value, its default (M9.5-R3)
        DefaultTaken,
    };
    Kind kind = Kind::UnknownContext;
    QString name;   // in keyboard_shortcuts: "global", or "global.refresh"
    QString value;  // the key, as written (PortableText)
    KeyContext context = KeyContext::Global;
    KeyAction action = KeyAction::Quit;
    KeyContext other_context = KeyContext::Global;
    KeyAction other_action = KeyAction::Quit;
};

// The keyboard shortcuts of every action in every context (docs/project_plan.md,
// 快速鍵管理系統). Starts with the defaults; the user's changes come from
// settings.json (keyboard_shortcuts). The views do not handle keys themselves:
// they connect to the QActions made here, whose shortcuts follow every change.
//
// The rules: a shortcut is used once per context, and a mode's shortcut may
// not also be global (both would be active and Qt would trigger neither);
// different modes may share shortcuts.
class KeyboardShortcutManager : public QObject {
    Q_OBJECT

public:
    explicit KeyboardShortcutManager(QObject* parent = nullptr);

    // Applies the shortcuts the user changed, on the defaults: those of
    // settings.json (keyboard_shortcuts), or of a file imported (M15). An
    // empty string removes a shortcut. Unknown names and values that are not
    // key sequences are skipped, keeping the default. A change with the key
    // of an action not changed keeps it, that action having none (M9.5-R3);
    // of two changes with one key, one goes back to its default. Says what
    // was left out or changed, in the order of the object.
    QList<ShortcutLoadIssue> Load(const QJsonObject& shortcuts);
    // Load(), with what it left out or changed as warnings (in English, for
    // the log).
    QStringList LoadFromSettings(const QJsonObject& shortcuts);
    // What issue says, in English, for the log.
    static QString Describe(const ShortcutLoadIssue& issue);
    // The shortcuts that differ from the defaults, for settings.json
    // (keyboard_shortcuts): by context and action names, as PortableText; a
    // removed shortcut is an empty string. LoadFromSettings() reads it back.
    // The entries of previous that this version does not know (from a newer
    // one) are kept; the ones it knows follow the manager.
    QJsonObject SaveToSettings(const QJsonObject& previous = {}) const;

    // The shortcut of action in context before any change; empty for none.
    static QKeySequence GetDefaultShortcut(KeyContext context, KeyAction action);

    // A QAction for action in context, parented to parent, with its shortcut.
    // Global actions work in the whole window (Qt::WindowShortcut), mode
    // actions only in their view (Qt::WidgetWithChildrenShortcut): add the
    // action to the main window or to the view with QWidget::addAction().
    QAction* CreateAction(KeyContext context, KeyAction action, QObject* parent);

    // False when the action has no shortcut in this context or the sequence
    // conflicts; the old shortcut stays then.
    bool BindShortcut(KeyContext context, KeyAction action, const QKeySequence& sequence);
    void UnbindShortcut(KeyContext context, KeyAction action);

    QKeySequence GetShortcut(KeyContext context, KeyAction action) const;
    std::optional<KeyAction> GetAction(KeyContext context, const QKeySequence& sequence) const;

    // The actions that already use sequence where it would also work in
    // context, or a sequence that starts the same way; exclude is the action
    // being changed.
    QList<ShortcutConflict> GetConflicts(KeyContext context, const QKeySequence& sequence,
                                         std::optional<KeyAction> exclude = std::nullopt) const;

    void ResetToDefaults();
    void ResetContext(KeyContext context);

    // Every action of a context, including those without a shortcut.
    std::map<KeyAction, QKeySequence> GetAllShortcuts(KeyContext context) const;

    // For a view's own key handling, where only keys no shortcut took come:
    // the "+" of the keypad as the "=" beside Backspace, with the same
    // modifiers (M23). Qt, finding no shortcut for a key of the keypad, looks
    // again without the keypad: its "-" is then Ctrl+-, the default of zooming
    // out, but its "+" is Ctrl++, not Ctrl+= of zooming in. Triggers the
    // action of actions (a view's, enabled) whose shortcut that is; false,
    // doing nothing, for any other key or when none has it.
    static bool TriggerKeypadPlus(const std::map<KeyAction, QAction*>& actions,
                                  const QKeyEvent& event);

signals:
    void ShortcutChanged(tsuzuku::KeyContext context, tsuzuku::KeyAction action);

private:
    using Bindings = std::map<KeyContext, std::map<KeyAction, QKeySequence>>;

    static QList<ShortcutConflict> FindConflicts(const Bindings& bindings, KeyContext context,
                                                 const QKeySequence& sequence,
                                                 std::optional<KeyAction> exclude);
    // Applies new bindings, updating the actions and signalling what changed.
    void Apply(const Bindings& bindings);

    Bindings bindings_;
    std::map<std::pair<KeyContext, KeyAction>, QList<QPointer<QAction>>> actions_;
};

}  // namespace tsuzuku
