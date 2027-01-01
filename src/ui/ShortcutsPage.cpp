#include "ui/ShortcutsPage.h"

#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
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
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>
#include <optional>
#include <utility>

#include "core/ShortcutFile.h"
#include "diagnostics/LogCategories.h"
#include "utils/Paths.h"

namespace tsuzuku {

namespace {

// Where a row's context and action are kept, and whether it is listed
// without Show All (M26.5); group rows have none.
constexpr int kContextRole = Qt::UserRole;
constexpr int kActionRole = Qt::UserRole + 1;
constexpr int kBasicRole = Qt::UserRole + 2;

// A group of the list: actions of one context, in order.
struct ListedGroup {
    ShortcutsPage::Group group;
    KeyContext context;
    QList<KeyAction> actions;
};

// The groups of the list, in order, with the actions that work in this
// version: the others come with their modes and views (the reading mode,
// double pages...). Each action of a context is in one, with a default key
// or without (M15: Image Information and Error List were left out since
// M10). The groups and their order: docs/milestones/M26.5-shared-actions.md,
// 圖 1.
const QList<ListedGroup>& ListedGroups()
{
    static const QList<ListedGroup> listed{
        // Opening, the modes (1, 2, 3, M14-09) with zooming in and out (the
        // modes' before M26.5), going (the folders as well), the windows of
        // the program, exiting.
        {ShortcutsPage::Group::Global,
         KeyContext::Global,
         {KeyAction::OpenFile,
          KeyAction::OpenFolder,
          KeyAction::ToggleThumbnailMode,
          KeyAction::TogglePreviewMode,
          KeyAction::ToggleReadingMode,
          KeyAction::ZoomIn,
          KeyAction::ZoomOut,
          KeyAction::ToggleFullscreen,
          KeyAction::ToggleImmersiveMode,  // M28.5
          KeyAction::ToggleFolderTree,     // M28.5
          KeyAction::Refresh,
          KeyAction::GoBack,
          KeyAction::GoForward,
          KeyAction::GoUp,
          KeyAction::FocusLocation,  // M28
          KeyAction::NextFolder,
          KeyAction::PreviousFolder,
          KeyAction::AllReadingHistory,  // M30
          KeyAction::ShowImageInfo,
          KeyAction::ShowErrorList,
          KeyAction::ToggleDebugOverlay,
          KeyAction::Settings,
          KeyAction::UserGuide,  // M30-09
          KeyAction::Quit}},
        // 圖 1, 4: the file operations of the File and the Edit menu (M6.5),
        // global.
        {ShortcutsPage::Group::FileOperations,
         KeyContext::Global,
         {KeyAction::OpenExternally, KeyAction::ShowInExplorer, KeyAction::NewFolder,
          KeyAction::MoveToTrash, KeyAction::Rename, KeyAction::Undo, KeyAction::Redo,
          KeyAction::Cut, KeyAction::Copy, KeyAction::Paste, KeyAction::CopyImage}},
        // The bookmarks bar and the Bookmarks menu (M18), global.
        {ShortcutsPage::Group::Bookmarks,
         KeyContext::Global,
         {KeyAction::ToggleBookmarksBar, KeyAction::AddBookmark, KeyAction::BookmarkManager}},
        // The preview mode's (docs/milestones/M12-animation.md, 介面) and the
        // reading mode's (M16.5), one group since M26.5.
        {ShortcutsPage::Group::Animation,
         KeyContext::Animation,
         {KeyAction::ToggleAnimation, KeyAction::NextFrame, KeyAction::PreviousFrame,
          KeyAction::SpeedUpAnimation, KeyAction::SlowDownAnimation, KeyAction::ResetAnimationSpeed,
          KeyAction::ToggleAnimationAutoplay, KeyAction::ToggleAnimationLoop}},
        {ShortcutsPage::Group::ThumbnailMode,
         KeyContext::ThumbnailMode,
         {KeyAction::OpenSelected, KeyAction::SelectAll, KeyAction::Search,
          KeyAction::ExpandAllGroups, KeyAction::CollapseAllGroups,  // M29
          KeyAction::SelectNext, KeyAction::SelectPrevious, KeyAction::SelectUp,
          KeyAction::SelectDown}},
        // By kind (M26-07): turning pages, → and ← first (M26.5), scrolling,
        // zooming, double pages, the others; the reading mode's alike.
        {ShortcutsPage::Group::PreviewMode,
         KeyContext::PreviewMode,
         {KeyAction::TurnPageRight, KeyAction::TurnPageLeft, KeyAction::NextImage,
          KeyAction::PreviousImage, KeyAction::FirstImage, KeyAction::LastImage,
          KeyAction::GoToPage, KeyAction::ScrollDown, KeyAction::ScrollUp, KeyAction::PageDown,
          KeyAction::PageUp, KeyAction::ZoomFit, KeyAction::ZoomOriginal,
          KeyAction::InputZoom,  // M14
          KeyAction::SwitchDisplayMode,
          // docs/milestones/M13-double-page.md, 圖 5.
          KeyAction::ToggleDoublePage, KeyAction::ToggleFirstPageSingle,
          KeyAction::ToggleWidePageSingle, KeyAction::ShiftPagePairing,
          KeyAction::ShiftPagePairingAfter, KeyAction::SwitchInterpolation,
          KeyAction::RotateClockwise, KeyAction::RotateCounterclockwise,
          KeyAction::FlipHorizontally, KeyAction::FlipVertically,  // M27
          KeyAction::ToggleControlBars, KeyAction::LeaveMode}},    // M26
        // docs/milestones/M14-reading-mode.md, 快速鍵, by kind as in the
        // preview mode (M26-07): the first and the last page after the
        // previous one, as there (M26.5).
        {ShortcutsPage::Group::ReadingMode,
         KeyContext::ReadingMode,
         {KeyAction::NextImage, KeyAction::PreviousImage, KeyAction::ScrollToTop,
          KeyAction::ScrollToBottom, KeyAction::GoToPage, KeyAction::ScrollDown,
          KeyAction::ScrollUp, KeyAction::PageDown, KeyAction::PageUp, KeyAction::ZoomFit,
          KeyAction::ZoomOriginal,
          KeyAction::SwitchDisplayMode,  // M14-01
          KeyAction::InputZoom, KeyAction::SwitchInterpolation, KeyAction::ToggleControlBars,
          KeyAction::LeaveMode}},  // M26
    };
    return listed;
}

// Listed without Show All: the actions changed most (M26.5, 圖 1: those
// without ＊). The program decides which.
bool IsBasic(KeyContext context, KeyAction action)
{
    static const QList<std::pair<KeyContext, QList<KeyAction>>> basic{
        {KeyContext::Global,
         {KeyAction::OpenFile, KeyAction::OpenFolder, KeyAction::ToggleThumbnailMode,
          KeyAction::TogglePreviewMode, KeyAction::ToggleReadingMode, KeyAction::ZoomIn,
          KeyAction::ZoomOut, KeyAction::ToggleFullscreen,
          // No key unless one is set: where those who want one look
          // (docs/milestones/M28.5-left-bar.md, 設計重點 10.2).
          KeyAction::ToggleFolderTree, KeyAction::NextFolder, KeyAction::PreviousFolder}},
        {KeyContext::PreviewMode,
         {KeyAction::TurnPageRight, KeyAction::TurnPageLeft, KeyAction::NextImage,
          KeyAction::PreviousImage, KeyAction::ScrollDown, KeyAction::ScrollUp, KeyAction::PageDown,
          KeyAction::PageUp, KeyAction::ZoomFit, KeyAction::ZoomOriginal,
          KeyAction::SwitchDisplayMode, KeyAction::ToggleDoublePage}},
        {KeyContext::ReadingMode,
         {KeyAction::NextImage, KeyAction::PreviousImage, KeyAction::ScrollDown,
          KeyAction::ScrollUp, KeyAction::PageDown, KeyAction::PageUp, KeyAction::ZoomFit,
          KeyAction::ZoomOriginal, KeyAction::SwitchDisplayMode}},
    };
    return std::any_of(basic.cbegin(), basic.cend(), [context, action](const auto& each) {
        return each.first == context && each.second.contains(action);
    });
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
    // The actions changed most, or all of them (M26.5, 圖 1, 2): not a
    // setting, not pressed as the dialog is made each time the settings open.
    show_all_ = new QPushButton(tr("S&how All"), this);
    show_all_->setObjectName(QStringLiteral("shortcutShowAll"));
    show_all_->setCheckable(true);
    // Pressed, the action changed while selected stays (no longer what is
    // searched for); released, it goes as when the search is cleared.
    connect(show_all_, &QPushButton::toggled, this,
            [this](bool all) { Filter(all ? tree_->currentItem() : nullptr); });

    tree_ = new QTreeWidget(this);
    tree_->setObjectName(QStringLiteral("shortcutTree"));
    tree_->setColumnCount(2);
    tree_->setHeaderLabels({tr("Action"), tr("Shortcut")});
    // The line between the columns can be dragged (M6-03); the shortcuts
    // take the rest of the width. The names get their width when the page is
    // shown first (showEvent()).
    tree_->header()->setSectionResizeMode(0, QHeaderView::Interactive);
    tree_->header()->setStretchLastSection(true);
    for (const ListedGroup& each : ListedGroups()) {
        auto* group = new QTreeWidgetItem(tree_, {GroupText(each.group)});
        group->setFlags(Qt::ItemIsEnabled);  // a heading, not chosen
        for (const KeyAction action : each.actions) {
            auto* row = new QTreeWidgetItem(group, {ActionText(each.context, action)});
            row->setData(0, kContextRole, static_cast<int>(each.context));
            row->setData(0, kActionRole, static_cast<int>(action));
            row->setData(0, kBasicRole, IsBasic(each.context, action));
        }
    }
    tree_->expandAll();

    selected_ = new QLabel(this);
    selected_->setObjectName(QStringLiteral("shortcutSelected"));
    // A box for each key an action may have, the first the one menus show,
    // each with its Clear (M26, 圖 1). Clear without a letter: the three would
    // share it, and a letter is used once on a page (M15).
    for (qsizetype i = 0; i < KeyboardShortcutManager::kMaxShortcuts; ++i) {
        KeyBox box;
        box.edit = new QKeySequenceEdit(this);
        box.edit->setObjectName(QStringLiteral("shortcutEdit%1").arg(i + 1));
        box.edit->setMaximumSequenceLength(1);  // one key combination, no chords
        // Tab and Shift+Tab move on, as elsewhere: Qt's own ending keys are
        // Tab and Backtab without Shift, and Shift+Tab, Backtab with Shift,
        // was recorded. Esc leaves the box (eventFilter()). None can be
        // recorded: the tip says so, and how the control bars' Tab comes back
        // (ST-06, R2-U141, M31.5).
        box.edit->setFinishingKeyCombinations({QKeyCombination(Qt::Key_Tab),
                                               QKeyCombination(Qt::Key_Backtab),
                                               QKeyCombination(Qt::ShiftModifier, Qt::Key_Backtab),
                                               QKeyCombination(Qt::ShiftModifier, Qt::Key_Tab)});
        box.edit->setToolTip(
            tr("Press the keys for the action. Tab and Esc leave this box, so "
               "they cannot be set here: Restore gives an action its default keys "
               "back, Tab too."));
        box.clear = new QPushButton(tr("Clear"), this);
        box.clear->setObjectName(QStringLiteral("shortcutClear%1").arg(i + 1));
        boxes_.append(box);
    }
    reset_ = new QPushButton(tr("Re&store"), this);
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
    auto* reset_all = new QPushButton(tr("Restore &All"), this);
    reset_all->setObjectName(QStringLiteral("shortcutResetAll"));

    // Reset beside the last box, on the right as Replace and Reset All.
    auto* keys_grid = new QGridLayout;
    int row = 0;
    for (const KeyBox& box : std::as_const(boxes_)) {
        keys_grid->addWidget(box.edit, row, 0);
        keys_grid->addWidget(box.clear, row, 1);
        ++row;
    }
    keys_grid->addWidget(reset_, row - 1, 2);
    keys_grid->setColumnStretch(0, 1);
    auto* conflict_row = new QHBoxLayout;
    conflict_row->addWidget(conflict_, 1);
    conflict_row->addWidget(replace_);
    auto* bottom_row = new QHBoxLayout;
    bottom_row->addWidget(import_button);
    bottom_row->addWidget(export_button);
    bottom_row->addStretch();
    bottom_row->addWidget(reset_all);

    // Show All beside the search, on the right (圖 1).
    auto* search_row = new QHBoxLayout;
    search_row->addWidget(search_, 1);
    search_row->addWidget(show_all_);

    auto* layout = new QVBoxLayout(this);
    // The dialog's page around it, as the other pages' (SettingsDialog; M31.5).
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addLayout(search_row);
    layout->addWidget(tree_, 1);
    layout->addWidget(selected_);
    layout->addLayout(keys_grid);
    layout->addLayout(conflict_row);
    layout->addLayout(bottom_row);

    connect(tree_, &QTreeWidget::currentItemChanged, this, &ShortcutsPage::OnCurrentItemChanged);
    for (qsizetype i = 0; i < boxes_.size(); ++i) {
        boxes_[i].edit->installEventFilter(this);
        connect(boxes_[i].edit, &QKeySequenceEdit::editingFinished, this,
                [this, i] { OnEditingFinished(i); });
        connect(boxes_[i].clear, &QPushButton::clicked, this, [this, i] { OnClear(i); });
    }
    connect(replace_, &QPushButton::clicked, this, &ShortcutsPage::OnReplace);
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
    UpdateListMinimum();
    // In the font the controls have once shown (the size of the interface
    // comes with the style sheet then); afterwards the user's width stays.
    if (!columns_sized_) {
        columns_sized_ = true;
        // For the names of every action, those listed only with Show All too
        // (M26.5): the rows hidden are not measured.
        QList<QTreeWidgetItem*> hidden;
        for (QTreeWidgetItemIterator it(tree_); *it != nullptr; ++it) {
            if ((*it)->isHidden()) {
                hidden << *it;
                (*it)->setHidden(false);
            }
        }
        tree_->resizeColumnToContents(0);
        for (QTreeWidgetItem* item : std::as_const(hidden)) {
            item->setHidden(true);
        }
        // A little room before the shortcuts.
        tree_->setColumnWidth(0,
                              tree_->columnWidth(0) + 2 * tree_->fontMetrics().averageCharWidth());
    }
}

void ShortcutsPage::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::FontChange || event->type() == QEvent::StyleChange) {
        UpdateListMinimum();
    }
}

