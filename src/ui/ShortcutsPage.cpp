#include "ui/ShortcutsPage.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QShowEvent>
#include <QStandardPaths>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <optional>
#include <utility>

#include "core/ShortcutFile.h"
#include "diagnostics/LogCategories.h"

namespace tsuzuku {

namespace {

// Where a row's context and action are kept; context rows have none.
constexpr int kContextRole = Qt::UserRole;
constexpr int kActionRole = Qt::UserRole + 1;

// The actions that work in this version, by context: the others come with
// their modes and views (the reading mode, double pages...). Each action of
// a context is here, with a default key or without (M15: Image Information
// and Error List were left out since M10).
const QList<std::pair<KeyContext, QList<KeyAction>>>& ListedActions()
{
    static const QList<std::pair<KeyContext, QList<KeyAction>>> listed{
        // As the menus have them, File, Edit, View, Go and Bookmarks (M18); the
        // debug overlay, in no menu, last (M15).
        {KeyContext::Global,
         {KeyAction::OpenFile,
          KeyAction::OpenFolder,
          KeyAction::OpenExternally,
          KeyAction::ShowInExplorer,
          KeyAction::NewFolder,
          KeyAction::MoveToTrash,
          KeyAction::Rename,
          KeyAction::ShowImageInfo,
          KeyAction::Settings,
          KeyAction::Quit,
          KeyAction::Undo,
          KeyAction::Cut,
          KeyAction::Copy,
          KeyAction::Paste,
          KeyAction::CopyImage,
          KeyAction::ToggleThumbnailMode,  // 1, 2, 3 (M14-09)
          KeyAction::TogglePreviewMode,
          KeyAction::ToggleReadingMode,
          KeyAction::ToggleBookmarksBar,  // View, before full screen (M18)
          KeyAction::ToggleFullscreen,
          KeyAction::ShowErrorList,
          KeyAction::Refresh,
          KeyAction::GoBack,
          KeyAction::GoForward,
          KeyAction::GoUp,
          KeyAction::AddBookmark,  // the Bookmarks menu (M18)
          KeyAction::BookmarkManager,
          KeyAction::ToggleDebugOverlay}},
        {KeyContext::ThumbnailMode,
         {KeyAction::OpenSelected, KeyAction::SelectAll, KeyAction::Search, KeyAction::SelectNext,
          KeyAction::SelectPrevious, KeyAction::SelectUp, KeyAction::SelectDown,
          KeyAction::NextFolder, KeyAction::PreviousFolder, KeyAction::IncreaseSize,
          KeyAction::DecreaseSize}},
        // docs/milestones/M7-preview-mode.md, 快速鍵: turning pages, then
        // going to folders, scrolling, zooming and turning the page.
        {KeyContext::PreviewMode,
         {KeyAction::NextImage, KeyAction::PreviousImage, KeyAction::PageDown, KeyAction::PageUp,
          KeyAction::FirstImage, KeyAction::LastImage, KeyAction::GoToPage, KeyAction::NextFolder,
          KeyAction::PreviousFolder, KeyAction::ScrollDown, KeyAction::ScrollUp, KeyAction::ZoomIn,
          KeyAction::ZoomOut, KeyAction::ZoomFit, KeyAction::ZoomOriginal,
          KeyAction::InputZoom,  // M14
          KeyAction::SwitchDisplayMode,
          // docs/milestones/M13-double-page.md, 圖 5.
          KeyAction::ToggleDoublePage, KeyAction::ToggleFirstPageSingle,
          KeyAction::ToggleWidePageSingle, KeyAction::ShiftPagePairing,
          KeyAction::ShiftPagePairingAfter, KeyAction::SwitchInterpolation,
          KeyAction::RotateClockwise, KeyAction::RotateCounterclockwise,
          KeyAction::ToggleControlBars,
          KeyAction::LeaveMode,  // M26
          // docs/milestones/M12-animation.md, 介面.
          KeyAction::ToggleAnimation, KeyAction::NextFrame, KeyAction::PreviousFrame,
          KeyAction::SpeedUpAnimation, KeyAction::SlowDownAnimation, KeyAction::ResetAnimationSpeed,
          KeyAction::ToggleAnimationAutoplay, KeyAction::ToggleAnimationLoop}},
        // docs/milestones/M14-reading-mode.md, 快速鍵, in the order of its
        // table.
        {KeyContext::ReadingMode,
         {KeyAction::ScrollDown, KeyAction::ScrollUp, KeyAction::PageDown, KeyAction::PageUp,
          KeyAction::ScrollToTop, KeyAction::ScrollToBottom, KeyAction::NextImage,
          KeyAction::PreviousImage, KeyAction::GoToPage, KeyAction::NextFolder,
          KeyAction::PreviousFolder, KeyAction::SwitchInterpolation, KeyAction::ZoomIn,
          KeyAction::ZoomOut, KeyAction::ZoomFit, KeyAction::ZoomOriginal,
          KeyAction::SwitchDisplayMode,  // M14-01
          KeyAction::InputZoom, KeyAction::ToggleControlBars,
          KeyAction::LeaveMode,  // M26
          // The animation playing (M16.5), as in the preview mode.
          KeyAction::ToggleAnimation, KeyAction::NextFrame, KeyAction::PreviousFrame,
          KeyAction::SpeedUpAnimation, KeyAction::SlowDownAnimation, KeyAction::ResetAnimationSpeed,
          KeyAction::ToggleAnimationAutoplay, KeyAction::ToggleAnimationLoop}},
    };
    return listed;
}

QString Native(const QKeySequence& sequence)
{
    return sequence.toString(QKeySequence::NativeText);
}

// The keys of a list as QKeySequence::listToString() writes it (PortableText),
// as they are shown, separator between them.
QString NativeList(const QString& portable, const QString& separator)
{
    QStringList keys;
    for (const QKeySequence& sequence :
         QKeySequence::listFromString(portable, QKeySequence::PortableText)) {
        keys << Native(sequence);
    }
    return keys.join(separator);
}

}  // namespace

ShortcutsPage::ShortcutsPage(KeyboardShortcutManager& shortcuts, QWidget* parent)
    : QWidget(parent), shortcuts_(shortcuts)
{
    // The controls made in the order they are laid out, from the top: Tab
    // goes in that order (M15).
    // Names and keys (M15, 待確認問題 7).
    search_ = new QLineEdit(this);
    search_->setObjectName(QStringLiteral("shortcutSearch"));
    search_->setPlaceholderText(tr("Search actions or keys"));
    search_->setClearButtonEnabled(true);
    search_->installEventFilter(this);
    connect(search_, &QLineEdit::textChanged, this, [this] { Filter(nullptr); });

    tree_ = new QTreeWidget(this);
    tree_->setObjectName(QStringLiteral("shortcutTree"));
    tree_->setColumnCount(2);
    tree_->setHeaderLabels({tr("Action"), tr("Shortcut")});
    // The line between the columns can be dragged (M6-03); the shortcuts
    // take the rest of the width. The names get their width when the page is
    // shown first (showEvent()).
    tree_->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    tree_->header()->setStretchLastSection(true);
    for (const auto& [context, actions] : ListedActions()) {
        auto* group = new QTreeWidgetItem(tree_, {ContextText(context)});
        group->setFlags(Qt::ItemIsEnabled);  // a heading, not chosen
        for (const KeyAction action : actions) {
            auto* row = new QTreeWidgetItem(group, {ActionText(context, action)});
            row->setData(0, kContextRole, static_cast<int>(context));
            row->setData(0, kActionRole, static_cast<int>(action));
        }
    }
    tree_->expandAll();

    selected_ = new QLabel(this);
    edit_ = new QKeySequenceEdit(this);
    edit_->setObjectName(QStringLiteral("shortcutEdit"));
    edit_->setMaximumSequenceLength(1);  // one key combination, no chords
    clear_ = new QPushButton(tr("&Clear"), this);
    clear_->setObjectName(QStringLiteral("shortcutClear"));
    reset_ = new QPushButton(tr("Re&set"), this);
    reset_->setObjectName(QStringLiteral("shortcutReset"));
    conflict_ = new QLabel(this);
    conflict_->setObjectName(QStringLiteral("shortcutConflict"));
    conflict_->setWordWrap(true);
    replace_ = new QPushButton(tr("Rep&lace"), this);
    replace_->setObjectName(QStringLiteral("shortcutReplace"));
    // M15 (待確認問題 5、6).
    auto* import_button = new QPushButton(tr("&Import…"), this);
    import_button->setObjectName(QStringLiteral("shortcutImport"));
    auto* export_button = new QPushButton(tr("&Export…"), this);
    export_button->setObjectName(QStringLiteral("shortcutExport"));
    auto* reset_all = new QPushButton(tr("Reset &All"), this);
    reset_all->setObjectName(QStringLiteral("shortcutResetAll"));

    auto* edit_row = new QHBoxLayout;
    edit_row->addWidget(edit_, 1);
    edit_row->addWidget(clear_);
    edit_row->addWidget(reset_);
    auto* conflict_row = new QHBoxLayout;
    conflict_row->addWidget(conflict_, 1);
    conflict_row->addWidget(replace_);
    auto* bottom_row = new QHBoxLayout;
    bottom_row->addWidget(import_button);
    bottom_row->addWidget(export_button);
    bottom_row->addStretch();
    bottom_row->addWidget(reset_all);

    auto* layout = new QVBoxLayout(this);
    layout->addWidget(search_);
    layout->addWidget(tree_, 1);
    layout->addWidget(selected_);
    layout->addLayout(edit_row);
    layout->addLayout(conflict_row);
    layout->addLayout(bottom_row);

    connect(tree_, &QTreeWidget::currentItemChanged, this, &ShortcutsPage::OnCurrentItemChanged);
    edit_->installEventFilter(this);
    connect(edit_, &QKeySequenceEdit::editingFinished, this, &ShortcutsPage::OnEditingFinished);
    connect(replace_, &QPushButton::clicked, this, &ShortcutsPage::OnReplace);
    connect(clear_, &QPushButton::clicked, this, &ShortcutsPage::OnClear);
    connect(reset_, &QPushButton::clicked, this, &ShortcutsPage::OnReset);
    connect(reset_all, &QPushButton::clicked, this, &ShortcutsPage::OnResetAll);
    connect(import_button, &QPushButton::clicked, this, &ShortcutsPage::OnImport);
    connect(export_button, &QPushButton::clicked, this, &ShortcutsPage::OnExport);

    UpdateRows();
    HideConflict();
    OnCurrentItemChanged();
}

void ShortcutsPage::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    // In the font the controls have once shown (the size of the interface
    // comes with the style sheet then); afterwards the user's width stays.
    if (!columns_sized_) {
        columns_sized_ = true;
        tree_->resizeColumnToContents(0);
        // A little room before the shortcuts.
        tree_->setColumnWidth(0,
                              tree_->columnWidth(0) + 2 * tree_->fontMetrics().averageCharWidth());
    }
}

