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

namespace tsuzuku {

// An action with a key that collides with the one being checked.
struct ShortcutConflict {
    KeyContext context;
    KeyAction action;
};

// What loading the shortcuts left out or changed (M15): for the log
// (LoadFromSettings()), and for what an import tells the user; and what it
// converted of an earlier version (M26.5), notes for the log only.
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
        // name ("version"), value: the version, not a number (as JSON); the
        // shortcuts read as this version's (M26.5)
        NotAVersion,
        // A note: name, an action of an earlier version (1.0, 1.1.0), as
        // other_context, other_action now (M26.5, 設計重點 4); value, the key
        // that went there, or empty for all its keys
        Converted,
        // A note: context, action (name), → or ← (value) of the preview
        // mode, without it, as other_context, other_action of an earlier
        // version was changed without it; the key does what it did (M26.5,
        // 設計重點 4.3)
        NotTakenOver,
        // more: the issues after the first kMaxIssues, not listed (CS-05,
        // M31.5); the last one
        MoreIssues,
    };
    Kind kind = Kind::UnknownContext;
    QString name;   // in keyboard_shortcuts: "global", or "global.refresh"
    QString value;  // a key, as written (PortableText)
    KeyContext context = KeyContext::Global;
    KeyAction action = KeyAction::Quit;
    KeyContext other_context = KeyContext::Global;
    KeyAction other_action = KeyAction::Quit;
    // TooManyKeys: the entries of the array after the first kMaxKeysRead,
    // not read; MoreIssues: the issues not listed (CS-05, M31.5)
    qsizetype more = 0;

    // What was converted: for the log, not a warning; nothing left out.
    bool IsNote() const { return kind == Kind::Converted || kind == Kind::NotTakenOver; }
};

// The keyboard shortcuts of every action in every context (docs/project_plan.md,
// 快速鍵管理系統). Starts with the defaults; the user's changes come from
// settings.json (keyboard_shortcuts). The views do not handle keys themselves:
// they connect to the QActions made here, whose shortcuts follow every change.
//
// An action has up to kMaxShortcuts keys, in order (M26). The rules, for each
// key: it is used once among the contexts that work together in a mode
// (ContextsIn(): both would be active and Qt would trigger neither), so a
// mode's key may not also be global, nor a key of the animation's in the
// preview and the reading mode; different modes may share keys. The two
// Enter keys are one (M26-01): the keys have the main one, Return, and the
// actions are triggered by either.
class KeyboardShortcutManager : public QObject {
    Q_OBJECT

public:
    // The keys an action may have (M26, 待確認問題 4).
    static constexpr int kMaxShortcuts = 3;
    // The entries of an action's array read, the issues a load lists (CS-05,
    // M31.5): a file of 16 MiB could have millions, each compared with those
    // before it, each a line of the log and of what an import says.
    static constexpr qsizetype kMaxKeysRead = 32;
    static constexpr qsizetype kMaxIssues = 1000;
    // The version of keyboard_shortcuts this one writes (M26.5): its
    // "version", none before 1.2.0.
    static constexpr int kVersion = 3;

    explicit KeyboardShortcutManager(QObject* parent = nullptr);

    // Applies the shortcuts the user changed, on the defaults: those of
    // settings.json (keyboard_shortcuts), or of a file imported (M15). An
    // action's value is its key, an array of its keys (M26), or an empty
    // string for none. Unknown names and values that are not key sequences
    // are skipped, keeping the defaults; so are the keys of an array that are
    // not key sequences, there twice, or after the first kMaxShortcuts, the
    // others used. A change with a default key of an action not changed
    // keeps it, that action losing that key (M9.5-R3); of two changes with
    // one key, one goes back to its defaults. The keys as Normalized() has
    // them. Those of an earlier version (IsEarlierVersion()) are converted
    // first (M26.5, docs/milestones/M26.5-shared-actions.md, 設計重點 4).
    // Says what was converted, then what was left out or changed, in the
    // order of the object.
    QList<ShortcutLoadIssue> Load(const QJsonObject& shortcuts);
    // Load(), with what it left out or changed as warnings (in English, for
    // the log); what it converted in notes, when given.
    QStringList LoadFromSettings(const QJsonObject& shortcuts, QStringList* notes = nullptr);
    // What issue says, in English, for the log.
    static QString Describe(const ShortcutLoadIssue& issue);
    // Whether shortcuts are of a version before this one, which Load()
    // converts: with shortcuts but no version (1.0, 1.1.0), or a number
    // before kVersion (M26.5). A version that is not a number is this one's.
    static bool IsEarlierVersion(const QJsonObject& shortcuts);
    // The shortcuts that differ from the defaults, for settings.json
    // (keyboard_shortcuts): by context and action names, as PortableText; an
    // action without keys is an empty string, with one key a string, with
    // more an array (M26). With kVersion as "version" (M26.5), unless there
    // are none. LoadFromSettings() reads it back. The entries of previous
    // that this version does not know (from a newer one) are kept, and its
    // newer version; the ones it knows follow the manager. previous of an
    // earlier version is converted first: the names it had not kept.
    QJsonObject SaveToSettings(const QJsonObject& previous = {}) const;