void ShortcutsPage::UpdateListMinimum()
{
    constexpr int kMinListRows = 6;
    const int row = std::max(tree_->sizeHintForRow(0), tree_->fontMetrics().height());
    const int header = tree_->header()->isHidden() ? 0 : tree_->header()->sizeHint().height();
    tree_->setMinimumHeight(kMinListRows * row + header + 2 * tree_->frameWidth());
}

bool ShortcutsPage::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == search_ && event->type() == QEvent::KeyPress &&
        static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape && !search_->text().isEmpty()) {
        search_->clear();
        return true;
    }
    if (event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        for (KeyBox& box : boxes_) {
            if (watched != box.edit) {
                continue;
            }
            // Esc leaves the box, the keys as they were, as in the fields
            // (M23-02): recorded, it was the action's key (R2-U141, M31.5).
            // The list has the focus back; the settings stay open.
            if (key->key() == Qt::Key_Escape && key->modifiers() == Qt::NoModifier) {
                // A key still held down, the box recording it (it ends at
                // the release): not it either, as leaving ends the recording
                // (code review, M31.5).
                box.key_pressed = false;
                tree_->setFocus(Qt::OtherFocusReason);
                return true;
            }
            // Tab and Shift+Tab end the recording: not a key pressed (ST-02,
            // M31.5: the first key of a chord imported was bound).
            if (box.edit->finishingKeyCombinations().contains(key->keyCombination())) {
                break;
            }
            switch (key->key()) {
                case Qt::Key_Control:
                case Qt::Key_Shift:
                case Qt::Key_Meta:
                case Qt::Key_Alt:
                case Qt::Key_AltGr:
                case Qt::Key_unknown:
                    break;  // a modifier alone (Shift: the input method's switch)
                default:
                    box.key_pressed = true;
                    break;
            }
        }
    }
    return QWidget::eventFilter(watched, event);
}