bool ShortcutsPage::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == search_ && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && !search_->text().isEmpty()) {
        search_->clear();
        return true;
    }
    if (watched == edit_ && event->type() == QEvent::KeyPress) {
        switch (static_cast<QKeyEvent*>(event)->key()) {
            case Qt::Key_Control:
            case Qt::Key_Shift:
            case Qt::Key_Meta:
            case Qt::Key_Alt:
            case Qt::Key_AltGr:
            case Qt::Key_unknown:
                break;  // a modifier alone (Shift: the input method's switch)
            default:
                key_pressed_ = true;
                break;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ShortcutsPage::OnEditingFinished()
{
    // Only a key pressed is a new shortcut: a modifier alone (the field
    // clears at the first key), the focus leaving (Alt+Tab), or a key that
    // leaves it empty, keeps the shortcut, which the field shows again; Clear
    // removes it (M23). So the keys of a chord imported, which the field
    // cannot show, stay when it is only left.
    const bool pressed = key_pressed_;
    key_pressed_ = false;
    const QKeySequence sequence = edit_->keySequence();
    if (!pressed || sequence.isEmpty()) {
        // As it was: the key waiting for Replace, or the action's.
        if (!replace_->isHidden()) {
            edit_->setKeySequence(pending_);
        } else if (HasSelection()) {
            edit_->setKeySequence(shortcuts_.GetShortcut(SelectedContext(), SelectedAction()));
        }
        return;
    }
    TryBind(sequence);
}

void ShortcutsPage::Filter(const QTreeWidgetItem* keep)
{
    const QString text = search_->text().trimmed();
    const auto has = [&text](const QString& name) {
        return name.contains(text, Qt::CaseInsensitive);
    };
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        QTreeWidgetItem* group = tree_->topLevelItem(i);
        const bool whole = text.isEmpty() || has(group->text(0));
        bool any = false;
        for (int j = 0; j < group->childCount(); ++j) {
            QTreeWidgetItem* row = group->child(j);
            const bool shown = whole || has(row->text(0)) || has(row->text(1)) || row == keep;
            row->setHidden(!shown);
            any = any || shown;
        }
        group->setHidden(!any);
    }
    if (QTreeWidgetItem* current = tree_->currentItem();
        current != nullptr &&
        (current->isHidden() || (current->parent() != nullptr && current->parent()->isHidden()))) {
        tree_->setCurrentItem(nullptr);
    }
}

QString ShortcutsPage::ContextText(KeyContext context)
{
    switch (context) {
        case KeyContext::Global:
            return tr("Global");
        case KeyContext::PreviewMode:
            return tr("Preview Mode");
        case KeyContext::ThumbnailMode:
            return tr("Thumbnail Mode");
        case KeyContext::ReadingMode:
            return tr("Reading Mode");
    }
    return {};
}

QString ShortcutsPage::ActionText(KeyContext context, KeyAction action)
{
    if (context == KeyContext::ReadingMode) {
        switch (action) {
            case KeyAction::ZoomFit:
                return tr("Fit the Window Width");
            case KeyAction::InputZoom:
                return tr("Type In the Page Width");
            case KeyAction::SwitchDisplayMode:
                return tr("Toggle the Original Size");
            case KeyAction::LeaveMode:
                return tr("Leave Full Screen or the Reading Mode");
            default:
                break;
        }
    }
    switch (action) {
        case KeyAction::Quit:
            return tr("Exit");
        case KeyAction::ToggleFullscreen:
            return tr("Toggle Full Screen");
        case KeyAction::OpenFile:
            return tr("Open File");
        case KeyAction::OpenFolder:
            return tr("Open Folder");
        case KeyAction::Settings:
            return tr("Settings");
        case KeyAction::TogglePreviewMode:
            return tr("Preview Mode");
        case KeyAction::ToggleThumbnailMode:
            return tr("Thumbnail Mode");
        case KeyAction::ToggleReadingMode:
            return tr("Reading Mode");
        case KeyAction::GoBack:
            return tr("Back");
        case KeyAction::GoForward:
            return tr("Forward");
        case KeyAction::GoUp:
            return tr("Up");
        case KeyAction::Refresh:
            return tr("Refresh");
        case KeyAction::ShowImageInfo:
            return tr("Image Information");
        case KeyAction::ShowErrorList:
            return tr("Error List");
        case KeyAction::ToggleDebugOverlay:
            return tr("Debug Overlay");
        case KeyAction::CopyImage:
            return tr("Copy to Clipboard");
        case KeyAction::Cut:
            return tr("Cut");
        case KeyAction::Copy:
            return tr("Copy");
        case KeyAction::Paste:
            return tr("Paste");
        case KeyAction::Undo:
            return tr("Undo");
        case KeyAction::ShowInExplorer:
#if defined(Q_OS_WIN)
            return tr("Show in Explorer");
#elif defined(Q_OS_MACOS)
            return tr("Show in Finder");
#else
            return tr("Show in File Manager");
#endif
        case KeyAction::OpenExternally:
            return tr("Open with External Program");
        case KeyAction::MoveToTrash:
            return tr("Delete");
        case KeyAction::Rename:
            return tr("Rename");
        case KeyAction::NewFolder:
            return tr("New Folder");
        case KeyAction::AddBookmark:
            return tr("Bookmark This Location");
        case KeyAction::BookmarkManager:
            return tr("Bookmark Manager");
        case KeyAction::ToggleBookmarksBar:
            return tr("Show Bookmarks Bar");
        case KeyAction::NextImage:
            return tr("Next Page");
        case KeyAction::PreviousImage:
            return tr("Previous Page");
        case KeyAction::FirstImage:
            return tr("First Page");
        case KeyAction::LastImage:
            return tr("Last Page");
        case KeyAction::GoToPage:
            return tr("Go to Page");
        case KeyAction::NextFolder:
            return tr("Next Folder");
        case KeyAction::PreviousFolder:
            return tr("Previous Folder");
        case KeyAction::RotateClockwise:
            return tr("Rotate Right");
        case KeyAction::RotateCounterclockwise:
            return tr("Rotate Left");
        case KeyAction::ZoomIn:
            return tr("Zoom In");
        case KeyAction::ZoomOut:
            return tr("Zoom Out");
        case KeyAction::ZoomFit:
            return tr("Fit in Window");
        case KeyAction::ZoomOriginal:
            return tr("Original Size");
        case KeyAction::InputZoom:
            return tr("Type In the Scale");
        case KeyAction::ToggleDoublePage:
            return tr("Double Page");
        case KeyAction::ShiftPagePairing:
            return tr("Shift Pages: Blank Page Before");
        case KeyAction::ShiftPagePairingAfter:
            return tr("Shift Pages: Blank Page After");
        case KeyAction::ToggleFirstPageSingle:
            return tr("Cover Alone");
        case KeyAction::ToggleWidePageSingle:
            return tr("Wide Pages Alone");
        case KeyAction::SwitchDisplayMode:
            return tr("Switch the Display Mode");
        case KeyAction::SwitchInterpolation:
            return tr("Switch the Interpolation");
        case KeyAction::ToggleControlBars:
            return tr("Show or Hide the Control Bars");
        case KeyAction::LeaveMode:
            return tr("Leave Full Screen or the Preview Mode");
        case KeyAction::ToggleAnimation:
            return tr("Play or Pause the Animation");
        case KeyAction::NextFrame:
            return tr("Next Frame of the Animation");
        case KeyAction::PreviousFrame:
            return tr("Previous Frame of the Animation");
        case KeyAction::SpeedUpAnimation:
            return tr("Play the Animation Faster");
        case KeyAction::SlowDownAnimation:
            return tr("Play the Animation Slower");
        case KeyAction::ResetAnimationSpeed:
            return tr("Reset the Playback Speed");
        case KeyAction::ToggleAnimationAutoplay:
            return tr("Autoplay Animations");
        case KeyAction::ToggleAnimationLoop:
            return tr("Loop Animations");
        case KeyAction::SelectNext:
            return tr("Select Next");
        case KeyAction::SelectPrevious:
            return tr("Select Previous");
        case KeyAction::SelectUp:
            return tr("Select Up");
        case KeyAction::SelectDown:
            return tr("Select Down");
        case KeyAction::OpenSelected:
            return tr("Open");
        case KeyAction::SelectAll:
            return tr("Select All");
        case KeyAction::IncreaseSize:
            return tr("Larger Thumbnails");
        case KeyAction::DecreaseSize:
            return tr("Smaller Thumbnails");
        case KeyAction::Search:
            return tr("Search");
        case KeyAction::ScrollDown:
            return tr("Scroll Down");
        case KeyAction::ScrollUp:
            return tr("Scroll Up");
        case KeyAction::PageDown:
            return tr("Page Down");
        case KeyAction::PageUp:
            return tr("Page Up");
        case KeyAction::ScrollToTop:
            return tr("Scroll to the Top");
        case KeyAction::ScrollToBottom:
            return tr("Scroll to the Bottom");
    }
    return {};
}

bool ShortcutsPage::ExportTo(const QString& path, QString* error) const
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(WriteShortcutFile(shortcuts_.SaveToSettings())) < 0 || !file.commit()) {
        if (error != nullptr) {
            *error = file.errorString();
        }
        return false;
    }
    return true;
}

