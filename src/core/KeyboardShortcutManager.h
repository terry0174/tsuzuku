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

// An action with a key that collides with the one being checked.
struct ShortcutConflict {
    KeyContext context;
    KeyAction action;
};

// What loading the shortcuts left out or changed (M15): for the log
// (LoadFromSettings()), and for what an import tells the user.
struct ShortcutLoadIssue {
    enum class Kind {
        UnknownContext,     // name: the context's, not known
        NotAnObject,        // name: the context's, whose value is not an object
        UnknownAction,      // name: an action the context does not have
        NotAStringOrArray,  // name: the action's, its defaults kept
        // name, value: a key as written, left out: not a key sequence, or in
        // an array not a string (value as JSON) or empty. With no other key
        // there, the defaults kept.
        NotAKeySequence,
        // name, value: a key of an array that repeats an earlier one, or
        // starts as one does; left out (M26)
        Repeated,
        // name, value: the keys of an array after the first kMaxShortcuts,
        // left out (QKeySequence::listToString(), M26)
        TooManyKeys,
        // context, action (name): a change back to its defaults, as
        // other_context, other_action (a change too) has value, one of its keys
        Conflict,
        // context, action (name): value, one of its defaults, taken by
        // other_context, other_action (a change); its other keys stay
        // (M9.5-R3, M26)
        DefaultTaken,
    };
    Kind kind = Kind::UnknownContext;
    QString name;   // in keyboard_shortcuts: "global", or "global.refresh"
    QString value;  // a key, as written (PortableText)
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
// An action has up to kMaxShortcuts keys, in order (M26). The rules, for each
// key: it is used once per context, and a mode's key may not also be global
// (both would be active and Qt would trigger neither); different modes may
// share keys.
class KeyboardShortcutManager : public QObject {
    Q_OBJECT

public:
    // The keys an action may have (M26, 待確認問題 4).
    static constexpr int kMaxShortcuts = 3;

    explicit KeyboardShortcutManager(QObject* parent = nullptr);

    // Applies the shortcuts the user changed, on the defaults: those of
    // settings.json (keyboard_shortcuts), or of a file imported (M15). An
    // action's value is its key, an array of its keys (M26), or an empty
    // string for none. Unknown names and values that are not key sequences
    // are skipped, keeping the defaults; so are the keys of an array that are
    // not key sequences, there twice, or after the first kMaxShortcuts, the
    // others used. A change with a default key of an action not changed
    // keeps it, that action losing that key (M9.5-R3); of two changes with
    // one key, one goes back to its defaults. Says what was left out or
    // changed, in the order of the object.
    QList<ShortcutLoadIssue> Load(const QJsonObject& shortcuts);
    // Load(), with what it left out or changed as warnings (in English, for
    // the log).
    QStringList LoadFromSettings(const QJsonObject& shortcuts);
    // What issue says, in English, for the log.
    static QString Describe(const ShortcutLoadIssue& issue);
    // The shortcuts that differ from the defaults, for settings.json
    // (keyboard_shortcuts): by context and action names, as PortableText; an
    // action without keys is an empty string, with one key a string, with
    // more an array (M26). LoadFromSettings() reads it back. The entries of
    // previous that this version does not know (from a newer one) are kept;
    // the ones it knows follow the manager.
    QJsonObject SaveToSettings(const QJsonObject& previous = {}) const;

    // The keys of action in context before any change, in order; none for
    // an action without.
    static QList<QKeySequence> GetDefaultShortcuts(KeyContext context, KeyAction action);

    // A QAction for action in context, parented to parent, with its keys.
    // Global actions work in the whole window (Qt::WindowShortcut), mode
    // actions only in their view (Qt::WidgetWithChildrenShortcut): add the
    // action to the main window or to the view with QWidget::addAction().
    QAction* CreateAction(KeyContext context, KeyAction action, QObject* parent);

    // Gives action in context these keys, in this order: the first is the
    // one menus show; none removes them. False, changing nothing, when the
    // action is not in this context, for more than kMaxShortcuts keys, an
    // empty one, two of them conflicting, or one conflicting with another
    // action's.
    bool SetShortcuts(KeyContext context, KeyAction action, const QList<QKeySequence>& sequences);
    // Removes the keys of action in context that conflict with sequence: it,
    // or one starting the same way. Its other keys stay.
    void RemoveShortcut(KeyContext context, KeyAction action, const QKeySequence& sequence);

    // The keys of action in context, in order.
    QList<QKeySequence> GetShortcuts(KeyContext context, KeyAction action) const;
    // The first of them, the one menus show; empty for none.
    QKeySequence GetShortcut(KeyContext context, KeyAction action) const;
    // The action in context with sequence as one of its keys.
    std::optional<KeyAction> GetAction(KeyContext context, const QKeySequence& sequence) const;

    // The actions with a key that is sequence where it would also work in
    // context, or that starts the same way; exclude is the action being
    // changed, all its keys.
    QList<ShortcutConflict> GetConflicts(KeyContext context, const QKeySequence& sequence,
                                         std::optional<KeyAction> exclude = std::nullopt) const;

    void ResetToDefaults();
    void ResetContext(KeyContext context);

    // Every action of a context with its keys, including those without.
    std::map<KeyAction, QList<QKeySequence>> GetAllShortcuts(KeyContext context) const;

    // For a view's own key handling, where only keys no shortcut took come:
    // the "+" of the keypad as the "=" beside Backspace, with the same
    // modifiers (M23). Qt, finding no shortcut for a key of the keypad, looks
    // again without the keypad: its "-" is then Ctrl+-, the default of zooming
    // out, but its "+" is Ctrl++, not Ctrl+= of zooming in. Triggers the
    // action of actions (a view's, enabled) with that as one of its keys;
    // false, doing nothing, for any other key or when none has it.
    static bool TriggerKeypadPlus(const std::map<KeyAction, QAction*>& actions,
                                  const QKeyEvent& event);

signals:
    void ShortcutChanged(tsuzuku::KeyContext context, tsuzuku::KeyAction action);

private:
    using Bindings = std::map<KeyContext, std::map<KeyAction, QList<QKeySequence>>>;

    static QList<ShortcutConflict> FindConflicts(const Bindings& bindings, KeyContext context,
                                                 const QKeySequence& sequence,
                                                 std::optional<KeyAction> exclude);
    // Applies new bindings, updating the actions and signalling what changed.
    void Apply(const Bindings& bindings);

    Bindings bindings_;
    std::map<std::pair<KeyContext, KeyAction>, QList<QPointer<QAction>>> actions_;
};

}  // namespace tsuzuku