void ShortcutsPage::OnEditingFinished(qsizetype box)
{
    // Only a key pressed is a new key: a modifier alone (the box clears at the
    // first key), the focus leaving (Alt+Tab), or a key that leaves it empty,
    // keeps the keys, which the boxes show again; Clear removes one (M23). So
    // the keys of a chord imported, which a box cannot show whole, stay when
    // it is only left.
    const bool pressed = boxes_[box].key_pressed;
    boxes_[box].key_pressed = false;
    if (!HasSelection()) {
        return;
    }
    // The keypad's Enter as the main one (M26-01).
    const QKeySequence sequence =
        KeyboardShortcutManager::Normalized(boxes_[box].edit->keySequence());
    const QList<QKeySequence> keys = shortcuts_.GetShortcuts(SelectedContext(), SelectedAction());
    if (!pressed || sequence.isEmpty()) {
        // As they were: the keys waiting for Replace, or the action's.
        ShowKeys(replace_->isHidden() ? keys : pending_);
        return;
    }
    // In the box's place, or after the others: no gap between them (M26).
    QList<QKeySequence> others = keys;
    if (box < others.size()) {
        if (others[box] == sequence) {  // the same key again
            HideConflict();
            ShowKeys(keys);
            return;
        }
        others.removeAt(box);
    }
    for (const QKeySequence& other : std::as_const(others)) {
        if (KeyboardShortcutManager::Overlaps(other, sequence)) {
            ShowOwnKey(sequence);
            ShowKeys(keys);
            return;
        }
    }
    others.insert(std::min(box, others.size()), sequence);
    TryApply(others);
}