QList<ShortcutLoadIssue> ShortcutsPage::Import(const QJsonObject& shortcuts)
{
    HideConflict();
    const QList<ShortcutLoadIssue> issues = shortcuts_.Load(shortcuts);
    if (HasSelection()) {
        edit_->setKeySequence(shortcuts_.GetShortcut(SelectedContext(), SelectedAction()));
    }
    UpdateRows();
    emit ShortcutsChanged();
    return issues;
}

QString ShortcutsPage::IssueText(const ShortcutLoadIssue& issue)
{
    const auto named = [](KeyContext context, KeyAction action) {
        return tr("“%1: %2”").arg(ContextText(context), ActionText(context, action));
    };
    const QString key = Native(QKeySequence::fromString(issue.value, QKeySequence::PortableText));
    switch (issue.kind) {
        case ShortcutLoadIssue::Kind::UnknownContext:
        case ShortcutLoadIssue::Kind::UnknownAction:
            return tr("Not known, left out: %1").arg(issue.name);
        case ShortcutLoadIssue::Kind::NotAnObject:
        case ShortcutLoadIssue::Kind::NotAStringOrArray:
            return tr("Not a shortcut, left out: %1").arg(issue.name);
        case ShortcutLoadIssue::Kind::NotAKeySequence:
            return tr("Not a key, left out: %1 (%2)").arg(issue.name, issue.value);
        case ShortcutLoadIssue::Kind::Repeated:
            return tr("Listed twice, left out: %1 (%2)").arg(issue.name, key);
        case ShortcutLoadIssue::Kind::TooManyKeys:
            return tr("More than %1 keys, left out: %2 (%3)")
                .arg(QString::number(KeyboardShortcutManager::kMaxShortcuts), issue.name,
                     NativeList(issue.value, tr(", ")));
        case ShortcutLoadIssue::Kind::Conflict:
            return tr("%1 is already used for %2: %3 keeps its default")
                .arg(key, named(issue.other_context, issue.other_action),
                     named(issue.context, issue.action));
        case ShortcutLoadIssue::Kind::DefaultTaken:
            return tr("%1 is used for %2: taken from %3")
                .arg(key, named(issue.other_context, issue.other_action),
                     named(issue.context, issue.action));
    }
    return issue.name;
}

