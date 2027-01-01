#pragma once

#include <QColor>
#include <QDialog>
#include <QList>
#include <QString>

#include <functional>
#include <initializer_list>
#include <optional>

#include "core/KeyAction.h"

class QCheckBox;
class QDialogButtonBox;
class QPushButton;
class QFormLayout;
class QLabel;
class QScreen;
class QToolButton;
class QTreeWidget;
class QStackedWidget;

namespace tsuzuku {

class CategoryList;
class KeyboardShortcutManager;
class Settings;

// The settings (docs/milestones/M6-thumbnail-mode.md, 設定介面, 圖 4): tabs for
// the appearance, the thumbnails, the file operations, the memory and the
// advanced settings. A change is written to settings at once and SettingsChanged()
// tells the window to apply it and save; there is only a Close button. The
// numbers but the font size are chosen among steps with sliders, whose value
// applies when the slider is released.
class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    // running_language: the language of the interface now (ui.language when
    // the program started, "system" resolved: EffectiveUiLanguage()); choosing
    // another one says it applies after a restart. With shortcuts, the shortcuts tab edits them and
    // writes the changed ones to the settings (keyboard_shortcuts).
    SettingsDialog(Settings& settings, const QString& running_language,
                   KeyboardShortcutManager* shortcuts = nullptr, QWidget* parent = nullptr);

    // What Restore All asks before it restores every setting (docs/milestones/
    // M16.5-loading-and-reading-animation.md, 全部還原): true to go on. A
    // question box unless set (tests answer it).
    void SetRestoreAllQuestion(std::function<bool()> ask)
    {
        restore_all_question_ = std::move(ask);
    }
    // What picks the pages' background colour (M27), from the colour they
    // have now: the colour, or none when cancelled. The colour dialog unless
    // set (tests pick it).
    void SetColorPicker(std::function<std::optional<QColor>(const QColor&)> pick)
    {
        color_picker_ = std::move(pick);
    }
    // What chooses an external program to add (docs/milestones/
    // M30-startup-history.md, 設計重點 4.1), from folder: its path, or none
    // when cancelled. A file dialog unless set (tests choose it).
    void SetProgramChooser(std::function<std::optional<QString>(const QString& folder)> choose)
    {
        program_chooser_ = std::move(choose);
    }

    // The search history's Clear button (docs/milestones/
    // M29-search-covers-sort.md, 設計重點 2.6, 圖 7): enabled while it has
    // entries; pressed, clear empties it, and the button is disabled. Off
    // unless set.
    void SetSearchHistoryClear(bool has_entries, std::function<void()> clear);

    // The keyboard shortcuts' page shown, when there is one (the welcome
    // screen's link, docs/milestones/M30-startup-history.md, 設計重點 2.2).
    void ShowShortcutsPage();