void ShortcutsPage::Filter(const QTreeWidgetItem* keep)
{
    const QString text = search_->text().trimmed();
    const bool all = show_all_->isChecked();
    const auto has = [&text](const QString& name) {
        return name.contains(text, Qt::CaseInsensitive);
    };
    for (int i = 0; i < tree_->topLevelItemCount(); ++i) {
        QTreeWidgetItem* group = tree_->topLevelItem(i);
        const bool whole = !text.isEmpty() && has(group->text(0));
        bool any = false;
        for (int j = 0; j < group->childCount(); ++j) {
            QTreeWidgetItem* row = group->child(j);
            const bool listed = text.isEmpty() ? all || row->data(0, kBasicRole).toBool()
                                               : whole || has(row->text(0)) || has(row->text(1));
            const bool shown = listed || row == keep;
            row->setHidden(!shown);
            any = any || shown;
        }
        group->setHidden(!any);  // a group without such actions too (圖 1, 2)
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
        case KeyContext::Animation:
            return tr("Animation");
    }
    return {};
}

QString ShortcutsPage::GroupText(Group group)
{
    switch (group) {
        case Group::Global:
            return ContextText(KeyContext::Global);
        case Group::FileOperations:
            return tr("File Operations");
        case Group::Bookmarks:
            return tr("Bookmarks");
        case Group::Animation:
            return ContextText(KeyContext::Animation);
        case Group::ThumbnailMode:
            return ContextText(KeyContext::ThumbnailMode);
        case Group::PreviewMode:
            return ContextText(KeyContext::PreviewMode);
        case Group::ReadingMode:
            return ContextText(KeyContext::ReadingMode);
    }
    return {};
}