void ShortcutsPage::OnExport()
{
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Shortcuts"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
            .filePath(QStringLiteral("tsuzuku-shortcuts.json")),
        tr("Shortcut files (*.json)"));
    if (path.isEmpty()) {
        return;
    }
    QString error;
    if (!ExportTo(path, &error)) {
        qCWarning(lcUi).noquote() << "Cannot export the shortcuts to"
                                  << QDir::toNativeSeparators(path) << ":" << error;
        QMessageBox::warning(this, tr("Export Shortcuts"),
                             tr("Cannot write %1: %2").arg(QDir::toNativeSeparators(path), error));
        return;
    }
    qCInfo(lcUi).noquote() << "Shortcuts exported to" << QDir::toNativeSeparators(path);
}

void ShortcutsPage::OnImport()
{
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Import Shortcuts"),
        QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation),
        tr("Shortcut files (*.json);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    const QString native = QDir::toNativeSeparators(path);
    const QString name = QFileInfo(path).fileName();
    ShortcutFileError error = ShortcutFileError::CannotRead;
    QString reason;
    const std::optional<QJsonObject> shortcuts = ReadShortcutFileAt(path, &error, &reason);
    if (!shortcuts) {
        qCWarning(lcUi).noquote() << "Cannot import the shortcuts of" << native << ":" << reason;
        QString text;
        switch (error) {
            case ShortcutFileError::CannotRead:
                text = tr("Cannot read %1: %2").arg(native, reason);
                break;
            case ShortcutFileError::Folder:
                text = tr("%1 is a folder, not a file.").arg(name);
                break;
            case ShortcutFileError::TooLarge:
                text = tr("%1 is too large to be a file of shortcuts.").arg(name);
                break;
            case ShortcutFileError::NotJson:
                text = tr("%1 is not a JSON file.").arg(name);
                break;
            case ShortcutFileError::NoShortcuts:
                text = tr("%1 has no keyboard shortcuts.").arg(name);
                break;
        }
        QMessageBox::warning(this, tr("Import Shortcuts"), text);
        return;
    }
    // Replacing them is undone only by importing what was before: asked.
    if (QMessageBox::question(this, tr("Import Shortcuts"),
                              tr("Replace the shortcuts with those of %1? The actions it does "
                                 "not have go back to their defaults.")
                                  .arg(name),
                              QMessageBox::Yes | QMessageBox::No,
                              QMessageBox::No) != QMessageBox::Yes) {
        return;
    }
    qCInfo(lcUi).noquote() << "Importing the shortcuts of" << native;
    QStringList lines;
    for (const ShortcutLoadIssue& issue : Import(*shortcuts)) {
        qCInfo(lcUi).noquote() << KeyboardShortcutManager::Describe(issue);
        lines << IssueText(issue);
    }
    if (!lines.isEmpty()) {
        QMessageBox::information(
            this, tr("Import Shortcuts"),
            tr("Imported, but for these:") + QStringLiteral("\n\n") + lines.join(u'\n'));
    }
}