    // The title bar's × drops what is being typed and not yet applied (the
    // font size, the numbers, the program): its setting stays (M23-01, the
    // owner; it applied before). Close applies it, as leaving the field
    // does: its press takes the focus first.
    void done(int result) override;

signals:
    // A setting changed; it is in the settings already.
    void SettingsChanged();

protected:
    void changeEvent(QEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void showEvent(QShowEvent* event) override;
    // Esc in a field being typed in drops what was typed and leaves the
    // field; the dialog stays open, Esc again closes it (M23-02, the owner).
    // Ctrl+Tab and Ctrl+Shift+Tab (or Ctrl+PgDown and Ctrl+PgUp) go to the
    // next and the previous category, as with tabs; what takes the keys (the
    // shortcuts' key boxes recording) has them first.
    void keyPressEvent(QKeyEvent* event) override;

private:
    // Shows field's setting again when it is one typed in (a number box, a
    // spin box, the program): what was typed and not yet applied is
    // dropped. False when nothing was.
    bool DropTyped(QWidget* field);
    // First shown, before FitTheTallestPage(): within the width of the
    // screen; the tabs behind the tab bar's arrows when they are wider
    // (M18.5-07).
    void FitTheScreensWidth();
    // First shown: as tall as the tallest page needs, its notes wrapped at
    // the width they have beside a scroll bar, but within the screen; a page
    // that does not fit scrolls (M15, 待處理清單 M12-R4).
    void FitTheTallestPage();
    // What the window system puts around the dialog, its title bar too.
    QSize FrameSize() const;
    // The screen it is fitted to: its window's, where it is shown over it
    // (QDialog), not its own, which can be another (ST-05, M31.5).
    QScreen* FittingScreen() const;
    QWidget* CreateGeneralPage();
    QWidget* CreateThumbnailsPage();
    QWidget* CreateViewingPage();
    QWidget* CreatePreviewPage();
    QWidget* CreateReadingPage();
    QWidget* CreateFileOperationsPage();
    QWidget* CreateMousePage();
    QWidget* CreatePerformancePage();
    QWidget* CreateDiagnosticsPage();
    // Logs the change of key, with its value as settings.json has it (M15,
    // 待處理清單 M11-R1: not the words of the interface), and emits
    // SettingsChanged().
    void Changed(const char* key);
    // The same for settings changed together, SettingsChanged() once.
    void Changed(std::initializer_list<const char*> keys);
    void Changed(const QList<const char*>& keys);
    // The Performance page's details folded or open (M32): their rows
    // hidden, the arrow before their title right or down.
    void SetDetailsOpen(bool open);
    // The external programs' list from the settings, row current chosen.
    void ShowPrograms(int current);
    // The list's programs written to the settings, as shown.
    void ApplyPrograms();
    void AddProgram();
    // The current program moved by step rows (-1 up, 1 down).
    void MoveProgram(int step);
    void UpdateProgramButtons();
    // Restore All: once asked, every tab's Restore Defaults and the
    // shortcuts' Reset All, as if each were pressed.
    void OnRestoreAll();
    // The categories' list at least as wide as Restore All, which is on
    // their sidebar.
    void FitSidebar();
    bool AskRestoreAll();
    // The pages' background colour picked (SetColorPicker()); none, cancelled.
    std::optional<QColor> PickBackgroundColor();
    // The first key of action in context, the one menus show: the manager's,
    // the default without it. The notes that say keys, as the shortcuts are
    // now (M23: they said those when the dialog opened, or the defaults).
    QKeySequence GetShortcut(KeyContext context, KeyAction action) const;
    QString GetArrowKeysNote() const;
    QString GetReadingWidthNote() const;
    QString GetDebugOverlayNote() const;

    Settings& settings_;
    KeyboardShortcutManager* shortcuts_;  // null without the shortcuts tab
    QString running_language_;
    // The categories at the left and their pages, in the same order
    // (docs/milestones/M32.5-interface-structure.md, 實作時的決定 1).
    CategoryList* categories_ = nullptr;
    QStackedWidget* pages_ = nullptr;
    QDialogButtonBox* buttons_ = nullptr;
    QPushButton* restore_all_ = nullptr;
    QLabel* language_note_ = nullptr;
    QLabel* arrow_keys_note_ = nullptr;
    QLabel* reading_width_note_ = nullptr;
    QLabel* debug_overlay_note_ = nullptr;
    QCheckBox* confirm_trash_ = nullptr;
    // The Performance page's form, its details' arrow and their fields (M32).
    QFormLayout* performance_form_ = nullptr;
    QToolButton* details_button_ = nullptr;
    QList<QWidget*> details_;
    QTreeWidget* external_programs_ = nullptr;
    QPushButton* remove_program_ = nullptr;
    QPushButton* move_program_up_ = nullptr;
    QPushButton* move_program_down_ = nullptr;
    std::function<std::optional<QString>(const QString&)> program_chooser_;
    QPushButton* clear_search_history_ = nullptr;  // SetSearchHistoryClear()
    std::function<void()> clear_search_history_action_;
    // Give the values of the sliders of each page the same width, and the
    // Performance page's labels too (M32-01), again when the dialog's font
    // changes.
    QList<std::function<void()>> align_values_;
    bool fitted_ = false;                // FitTheTallestPage() done
    QWidget* shortcuts_page_ = nullptr;  // the shortcuts' page, when given them
    std::function<bool()> restore_all_question_;
    std::function<std::optional<QColor>(const QColor&)> color_picker_;
};

}  // namespace tsuzuku