ShortcutsPage::Group ShortcutsPage::GroupOf(KeyContext context, KeyAction action)
{
    for (const ListedGroup& each : ListedGroups()) {
        if (each.context == context && each.actions.contains(action)) {
            return each.group;
        }
    }
    // Each action is listed (test_SettingsDialog); one that were not, in its
    // context's first group.
    for (const ListedGroup& each : ListedGroups()) {
        if (each.context == context) {
            return each.group;
        }
    }
    return Group::Global;
}

QList<ShortcutsPage::Group> ShortcutsPage::GroupsIn(KeyContext context)
{
    QList<Group> groups;
    for (const ListedGroup& each : ListedGroups()) {
        if (each.context == context) {
            groups << each.group;
        }
    }
    return groups;
}

QList<KeyAction> ShortcutsPage::GroupActions(Group group)
{
    for (const ListedGroup& each : ListedGroups()) {
        if (each.group == group) {
            return each.actions;
        }
    }
    return {};
}

QString ShortcutsPage::ActionText(KeyContext context, KeyAction action)
{
    // Zooming in and out, global (M26.5), is the thumbnail size there: as the
    // thumbnail mode's actions were named.
    if (context == KeyContext::ThumbnailMode) {
        switch (action) {
            case KeyAction::ZoomIn:
                return tr("Larger Thumbnails");
            case KeyAction::ZoomOut:
                return tr("Smaller Thumbnails");
            default:
                break;
        }
    }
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
        case KeyAction::FocusLocation:
            return tr("Go to the Address Bar");
        case KeyAction::Refresh:
            return tr("Refresh");
        case KeyAction::ShowImageInfo:
            return tr("Image Information");
        case KeyAction::ShowErrorList:
            return tr("Error List");
        case KeyAction::AllReadingHistory:
            return tr("Reading History Manager");
        case KeyAction::UserGuide:
            return tr("User Guide");
        case KeyAction::ToggleDebugOverlay:
            return tr("Performance Information (Debugging)");  // R2-U24, M32
        case KeyAction::CopyImage:
            return tr("Copy Image");
        case KeyAction::Cut:
            return tr("Cut");
        case KeyAction::Copy:
            return tr("Copy");
        case KeyAction::Paste:
            return tr("Paste");
        case KeyAction::Undo:
            return tr("Undo");
        case KeyAction::Redo:
            return tr("Redo");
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
            return tr("Bookmarks Bar");
        case KeyAction::ToggleFolderTree:
            return tr("Folder Tree");
        case KeyAction::ToggleImmersiveMode:
            return tr("Immersive Mode");
        case KeyAction::NextImage:
            return tr("Next Page");
        case KeyAction::PreviousImage:
            return tr("Previous Page");
        // As a book's page is turned over (M26.5-01): → and ← unless set.
        case KeyAction::TurnPageRight:
            return tr("Turn Page Left to Right");
        case KeyAction::TurnPageLeft:
            return tr("Turn Page Right to Left");
        case KeyAction::FirstImage:
        case KeyAction::ScrollToTop:  // the reading mode's, as its menu names it (M26.5)
            return tr("First Page");
        case KeyAction::LastImage:
        case KeyAction::ScrollToBottom:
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
        case KeyAction::FlipHorizontally:
            return tr("Flip Horizontally");
        case KeyAction::FlipVertically:
            return tr("Flip Vertically");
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
            return tr("Cover on Its Own");
        case KeyAction::ToggleWidePageSingle:
            return tr("Wide Pages on Their Own");
        case KeyAction::SwitchDisplayMode:
            return tr("Switch the Display Mode");
        case KeyAction::SwitchInterpolation:
            return tr("Switch the Scaling Quality");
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
            return tr("Restore the Playback Speed");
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
        case KeyAction::Search:
            return tr("Search");
        case KeyAction::ExpandAllGroups:
            return tr("Expand All Groups");
        case KeyAction::CollapseAllGroups:
            return tr("Collapse All Groups");
        case KeyAction::ScrollDown:
            return tr("Scroll Down");
        case KeyAction::ScrollUp:
            return tr("Scroll Up");
        case KeyAction::PageDown:
            return tr("Page Down");
        case KeyAction::PageUp:
            return tr("Page Up");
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
        ShowKeys(shortcuts_.GetShortcuts(SelectedContext(), SelectedAction()));
    }
    UpdateRows();
    emit ShortcutsChanged();
    return issues;
}