bool ShortcutsPage::HasSelection() const
{
    const QTreeWidgetItem* item = tree_->currentItem();
    return item != nullptr && item->data(0, kActionRole).isValid();
}

KeyContext ShortcutsPage::SelectedContext() const
{
    return static_cast<KeyContext>(tree_->currentItem()->data(0, kContextRole).toInt());
}

KeyAction ShortcutsPage::SelectedAction() const
{
    return static_cast<KeyAction>(tree_->currentItem()->data(0, kActionRole).toInt());
}

void ShortcutsPage::OnCurrentItemChanged()
{
    HideConflict();
    const bool selected = HasSelection();
    edit_->setEnabled(selected);
    clear_->setEnabled(selected);
    reset_->setEnabled(selected);
    if (!selected) {
        selected_->setText(tr("Choose an action, then press the new shortcut."));
        edit_->clear();
        return;
    }
    selected_->setText(tr("%1: %2").arg(ContextText(SelectedContext()),
                                        ActionText(SelectedContext(), SelectedAction())));
    edit_->setKeySequence(shortcuts_.GetShortcut(SelectedContext(), SelectedAction()));
}

void ShortcutsPage::TryBind(const QKeySequence& sequence)
{
    if (!HasSelection()) {
        return;
    }
    const KeyContext context = SelectedContext();
    const KeyAction action = SelectedAction();
    if (sequence == shortcuts_.GetShortcut(context, action)) {
        HideConflict();
        return;
    }
    const QList<ShortcutConflict> conflicts = shortcuts_.GetConflicts(context, sequence, action);
    if (!conflicts.isEmpty()) {
        ShowConflict(conflicts, sequence);
        return;
    }
    HideConflict();
    // The action's only key, or none (Reset, without a default).
    shortcuts_.SetShortcuts(context, action,
                            sequence.isEmpty() ? QList<QKeySequence>() : QList{sequence});
    UpdateRows();
    emit ShortcutsChanged();
}

