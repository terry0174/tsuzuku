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

// An action whose shortcut collides with the one being checked.
struct ShortcutConflict {
    KeyContext context;
    KeyAction action;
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

    // Applies the shortcuts the user changed. An empty string removes a
    // shortcut. Unknown names, values that are not key sequences and
    // conflicts are skipped, keeping the default; the warnings (in English,
    // for the log) say which entries were skipped.
    QStringList LoadFromSettings(const QJsonObject& shortcuts);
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