QString ShortcutsPage::IssueText(const ShortcutLoadIssue& issue)
{
    // As the list names them (M26.5, 圖 1, 10).
    const auto named = [](KeyContext context, KeyAction action) {
        return tr("“%1: %2”").arg(GroupText(GroupOf(context, action)), ActionText(context, action));
    };
    const QString key = Native(QKeySequence::fromString(issue.value, QKeySequence::PortableText));
    switch (issue.kind) {
        case ShortcutLoadIssue::Kind::UnknownContext:
        case ShortcutLoadIssue::Kind::UnknownAction:
            return tr("Not recognized, skipped: %1").arg(issue.name);
        case ShortcutLoadIssue::Kind::NotAnObject:
        case ShortcutLoadIssue::Kind::NotAStringOrArray:
            return tr("Not a shortcut, skipped: %1").arg(issue.name);
        case ShortcutLoadIssue::Kind::NotAKeySequence:
            return tr("Not a key, skipped: %1 (%2)").arg(issue.name, issue.value);
        case ShortcutLoadIssue::Kind::Repeated:
            return tr("Listed twice, skipped: %1 (%2)").arg(issue.name, key);
        case ShortcutLoadIssue::Kind::MoreIssues:
            return tr("And %1 more (see the log)").arg(issue.more);
        case ShortcutLoadIssue::Kind::TooManyKeys:
            if (issue.more > 0) {  // more than kMaxKeysRead: the number of them
                return tr("More than %1 keys, skipped: %2 (%3 keys)")
                    .arg(QString::number(KeyboardShortcutManager::kMaxShortcuts), issue.name)
                    .arg(QKeySequence::listFromString(issue.value, QKeySequence::PortableText)
                             .size() +
                         issue.more);
            }
            return tr("More than %1 keys, skipped: %2 (%3)")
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
        case ShortcutLoadIssue::Kind::NotAVersion:
            return tr("Not a version, skipped: %1 (%2)").arg(issue.name, issue.value);
        case ShortcutLoadIssue::Kind::Converted:
        case ShortcutLoadIssue::Kind::NotTakenOver:
            return {};
    }
    return issue.name;
}

QStringList ShortcutsPage::IssueLines(const QList<ShortcutLoadIssue>& issues)
{
    QStringList lines;
    for (const ShortcutLoadIssue& issue : issues) {
        if (!issue.IsNote()) {
            lines << IssueText(issue);
        }
    }
    return lines;
}