void ShortcutsPage::OnReplace()
{
    if (!HasSelection()) {
        return;
    }
    const KeyContext context = SelectedContext();
    const KeyAction action = SelectedAction();
    // Only that key: the actions keep their others (M26).
    for (const ShortcutConflict& conflict : shortcuts_.GetConflicts(context, pending_, action)) {
        shortcuts_.RemoveShortcut(conflict.context, conflict.action, pending_);
    }
    shortcuts_.SetShortcuts(context, action, {pending_});
    HideConflict();
    edit_->setKeySequence(shortcuts_.GetShortcut(context, action));
    UpdateRows();
    emit ShortcutsChanged();
}

void ShortcutsPage::OnClear()
{
    if (!HasSelection()) {
        return;
    }
    HideConflict();
    shortcuts_.SetShortcuts(SelectedContext(), SelectedAction(), {});
    edit_->clear();
    UpdateRows();
    emit ShortcutsChanged();
}

void ShortcutsPage::OnReset()
{
    if (!HasSelection()) {
        return;
    }
    const QKeySequence default_shortcut =
        KeyboardShortcutManager::GetDefaultShortcuts(SelectedContext(), SelectedAction()).value(0);
    edit_->setKeySequence(default_shortcut);
    TryBind(default_shortcut);
}

