#pragma once

#include <QDialog>
#include <QList>
#include <QString>

#include <functional>

class QCheckBox;
class QLabel;
class QLineEdit;
class QTabWidget;

namespace tsuzuku {

class KeyboardShortcutManager;
class Settings;

// The settings (docs/milestones/M6-thumbnail-mode.md, 設定介面, 圖 4): tabs for
// the appearance, the thumbnails, the file operations and the advanced
// settings. A change is written to settings at once and SettingsChanged()
// tells the window to apply it and save; there is only a Close button. The
// numbers but the font size are chosen among steps with sliders, whose value
// applies when the slider is released.
class SettingsDialog : public QDialog {
    Q_OBJECT

public:
    // running_language: the language of the interface now (ui.language when
    // the program started); choosing another one says it applies after a
    // restart. With shortcuts, the shortcuts tab edits them and writes the
    // changed ones to the settings (keyboard_shortcuts).
    SettingsDialog(Settings& settings, const QString& running_language,
                   KeyboardShortcutManager* shortcuts = nullptr, QWidget* parent = nullptr);

signals:
    // A setting changed; it is in the settings already.
    void SettingsChanged();

protected:
    void changeEvent(QEvent* event) override;

private:
    QWidget* CreateAppearancePage();
    QWidget* CreateThumbnailsPage();
    QWidget* CreatePreviewPage();
    QWidget* CreateAnimationPage();
    QWidget* CreateReadingPage();
    QWidget* CreateFileOperationsPage();
    QWidget* CreateAdvancedPage();
    // Logs the change of key to value and emits SettingsChanged().
    void Changed(const char* key, const QString& value);
    void OnBrowseProgram();

    Settings& settings_;
    KeyboardShortcutManager* shortcuts_;  // null without the shortcuts tab
    QString running_language_;
    QTabWidget* tabs_ = nullptr;
    QLabel* language_note_ = nullptr;
    QCheckBox* confirm_trash_ = nullptr;
    QLineEdit* external_program_ = nullptr;
    // Give the values of the sliders of each page the same width, again
    // when the dialog's font changes.
    QList<std::function<void()>> align_values_;
};

}  // namespace tsuzuku