void ShortcutsPage::OnExport()
{
    const QString path = QFileDialog::getSaveFileName(
        this, tr("Export Shortcuts"),
        QDir(QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation))
            .filePath(QStringLiteral("tsuzuku-shortcuts.json")),
        tr("Shortcut files (*.json)"));
    if (!path.isEmpty()) {
        ExportAs(path);
    }
}

void ShortcutsPage::ExportAs(const QString& chosen)
{
    const QString path = WithSuffix(chosen, QStringLiteral("json"));
    QString error;
    if (!ExportTo(path, &error)) {
        qCWarning(lcUi).noquote() << "Cannot export the shortcuts to"
                                  << QDir::toNativeSeparators(path) << ":" << error;
        QMessageBox box(QMessageBox::Warning, tr("Export Shortcuts"),
                        tr("Cannot write %1: %2").arg(QDir::toNativeSeparators(path), error),
                        QMessageBox::Ok, this);
        ShowBox(box);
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
    if (!path.isEmpty()) {
        ImportFrom(path);
    }
}

void ShortcutsPage::ImportFrom(const QString& path)
{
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
        QMessageBox box(QMessageBox::Warning, tr("Import Shortcuts"), text, QMessageBox::Ok, this);
        ShowBox(box);
        return;
    }
    // Replacing them is undone only by importing what was before: asked.
    QMessageBox question(QMessageBox::Question, tr("Import Shortcuts"),
                         tr("Replace the shortcuts with those of %1? The actions it does "
                            "not have go back to their defaults.")
                             .arg(name),
                         QMessageBox::Yes | QMessageBox::No, this);
    question.setDefaultButton(QMessageBox::No);
    if (ShowBox(question) != QMessageBox::Yes) {
        return;
    }
    qCInfo(lcUi).noquote() << "Importing the shortcuts of" << native;
    const QList<ShortcutLoadIssue> issues = Import(*shortcuts);
    for (const ShortcutLoadIssue& issue : issues) {
        qCInfo(lcUi).noquote() << KeyboardShortcutManager::Describe(issue);
    }
    // The first kMaxImportLines, the others counted, all in the log: a file
    // of thousands made the box taller than the screen (ST-10, M31.5).
    constexpr qsizetype kMaxImportLines = 20;
    QStringList lines = IssueLines(issues);
    qsizetype more = 0;
    if (!issues.isEmpty() && issues.last().kind == ShortcutLoadIssue::Kind::MoreIssues) {
        more = issues.last().more;
        lines.removeLast();  // said below, with the others not listed
    }
    if (lines.size() > kMaxImportLines) {
        more += lines.size() - kMaxImportLines;
        lines.resize(kMaxImportLines);
    }
    if (more > 0) {
        lines << tr("And %1 more (see the log)").arg(more);
    }
    if (!lines.isEmpty()) {
        QMessageBox box(QMessageBox::Information, tr("Import Shortcuts"),
                        tr("Imported, but for these:") + QStringLiteral("\n\n") + lines.join(u'\n'),
                        QMessageBox::Ok, this);
        ShowBox(box);
    }
}

int ShortcutsPage::ShowBox(QMessageBox& box)
{
    // The files' names and paths as written, which can look like HTML (M31.5;
    // the others of M31, R2-B01).
    box.setTextFormat(Qt::PlainText);
    return show_box_ ? show_box_(box) : box.exec();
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
    for (const KeyBox& box : std::as_const(boxes_)) {
        box.edit->setEnabled(selected);
    }
    reset_->setEnabled(selected);
    if (!selected) {
        selected_->setText(tr("Choose an action, then press the new shortcut."));
        ShowKeys({});
        return;
    }
    // With its group, as listed (M26.5, 圖 1, 10).
    selected_->setText(tr("%1: %2").arg(GroupText(GroupOf(SelectedContext(), SelectedAction())),
                                        ActionText(SelectedContext(), SelectedAction())));
    ShowKeys(shortcuts_.GetShortcuts(SelectedContext(), SelectedAction()));
}