    // The keys of action in context before any change, in order; none for
    // an action without.
    static QList<QKeySequence> GetDefaultShortcuts(KeyContext context, KeyAction action);
    // Whether action is one of context, with a default key or without: those
    // the shortcuts tab lists (M26).
    static bool HasAction(KeyContext context, KeyAction action);
    // The contexts whose actions work where context is, its own first: in a
    // mode the global ones too, and in the preview and the reading mode the
    // animation's (M26.5); for the animation's the global ones. An action is
    // in one of them at most.
    static QList<KeyContext> ContextsIn(KeyContext context);
    // The context of ContextsIn(context) that has action, whose keys it has
    // there: for a mode its own, or the global one (zooming in and out, the
    // folders beside) or the animation's (M26.5); none for an action that
    // does not work there. What the views, the menus and a mouse button (M26)
    // ask by the mode.
    static std::optional<KeyContext> ContextOf(KeyContext context, KeyAction action);

    // A QAction for action where context is, parented to parent, with the
    // keys of ContextOf(context, action): its own, then each with the
    // keypad's Enter for Return (M26-01), which its shortcuts follow. Global
    // actions work in the whole window (Qt::WindowShortcut); those made for a
    // mode, its own or the global and the animation's it has (M26.5), only
    // in its view (Qt::WidgetWithChildrenShortcut): add the action to the
    // main window or to the view with QWidget::addAction().
    QAction* CreateAction(KeyContext context, KeyAction action, QObject* parent);

    // Gives action in context these keys, as Normalized() has them, in this
    // order: the first is the one menus show; none removes them. False,
    // changing nothing, when the action is not in this context, for more
    // than kMaxShortcuts keys, an empty one, two of them conflicting, or one
    // conflicting with another action's.
    bool SetShortcuts(KeyContext context, KeyAction action, const QList<QKeySequence>& sequences);
    // Removes the keys of action in context that conflict with sequence: it,
    // or one starting the same way. Its other keys stay.
    void RemoveShortcut(KeyContext context, KeyAction action, const QKeySequence& sequence);

    // The keys of action in context, in order.
    QList<QKeySequence> GetShortcuts(KeyContext context, KeyAction action) const;
    // The first of them, the one menus show; empty for none.
    QKeySequence GetShortcut(KeyContext context, KeyAction action) const;
    // The action in context with sequence (Normalized()) as one of its keys.
    std::optional<KeyAction> GetAction(KeyContext context, const QKeySequence& sequence) const;

    // Whether Qt could not tell a and b apart, as keys of one action or of
    // two: equal, or one the beginning of the other ("Ctrl+O" and "Ctrl+O,
    // Ctrl+E"); the two Enter keys as one (Normalized()). Never with an
    // empty one.
    static bool Overlaps(const QKeySequence& a, const QKeySequence& b);
    // sequence as the shortcuts have it: the keypad's Enter as the main one,
    // Return, without the keypad named (M26-01, the owner: the two Enter keys
    // are one in the shortcuts). Qt tells them apart; the actions have the
    // keypad's as well (CreateAction()).
    static QKeySequence Normalized(const QKeySequence& sequence);
    // The actions with a key that is sequence where it would also work in
    // context (a mode where both work, ContextsIn()), or that starts the same
    // way; exclude is the action being changed, all its keys.
    QList<ShortcutConflict> GetConflicts(KeyContext context, const QKeySequence& sequence,
                                         std::optional<KeyAction> exclude = std::nullopt) const;

    void ResetToDefaults();
    void ResetContext(KeyContext context);

    // Every action of a context with its keys, including those without.
    std::map<KeyAction, QList<QKeySequence>> GetAllShortcuts(KeyContext context) const;

signals:
    // The keys of action in context changed: context as SetShortcuts() has
    // it, where the action is (the global one for zooming, M26.5).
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
