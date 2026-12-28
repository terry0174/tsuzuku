#pragma once

#include <QKeySequence>
#include <QList>
#include <QString>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <utility>

#include "core/KeyAction.h"
#include "core/KeyboardShortcutManager.h"

class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QMessageBox;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace tsuzuku {

// The shortcuts tab of the settings (docs/milestones/M6-thumbnail-mode.md,
// 快速鍵頁簽, 圖 6): the actions that work now, in groups, with their
// shortcuts; without Show All only those changed most
// (docs/milestones/M26.5-shared-actions.md, 圖 1). A key is recorded by
// pressing it in a box, one for each key an action may have
// (docs/milestones/M26-shortcuts-and-mouse.md, 圖 1); one that another action
// uses is not applied until the user chooses to replace (that action then
// loses that key, keeping its others). Changes apply to the manager at once,
// and with it to the actions and menus.
class ShortcutsPage : public QWidget {
    Q_OBJECT

public:
    // The groups of the list, in its order (M26.5, 設計重點 2.1): those of
    // the contexts, the global actions in three.
    enum class Group {
        Global,
        FileOperations,
        Bookmarks,
        Animation,
        ThumbnailMode,
        PreviewMode,
        ReadingMode,
    };

    explicit ShortcutsPage(KeyboardShortcutManager& shortcuts, QWidget* parent = nullptr);

    // The names shown for contexts, groups and actions, translated.
    static QString ContextText(KeyContext context);
    static QString GroupText(Group group);
    // The name of action in context: the reading mode's page width is named
    // for it.
    static QString ActionText(KeyContext context, KeyAction action);
    // The group action of context is listed in: "Group: Action" names it
    // (M26.5, 圖 1, 10).
    static Group GroupOf(KeyContext context, KeyAction action);
    // The groups of context's actions, in the order of the list: the global
    // ones' three (M26.5, 圖 1).
    static QList<Group> GroupsIn(KeyContext context);
    // The actions of group that can have keys, in the order of the list,
    // listed without Show All or not: those the mouse can do too (M26).
    static QList<KeyAction> GroupActions(Group group);

    // Writes the shortcuts changed to a file, to import later or elsewhere
    // (M15: ShortcutFile); false, with the reason in error, when it cannot.
    bool ExportTo(const QString& path, QString* error) const;
    // Replaces the shortcuts with those of a file read (ReadShortcutFile()):
    // an action it does not have goes back to its default (M15, 待確認問題
    // 6). Saved as any change is (ShortcutsChanged()). What it left out or
    // changed (KeyboardShortcutManager::Load()).
    QList<ShortcutLoadIssue> Import(const QJsonObject& shortcuts);
    // What an import left out or changed, in the words of the interface;
    // empty for what it converted (a note), only in the log (M26.5, 設計重點
    // 4.6).
    static QString IssueText(const ShortcutLoadIssue& issue);
    // What an import says after it: IssueText() of each issue but the notes.
    static QStringList IssueLines(const QList<ShortcutLoadIssue>& issues);
    // What Export and Import do after their file dialogs (M15): writes the
    // shortcuts changed to path, saying when it cannot; replaces them with
    // those of path, asked about first, then says what it left out.
    void ExportAs(const QString& path);
    void ImportFrom(const QString& path);
    // Every shortcut back to its default, without asking (the dialog's
    // Restore All asked already).
    void ResetAll();
    // For tests: a message box of the page shown by show in place of its
    // exec(), which gives its answer (a QMessageBox::StandardButton).
    void SetMessageBoxShown(std::function<int(QMessageBox&)> show) { show_box_ = std::move(show); }

signals:
    // A shortcut changed (in the manager).
    void ShortcutsChanged();

protected:
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    // Esc in the search: clears it first, then closes the settings. In a key
    // box, whether a key was pressed.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // A box for a key of the selected action, with its Clear (M26).
    struct KeyBox {
        QKeySequenceEdit* edit = nullptr;
        QPushButton* clear = nullptr;
        // A key other than a modifier pressed in edit since its editing
        // ended last (M23).
        bool key_pressed = false;
    };
    // Keys of an action that other actions have, each with those actions.
    using TakenKeys = QList<std::pair<QKeySequence, QList<ShortcutConflict>>>;

    // Shows the actions whose name or key has what is searched for (M15),
    // with their groups; all of a group whose name has it; and keep (the
    // action just changed). Nothing searched for, those changed most, or
    // with Show All every action (M26.5); every action is searched. The
    // selected action hidden, none is.
    void Filter(const QTreeWidgetItem* keep);
    void OnCurrentItemChanged();
    // The buttons (M15): a file chosen; an import asked about first, then
    // what it left out or changed said.
    void OnExport();
    void OnImport();
    // A box's editing ended: a key pressed in it is a key of the action, in
    // the box's place or after the others.
    void OnEditingFinished(qsizetype box);
    // Gives the selected action keys; with ones other actions have, says
    // which and waits for Replace.
    void TryApply(const QList<QKeySequence>& keys);
    void OnReplace();
    // Removes the key of a box: the ones after it move up.
    void OnClear(qsizetype box);
    // All the action's keys back to its defaults (M26).
    void OnReset();
    void OnResetAll();
    // The list at least kMinListRows tall (R2-U139, M31.5): the page scrolls
    // as a whole when the dialog is shorter, as the others.
    void UpdateListMinimum();
    // A message box of the page shown (exec(), or SetMessageBoxShown()'s):
    // its answer.
    int ShowBox(QMessageBox& box);
    // The boxes show keys, in order; a box with one can be cleared.
    void ShowKeys(const QList<QKeySequence>& keys);
    void ShowConflict(const TakenKeys& taken, const QList<QKeySequence>& keys);
    // A key recorded that the action has in another box, or one starting the
    // same way: nothing to replace.
    void ShowOwnKey(const QKeySequence& sequence);
    void HideConflict();
    // The shortcuts of every row, in bold where they are not the default.
    void UpdateRows();
    bool HasSelection() const;
    KeyContext SelectedContext() const;
    KeyAction SelectedAction() const;

    KeyboardShortcutManager& shortcuts_;
    std::function<int(QMessageBox&)> show_box_;  // SetMessageBoxShown()
    QLineEdit* search_ = nullptr;
    QPushButton* show_all_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QLabel* selected_ = nullptr;
    QList<KeyBox> boxes_;  // KeyboardShortcutManager::kMaxShortcuts of them
    QPushButton* reset_ = nullptr;
    QLabel* conflict_ = nullptr;
    QPushButton* replace_ = nullptr;
    QList<QKeySequence> pending_;  // the action's keys, waiting for Replace
    bool columns_sized_ = false;
};

}  // namespace tsuzuku