void ShortcutsPage::TryApply(const QList<QKeySequence>& keys)
{
    const KeyContext context = SelectedContext();
    const KeyAction action = SelectedAction();
    if (keys == shortcuts_.GetShortcuts(context, action)) {
        HideConflict();
        ShowKeys(keys);
        return;
    }
    TakenKeys taken;
    for (const QKeySequence& key : keys) {
        const QList<ShortcutConflict> conflicts = shortcuts_.GetConflicts(context, key, action);
        if (!conflicts.isEmpty()) {
            taken.append({key, conflicts});
        }
    }
    if (!taken.isEmpty()) {
        ShowConflict(taken, keys);
        return;
    }
    HideConflict();
    shortcuts_.SetShortcuts(context, action, keys);
    ShowKeys(shortcuts_.GetShortcuts(context, action));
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
    // Only those keys: the actions keep their others (M26).
    for (const QKeySequence& key : std::as_const(pending_)) {
        for (const ShortcutConflict& conflict : shortcuts_.GetConflicts(context, key, action)) {
            shortcuts_.RemoveShortcut(conflict.context, conflict.action, key);
        }
    }
    shortcuts_.SetShortcuts(context, action, pending_);
    HideConflict();
    ShowKeys(shortcuts_.GetShortcuts(context, action));
    UpdateRows();
    emit ShortcutsChanged();
}

void ShortcutsPage::OnClear(qsizetype box)
{
    if (!HasSelection()) {
        return;
    }
    // A key waiting for Replace, which the box shows, is all it gives up:
    // the key the action has there, not shown, stays (R2-U140, M31.5; M26
    // removed both).
    if (!replace_->isHidden()) {
        HideConflict();
        ShowKeys(shortcuts_.GetShortcuts(SelectedContext(), SelectedAction()));
        return;
    }
    HideConflict();
    const KeyContext context = SelectedContext();
    const KeyAction action = SelectedAction();
    QList<QKeySequence> keys = shortcuts_.GetShortcuts(context, action);
    if (box < keys.size()) {
        keys.removeAt(box);
        shortcuts_.SetShortcuts(context, action, keys);
        UpdateRows();
        emit ShortcutsChanged();
    }
    ShowKeys(shortcuts_.GetShortcuts(context, action));
}

void ShortcutsPage::OnReset()
{
    if (!HasSelection()) {
        return;
    }
    TryApply(KeyboardShortcutManager::GetDefaultShortcuts(SelectedContext(), SelectedAction()));
}

void ShortcutsPage::OnResetAll()
{
    // Asked first, as Import is (R2-U137, M31.5: Alt+A gave every action its
    // default keys back at once): undone only by setting them again. None
    // changed, nothing is lost.
    if (!shortcuts_.SaveToSettings().isEmpty()) {
        QMessageBox question(QMessageBox::Question, tr("Restore All"),
                             tr("Give every action its default keys back? The keys you set are "
                                "lost."),
                             QMessageBox::Yes | QMessageBox::No, this);
        question.setDefaultButton(QMessageBox::No);
        if (ShowBox(question) != QMessageBox::Yes) {
            return;
        }
    }
    ResetAll();
}

void ShortcutsPage::ResetAll()
{
    HideConflict();
    shortcuts_.ResetToDefaults();
    if (HasSelection()) {
        ShowKeys(shortcuts_.GetShortcuts(SelectedContext(), SelectedAction()));
    }
    UpdateRows();
    emit ShortcutsChanged();
}

void ShortcutsPage::ShowKeys(const QList<QKeySequence>& keys)
{
    const bool selected = HasSelection();
    for (qsizetype i = 0; i < boxes_.size(); ++i) {
        boxes_[i].edit->setKeySequence(keys.value(i));
        boxes_[i].clear->setEnabled(selected && i < keys.size());
    }
}

void ShortcutsPage::ShowConflict(const TakenKeys& taken, const QList<QKeySequence>& keys)
{
    // Each key another action has, with that action (M26: Reset may bring
    // back more than one), named with its group: it may be one not listed
    // without Show All (M26.5, 圖 1, 10).
    QStringList lines;
    for (const auto& [key, conflicts] : taken) {
        QStringList users;
        for (const ShortcutConflict& conflict : conflicts) {
            users << tr("“%1: %2”")
                         .arg(GroupText(GroupOf(conflict.context, conflict.action)),
                              ActionText(conflict.context, conflict.action));
        }
        lines << tr("%1 is already used for %2. Replace takes it from there.")
                     .arg(Native(key), users.join(tr(", ")));
    }
    pending_ = keys;
    conflict_->setText(lines.join(u'\n'));
    conflict_->show();
    replace_->show();
    ShowKeys(keys);
}

void ShortcutsPage::ShowOwnKey(const QKeySequence& sequence)
{
    pending_.clear();
    conflict_->setText(tr("%1 is already used for this action.").arg(Native(sequence)));
    conflict_->show();
    replace_->hide();
}

void ShortcutsPage::HideConflict()
{
    pending_.clear();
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
