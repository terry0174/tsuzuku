#pragma once

#include <QKeySequence>
#include <QList>
#include <QString>
#include <QWidget>

#include "core/KeyAction.h"
#include "core/KeyboardShortcutManager.h"

class QKeySequenceEdit;
class QLabel;
class QLineEdit;
class QPushButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace tsuzuku {

// The shortcuts tab of the settings (docs/milestones/M6-thumbnail-mode.md,
// 快速鍵頁簽, 圖 6): the actions that work now, by context, with their
// shortcuts. A new shortcut is recorded by pressing it; one that another
// action uses is not applied until the user chooses to replace (that action
// then has none). Changes apply to the manager at once, and with it to the
// actions and menus.
class ShortcutsPage : public QWidget {
    Q_OBJECT

public:
    explicit ShortcutsPage(KeyboardShortcutManager& shortcuts, QWidget* parent = nullptr);

    // The names shown for contexts and actions, translated.
    static QString ContextText(KeyContext context);
    // The name of action in context: the reading mode's page width is named
    // for it.
    static QString ActionText(KeyContext context, KeyAction action);

    // Writes the shortcuts changed to a file, to import later or elsewhere
    // (M15: ShortcutFile); false, with the reason in error, when it cannot.
    bool ExportTo(const QString& path, QString* error) const;
    // Replaces the shortcuts with those of a file read (ReadShortcutFile()):
    // an action it does not have goes back to its default (M15, 待確認問題
    // 6). Saved as any change is (ShortcutsChanged()). What it left out or
    // changed (KeyboardShortcutManager::Load()).
    QList<ShortcutLoadIssue> Import(const QJsonObject& shortcuts);
    // What an import left out or changed, in the words of the interface.
    static QString IssueText(const ShortcutLoadIssue& issue);

signals:
    // A shortcut changed (in the manager).
    void ShortcutsChanged();

protected:
    void showEvent(QShowEvent* event) override;
    // Esc in the search: clears it first, then closes the settings. In the
    // shortcut's field, whether a key was pressed.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    // Shows the actions whose name or key has what is searched for (M15),
    // with their contexts; all of a context whose name has it; and keep
    // (the action just changed). The selected action hidden, none is.
    void Filter(const QTreeWidgetItem* keep);
    void OnCurrentItemChanged();
    // The buttons (M15): a file chosen; an import asked about first, then
    // what it left out or changed said.
    void OnExport();
    void OnImport();
    // Binds sequence to the selected action, or shows the conflict.
    void TryBind(const QKeySequence& sequence);
    // The field's editing ended: a key pressed in it is the new shortcut.
    void OnEditingFinished();
    void OnReplace();
    void OnClear();
    void OnReset();
    void OnResetAll();
    void ShowConflict(const QList<ShortcutConflict>& conflicts, const QKeySequence& sequence);
    void HideConflict();
    // The shortcuts of every row, in bold where they are not the default.
    void UpdateRows();
    bool HasSelection() const;
    KeyContext SelectedContext() const;
    KeyAction SelectedAction() const;

    KeyboardShortcutManager& shortcuts_;
    QLineEdit* search_ = nullptr;
    QTreeWidget* tree_ = nullptr;
    QLabel* selected_ = nullptr;
    QKeySequenceEdit* edit_ = nullptr;
    // A key other than a modifier pressed in edit_ since its editing ended
    // last (M23).
    bool key_pressed_ = false;
    QPushButton* clear_ = nullptr;
    QPushButton* reset_ = nullptr;
    QLabel* conflict_ = nullptr;
    QPushButton* replace_ = nullptr;
    QKeySequence pending_;  // waiting for Replace
    bool columns_sized_ = false;
};

}  // namespace tsuzuku