void ShortcutsPage::OnResetAll()
{
    HideConflict();
    shortcuts_.ResetToDefaults();
    if (HasSelection()) {
        edit_->setKeySequence(shortcuts_.GetShortcut(SelectedContext(), SelectedAction()));
    }
    UpdateRows();
    emit ShortcutsChanged();
}

void ShortcutsPage::ShowConflict(const QList<ShortcutConflict>& conflicts,
                                 const QKeySequence& sequence)
{
    QStringList users;
    for (const ShortcutConflict& conflict : conflicts) {
        users << tr("“%1: %2”")
                     .arg(ContextText(conflict.context),
                          ActionText(conflict.context, conflict.action));
    }
    pending_ = sequence;
    conflict_->setText(tr("%1 is already used for %2. Replace takes it from there.")
                           .arg(Native(sequence), users.join(tr(", "))));
    conflict_->show();
    replace_->show();
}

void ShortcutsPage::HideConflict()
{
    pending_ = QKeySequence();
    conflict_->hide();
    replace_->hide();
}

void ShortcutsPage::UpdateRows()
{
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        QTreeWidgetItem* group = tree_->topLevelItem(i);
        for (int j = 0; j < group->childCount(); ++j) {
            QTreeWidgetItem* row = group->child(j);
            const auto context = static_cast<KeyContext>(row->data(0, kContextRole).toInt());
            const auto action = static_cast<KeyAction>(row->data(0, kActionRole).toInt());
            // Every key, as searched for (M26, 設計重點 6.3).
            const QList<QKeySequence> sequences = shortcuts_.GetShortcuts(context, action);
            QStringList keys;
            for (const QKeySequence& sequence : sequences) {
                keys << Native(sequence);
            }
            row->setText(1, keys.join(tr(", ")));
            QFont font = row->font(1);
            font.setBold(sequences !=
                         KeyboardShortcutManager::GetDefaultShortcuts(context, action));
            row->setFont(1, font);
        }
    }
    // What is searched for, in the keys as they are now (M15); the action
    // changed while selected stays, its new key seen.
    Filter(tree_->currentItem());
}

}  // namespace tsuzuku
