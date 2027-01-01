#include "ui/MainWindow.h"

#include <algorithm>
#include <cstdlib>
#include <functional>
#include <utility>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCloseEvent>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QHash>
#include <QJsonObject>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QMouseEvent>
#include <QPointer>
#include <QPushButton>
#include <QRegion>
#include <QRegularExpression>
#include <QRegularExpressionValidator>
#include <QSignalBlocker>
#include <QStackedWidget>
#include <QStatusBar>
#include <QThread>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QWindow>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include "archive/ArchiveDataCache.h"
#include "core/AppPaths.h"
#include "core/FileOperations.h"
#include "core/MemoryWatch.h"
#include "core/NameFilter.h"
#include "core/PageGeometry.h"
#include "core/PagePairing.h"
#include "core/ReadingLayout.h"
#include "core/SettingSteps.h"
#include "core/Settings.h"
#include "core/UiLanguage.h"
#include "diagnostics/CrashHandler.h"
#include "diagnostics/EnvironmentInfo.h"
#include "diagnostics/LogCategories.h"
#include "diagnostics/Logger.h"
#include "image/ThumbnailService.h"
#include "ui/AboutDialog.h"
#include "ui/AnimationText.h"
#include "ui/Appearance.h"
#include "ui/BookmarkBar.h"
#include "ui/BookmarkBubble.h"
#include "ui/BookmarkManagerDialog.h"
#include "ui/BookmarkPrompts.h"
#include "ui/EdgePixelForwarder.h"
#include "ui/ElidedLabel.h"
#include "ui/ErrorListDialog.h"
#include "ui/ErrorText.h"
#include "ui/FileActions.h"
#include "ui/FolderTreeView.h"
#include "ui/FrozenView.h"
#include "ui/IconBar.h"
#include "ui/Icons.h"
#include "ui/ImageInfoDialog.h"
#include "ui/LoadingIndicator.h"
#include "ui/MenuSection.h"
#include "ui/OverlayScrollBar.h"
#include "ui/PageSlider.h"
#include "ui/PageSliderPreview.h"
#include "ui/PlainText.h"
#include "ui/PreviewPanel.h"
#include "ui/ReadingHistoryDialog.h"
#include "ui/ReadingHistoryText.h"
#include "ui/ReadingPanel.h"
#include "ui/ResultsTag.h"
#include "ui/SettingsDialog.h"
#include "ui/ShortcutsPage.h"
#include "ui/SidePanel.h"
#include "ui/SizeText.h"
#include "ui/SystemOpen.h"
#include "ui/Theme.h"
#include "ui/ThumbnailModel.h"
#include "ui/ThumbnailPanel.h"
#include "ui/ToastStack.h"
#include "ui/TreeFindBar.h"
#include "ui/WelcomeView.h"
#include "utils/TaskScheduler.h"

namespace tsuzuku {

namespace {

// Size of a new window, before the user has resized it.
constexpr QSize kDefaultSize(1200, 800);

// How long after a change of the settings they are saved: changes in a row,
// such as Ctrl+wheel, are saved once.
constexpr int kSaveDelayMs = 500;
// The pointer still over the page in full screen this long: hidden (M16).
constexpr int kCursorHideMs = 2000;
// Between the preview and the reading modes, the view as it was stays at most
// this long (M16); the loading indicator shows over it after its 0.2 s
// (M16.5).
constexpr int kLongestFreezeMs = 500;

// Between the ends of the page slider and the edges of the window.
constexpr int kPageSliderMargin = 8;

// The auto-hidden control bars float after the mouse stayed this long at
// their place, and hide this long after it left (docs/milestones/
// M7-preview-mode.md, 控制列的隱藏).
constexpr int kBarShowDelayMs = 200;
// The page shown as a book is opened, seen this long: read to there after
// all (docs/milestones/M30-startup-history.md, M30-08): a tenth of a second
// (M30-17), against pages turned past by mistake only.
constexpr int kFirstPageRecordMs = 100;
constexpr int kBarHideDelayMs = 1000;

// A menu item's text for a button: without its mnemonic, also a
// translation's "(&N)"; "&&" is an ampersand.
QString WithoutMnemonic(const QString& text)
{
    static const QRegularExpression in_brackets(QStringLiteral("\\(&[^&)]\\)"));
    const QString without_brackets = QString(text).remove(in_brackets);
    QString plain;
    for (qsizetype i = 0; i < without_brackets.size(); ++i) {
        if (without_brackets.at(i) == u'&' && i + 1 < without_brackets.size()) {
            ++i;  // the letter after it, or the second of "&&"
        }
        plain.append(without_brackets.at(i));
    }
    return plain.trimmed();
}

// A toolbar button's tooltip (M26): its name and its first key, as its menu
// item shows it, as in "Back (Alt+Left)"; without keys, the name.
QString WithKey(const QString& name, const QKeySequence& key)
{
    const QString text = key.toString(QKeySequence::NativeText);
    return text.isEmpty() ? name
                          : MainWindow::tr("%1 (%2)", "a button and its key").arg(name, text);
}

// The text of a menu's own item for action (a context menu's other mode):
// action's, with its first key as a menu shows an action's.
QString MenuTextWithKey(const QAction& action)
{
    const QString key = action.shortcut().toString(QKeySequence::NativeText);
    return key.isEmpty() ? action.text() : action.text() + u'\t' + key;
}

// The local files in dropped data; web addresses and the like are left out.
QStringList LocalPaths(const QMimeData* data)
{
    QStringList paths;
    if (data == nullptr || !data->hasUrls()) {
        return paths;
    }
    for (const QUrl& url : data->urls()) {
        if (url.isLocalFile()) {
            paths << url.toLocalFile();
        }
    }
    return paths;
}

// The user guide on GitHub (docs/milestones/M30-startup-history.md, 待確認
// 問題 5): of this version, its tag's, so that it tells what this one does;
// in Chinese with the Chinese interface.
// The Chinese guide for either Chinese interface: the Simplified one's is
// not translated (docs/milestones/M33-interface-languages.md, 待確認問題 2).
QUrl UserGuideUrl(const QString& language)
{
    const QString file = language.startsWith(QLatin1String("zh"))
                             ? QStringLiteral("USER_GUIDE.zh-TW.md")
                             : QStringLiteral("USER_GUIDE.md");
    return QUrl(QStringLiteral("https://github.com/terry0174/tsuzuku/blob/v%1/docs/%2")
                    .arg(QStringLiteral(TSUZUKU_VERSION), file));
}

}  // namespace

MainWindow::MainWindow(Settings& settings, const AppPaths& paths, QWidget* parent)
    : QMainWindow(parent),
      settings_(settings),
      paths_(paths),
      history_(QDir(paths.GetDataDir()).filePath(QStringLiteral("history.json"))),
      bookmarks_(QDir(paths.GetDataDir()).filePath(QStringLiteral("bookmarks.json"))),
      search_history_(QDir(paths.GetDataDir()).filePath(QStringLiteral("search_history.json"))),
      tree_find_history_(
          QDir(paths.GetDataDir()).filePath(QStringLiteral("tree_find_history.json")))
{
    setWindowTitle(QStringLiteral("Tsuzuku"));
    setAcceptDrops(true);

    // As many as kept, before the file's entries are read (docs/milestones/
    // M30-startup-history.md, 設計重點 3.1).
    history_.SetMaxEntries(settings_.GetReadingHistoryLimit());
    // Told once the toasts are made (docs/milestones/M31-bug-fixes.md).
    QStringList data_notices;
    if (settings_.IsSaveRefused()) {
        data_notices << tr("The settings file cannot be read, so the defaults are used. Changes "
                           "to the settings are not saved this time, so that the file is kept "
                           "as it is: %1")
                            .arg(QDir::toNativeSeparators(settings_.GetFilePath()));
    }
    const ReadingHistory::LoadResult history_loaded = history_.Load();
    for (const QString& warning : history_loaded.warnings) {
        qCWarning(lcLibrary).noquote() << "Reading history:" << warning;
    }
    if (history_loaded.later_version) {
        data_notices << tr(
            "The reading history was written by a later version of Tsuzuku. The "
            "books read are not saved in it, so that what it keeps is not lost.");
    } else if (history_.IsSaveRefused()) {
        data_notices << tr("The reading history cannot be read. The books read this time are not "
                           "saved, so that the file is kept as it is: %1")
                            .arg(QDir::toNativeSeparators(history_.GetFilePath()));
    } else if (!history_loaded.backup_file.isEmpty()) {
        data_notices << tr("The reading history could not be read, so it starts empty. The old "
                           "file was renamed to %1.")
                            .arg(QFileInfo(history_loaded.backup_file).fileName());
    }
    const BookmarkStore::LoadResult bookmarks_loaded = bookmarks_.Load();
    for (const QString& warning : bookmarks_loaded.warnings) {
        qCWarning(lcLibrary).noquote() << "Bookmarks:" << warning;
    }
    if (bookmarks_loaded.later_version) {
        data_notices << tr(
            "The bookmarks were written by a later version of Tsuzuku. Bookmarks "
            "added or changed are not saved, so that what the file keeps is not "
            "lost.");
    } else if (bookmarks_.IsSaveRefused()) {
        data_notices << tr("The bookmarks cannot be read. Bookmarks added or changed this time "
                           "are not saved, so that the file is kept as it is: %1")
                            .arg(QDir::toNativeSeparators(bookmarks_.GetFilePath()));
    } else if (!bookmarks_loaded.backup_file.isEmpty()) {
        data_notices << tr("The bookmarks could not be read, so they start empty. The old file "
                           "was renamed to %1.")
                            .arg(QFileInfo(bookmarks_loaded.backup_file).fileName());
    }
    for (const QString& warning : search_history_.Load().warnings) {
        qCWarning(lcLibrary).noquote() << "Search history:" << warning;
    }
    for (const QString& warning : tree_find_history_.Load().warnings) {
        qCWarning(lcLibrary).noquote() << "Folder tree find history:" << warning;
    }

    // Those of an earlier version converted (M26.5, docs/milestones/
    // M26.5-shared-actions.md, 設計重點 4), noted; to be saved as this
    // version's, converted once.
    const QJsonObject shortcuts = settings_.GetKeyboardShortcuts();
    QStringList conversions;
    for (const QString& warning : shortcuts_.LoadFromSettings(shortcuts, &conversions)) {
        qCWarning(lcUi).noquote() << "Keyboard shortcut:" << warning;
    }
    for (const QString& conversion : std::as_const(conversions)) {
        qCInfo(lcUi).noquote() << "Keyboard shortcut:" << conversion;
    }
    if (KeyboardShortcutManager::IsEarlierVersion(shortcuts)) {
        settings_.SetKeyboardShortcuts(shortcuts_.SaveToSettings(shortcuts));
    }
    // As main() applied them before the window.
    startup_language_ = EffectiveUiLanguage(settings_.GetLanguage());
    startup_max_log_files_ = settings_.GetMaxLogFiles();
    applied_theme_ = settings_.GetTheme();
    applied_font_size_ = settings_.GetFontSize();
    applied_log_level_ = settings_.GetLogLevel();
    applied_write_crash_dump_ = settings_.GetWriteCrashDump();
    navigator_.SetSortOptions(settings_.GetSortOptions());
    // docs/milestones/M29-search-covers-sort.md, 設計重點 6: before anything
    // is listed.
    file_system_.SetShowHidden(settings_.GetShowHiddenItems());
    image_loader_.SetMaxPixels(qint64(settings_.GetMaxImageMegapixels()) * 1'000'000);
    scheduler_ =
        std::make_unique<TaskScheduler>(settings_.GetThreadCount(), settings_.GetReadThreadCount());
    scheduler_->SetMemoryBudget(qint64(settings_.GetDecodeMemoryLimitMb()) << 20);
    thumbnail_service_ = std::make_unique<ThumbnailService>(
        vfs_, image_loader_, *scheduler_, qint64(settings_.GetThumbnailMemoryLimitMb()) << 20);

    views_ = new QStackedWidget(this);
    views_->setObjectName(QStringLiteral("views"));
    thumbnails_ = new ThumbnailPanel(navigator_, settings_.GetThumbnailSize(), views_);
    thumbnails_->SetThumbnailService(thumbnail_service_.get());
    connect(thumbnail_service_.get(), &ThumbnailService::ThumbnailChanged, this,
            [this](const VfsPath& path) {
                if (selected_image_ == path) {
                    OnSelectionChanged();  // its size is known now
                }
            });
    thumbnails_->SetShortcuts(shortcuts_);
    thumbnails_->SetShowFilenames(settings_.GetShowFilenames());
    thumbnails_->SetSearchOptions(settings_.GetSearchOptions());
    thumbnails_->SetShowSearchConditions(settings_.GetShowSearchConditions());
    thumbnails_->SetSubfolderSearch(&subfolder_search_);
    thumbnails_->SetFolderImagesCheck(&folder_images_check_);
    thumbnails_->SetSearchLevels(settings_.GetSearchLevels());
    // The texts searched for, for Up and Down in the search bar (docs/
    // milestones/M29-search-covers-sort.md, 設計重點 2.6).
    thumbnails_->SetSearchHistory(search_history_.GetEntries());
    connect(thumbnails_, &ThumbnailPanel::SearchUsed, &search_history_, &SearchHistory::Add);
    connect(&search_history_, &SearchHistory::Changed, this,
            [this] { thumbnails_->SetSearchHistory(search_history_.GetEntries()); });
    // Stopped at the limit (設計重點 2.3): said until read, or until the
    // location or the search's conditions change (M29-09).
    connect(&subfolder_search_, &SubfolderSearch::Finished, this, [this](bool partial) {
        if (partial && thumbnails_->IsSearchingSubfolders()) {
            ShowToast(ThumbnailPanel::LimitNotice());  // for a while, as the others (M29-20)
        }
    });
    UpdateLastRead();
    connect(&history_, &ReadingHistory::Changed, this, &MainWindow::UpdateLastRead);
    connect(&bookmarks_, &BookmarkStore::Changed, this, &MainWindow::UpdateBookmarkStar);
    thumbnails_->SetFilenameFontSize(settings_.GetFilenameFontSize());
    views_->addWidget(thumbnails_);
    preview_ = new PreviewPanel(navigator_, image_loader_, *scheduler_, views_);
    preview_->SetShortcuts(shortcuts_);
    preview_->SetThumbnailService(thumbnail_service_.get());  // the debug overlay shows its cache
    preview_->SetDebugOverlayVisible(settings_.GetShowDebugOverlay());
    preview_->SetPreloadPages(settings_.GetPreloadPages());
    preview_->SetCacheMaxBytes(qint64(settings_.GetPageMemoryLimitMb()) << 20);
    ArchiveDataCache::Instance().SetMaxBytes(qint64(settings_.GetArchiveMemoryLimitMb()) << 20);
    archives_.SetOptions(ArchiveOptions{settings_.GetDetectFilenameEncoding(),
                                        settings_.GetFallbackFilenameEncoding()});
    views_->addWidget(preview_);
    ApplyPreviewSettings();
    // The reading mode (docs/milestones/M14-reading-mode.md): the pages in a
    // column, sharing the preview mode's page cache.
    reading_ = new ReadingPanel(navigator_, image_loader_, *scheduler_, preview_->GetSharedCache(),
                                views_);
    reading_->SetShortcuts(shortcuts_);
    reading_->SetDebugOverlayVisible(settings_.GetShowDebugOverlay());
    views_->addWidget(reading_);
    // The system low on memory (docs/milestones/M19-linux-cross-platform.md,
    // 系統記憶體不足時; 待處理清單 M18.5-R1): the three caches keep only what
    // they must, the page cache the reading mode's too.
    memory_watch_ = new MemoryWatch(MemoryWatch::ProgramQuery(), MemoryWatch::kIntervalMs, this);
    connect(memory_watch_, &MemoryWatch::LowChanged, this, [this](bool low) {
        preview_->SetCacheLowMemory(low);
        reading_->UpdateAnimationRoom();  // the cache is shared
        thumbnail_service_->SetLowMemory(low);
        ArchiveDataCache::Instance().SetLowMemory(low);
    });
    // Memory running out decoding: the caches let go, then once more.
    image_loader_.SetOutOfMemoryRelief(memory_watch_->Relief());
    frozen_view_ = new FrozenView(views_);
    ApplyReadingSettings();
    // What is chosen in the preview mode is the setting from then on: the
    // display mode (圖 8), the interpolation (docs/milestones/
    // M11-interpolation.md, 切換演算法), and the reading direction until
    // books keep their own (M13).
    connect(preview_, &PreviewPanel::DisplayModeChanged, this, [this] {
        settings_.SetPreviewDisplayMode(preview_->GetDisplayMode());
        ScheduleSave();
    });
    connect(preview_, &PreviewPanel::CustomScaleChanged, this, [this] {
        settings_.SetPreviewCustomScale(preview_->GetCustomScale());
        ScheduleSave();
    });
    connect(preview_, &PreviewPanel::InterpolationChanged, this, [this] {
        settings_.SetPreviewInterpolation(preview_->GetInterpolation());
        ScheduleSave();
        reading_->SetInterpolation(preview_->GetInterpolation());  // shared (M14)
    });
    connect(preview_, &PreviewPanel::ReadingDirectionChanged, this, [this] {
        settings_.SetReadingDirection(preview_->GetReadingDirection());
        ScheduleSave();
    });
    connect(preview_, &PreviewPanel::AutoRotationChanged, this, [this] {
        settings_.SetAutoRotation(preview_->GetAutoRotation());
        ScheduleSave();
    });
    // Shrinking only, the one setting of both modes (docs/milestones/
    // M27-display-and-switching.md, 設計重點 9.3).
    connect(preview_, &PreviewPanel::ShrinkOnlyChanged, this, [this] {
        settings_.SetShrinkOnly(preview_->IsShrinkOnly());
        ScheduleSave();
        reading_->SetShrinkOnly(preview_->IsShrinkOnly());
    });
    // The double page too (D), as the reading direction: for every book
    // (docs/milestones/M13-double-page.md).
    connect(preview_, &PreviewPanel::DoublePageChanged, this, [this] {
        if (settings_.GetDoublePage() != preview_->IsDoublePage()) {
            settings_.SetDoublePage(preview_->IsDoublePage());
            ScheduleSave();
        }
        UpdatePreviewStatus();
    });
    connect(preview_, &PreviewPanel::SpreadsChanged, this, &MainWindow::UpdatePreviewStatus);
    // Paired otherwise (D, the sizes read): the image information of the
    // page shown (M13-04).
    connect(preview_, &PreviewPanel::SpreadsChanged, this, &MainWindow::UpdateImageInfo);
    // The cover and the wide pages alone chosen there (M13-02), as in the
    // settings dialog.
    connect(preview_, &PreviewPanel::PairingOptionsChosen, this, [this] {
        settings_.SetDoublePageFirstPageSingle(preview_->GetPairingOptions().first_page_single);
        settings_.SetDoublePageWidePageSingle(preview_->GetPairingOptions().wide_page_single);
        ScheduleSave();
    });
    // And how animations play (docs/milestones/M12-animation.md, 設定).
    connect(preview_, &PreviewPanel::AnimationSettingsChanged, this, [this] {
        settings_.SetPreviewAnimationAutoplay(preview_->GetAnimationAutoplay());
        settings_.SetPreviewAnimationLoop(preview_->GetAnimationLoop());
        settings_.SetPreviewAnimationSpeed(preview_->GetAnimationSpeed());
        // The reading mode's play as the preview mode's (M16.5).
        reading_->SetAnimationAutoplay(preview_->GetAnimationAutoplay());
        reading_->SetAnimationLoop(preview_->GetAnimationLoop());
        reading_->SetAnimationSpeed(preview_->GetAnimationSpeed());
        ScheduleSave();
    });
    // The views, over the modes of pages' page slider (CreatePreviewBars()),
    // in a room of their own: its left margin the left bar's, the slider
    // under the left bar as wide as the window (docs/milestones/
    // M28.5-left-bar.md, 設計重點 1.1).
    auto* central = new QWidget(this);
    auto* central_layout = new QVBoxLayout(central);
    central_layout->setContentsMargins(0, 0, 0, 0);
    central_layout->setSpacing(0);
    views_room_ = new QVBoxLayout;
    views_room_->setContentsMargins(0, 0, 0, 0);
    views_room_->addWidget(views_);
    central_layout->addLayout(views_room_, 1);
    setCentralWidget(central);
    // The wheel and clicks on the last column of pixels at the screen's edge,
    // maximized or full screen on a screen scaled more than 100% (M30-06).
    new EdgePixelForwarder(this);
    toasts_ = new ToastStack(views_, this);
    for (const QString& notice : data_notices) {
        ShowToast(notice, true);
    }
    // Told once, until written again (docs/milestones/M31-bug-fixes.md); the
    // reason is logged by the store.
    connect(&history_, &ReadingHistory::SaveFailed, this, [this] {
        ShowToast(tr("The reading history cannot be saved to %1. The reason is in the log: "
                     "Help, Open Log Folder.")
                      .arg(QDir::toNativeSeparators(history_.GetFilePath())),
                  true);
    });
    connect(&bookmarks_, &BookmarkStore::SaveFailed, this, [this] {
        ShowToast(tr("The bookmarks cannot be saved to %1. The reason is in the log: Help, Open "
                     "Log Folder.")
                      .arg(QDir::toNativeSeparators(bookmarks_.GetFilePath())),
                  true);
    });
    loading_ = new LoadingIndicator(views_);
    // In narrow content the toasts keep its corner: neither covers the other
    // (code review).
    toasts_->SetLeftRoom(LoadingIndicator::kSize + LoadingIndicator::kMargin);
    // What the user waits for (docs/milestones/
    // M16.5-loading-and-reading-animation.md, 載入提示): a folder listed or
    // found, the pages of the mode shown.
    connect(&navigator_, &ContentNavigator::BusyChanged, this, [this] {
        loading_->SetWaiting(LoadingIndicator::Wait::Navigation, navigator_.IsBusy());
    });
    connect(preview_, &PreviewPanel::LoadingChanged, this, &MainWindow::UpdatePageWait);
    connect(reading_, &ReadingPanel::LoadingChanged, this, &MainWindow::UpdatePageWait);
    error_list_ = new ErrorListDialog(errors_, this);
    error_list_->setObjectName(QStringLiteral("errorListDialog"));

    shell_ = std::make_unique<SystemShell>();
    file_clipboard_ = std::make_unique<SystemClipboard>();
    file_actions_ui_ = std::make_unique<DialogFileActionsUi>(this);
    file_actions_ = std::make_unique<FileActions>(*thumbnails_, navigator_, settings_, *shell_,
                                                  *file_clipboard_, *file_actions_ui_,
                                                  image_loader_, *scheduler_, shortcuts_, this);
    // A file operation going on ("Copying…") gives way to the next of its
    // messages, what came of it, as the status bar's message was replaced.
    connect(file_actions_.get(), &FileActions::ProgressMessage, this,
            [this](const QString& message) {
                toasts_->Remove(file_progress_);
                file_progress_ = message;
                ShowToast(message);
            });
    connect(file_actions_.get(), &FileActions::StatusMessage, this, [this](const QString& message) {
        toasts_->Remove(file_progress_);
        file_progress_.clear();
        ShowToast(message);
    });
    connect(file_actions_.get(), &FileActions::SettingsChanged, this, &MainWindow::ScheduleSave);
    connect(file_actions_.get(), &FileActions::BusyChanged, this, [this](bool busy) {
        loading_->SetWaiting(LoadingIndicator::Wait::FileOperation, busy);
        // One at a time: items dragged onto a folder wait (M18.3).
        thumbnails_->SetMoveEnabled(!busy);
    });
    // An image put back by undoing its deletion, in the preview or the reading
    // mode: shown (in the reading mode, at its place in the column, M14).
    // What a file operation renamed or deleted: the location and the folder
    // tree follow (docs/milestones/M28.5-left-bar.md, 設計重點 9.2, 9.3).
    connect(file_actions_.get(), &FileActions::PathMoved, this, &MainWindow::OnPathMoved);
    // Moved elsewhere: what was read and bookmarked by where they went
    // (docs/milestones/M31-bug-fixes.md).
    connect(file_actions_.get(), &FileActions::ItemsMoved, this,
            [this](const QList<TransferredItem>& items) {
                for (const TransferredItem& item : items) {
                    history_.RenamePaths(item.source, item.target);
                    bookmarks_.RenamePaths(item.source, item.target);
                }
            });
    connect(file_actions_.get(), &FileActions::FoldersChanged, this,
            [this](const QStringList& folders) {
                for (const QString& folder : folders) {
                    folder_model_->RefreshItem(VfsPath{folder, QString()});
                }
                // What a search of the subfolders found follows (docs/
                // milestones/M29-search-covers-sort.md, 設計重點 2.7); so does
                // whether the folders hold images (M29-01).
                subfolder_search_.Relist(folders);
                folder_images_check_.Recheck(folders);
                // And the folders beside the location (RD-04, M31.5).
                reading_->FoldersChanged(folders);
                preview_->FoldersChanged(folders);
                // The covers of the folders a level or two above them, which
                // can be in them (Vfs::FindCover()): made again (M31.5, IMP
                // 的觀察 2). Their own dates, their keys, did not change.
                QList<VfsNode> above;
                QSet<QString> seen;
                for (const QString& folder : folders) {
                    std::optional<VfsPath> path = VfsPath{folder, QString()}.GetParent();
                    for (int level = 0; level < 2 && path; ++level) {
                        if (!seen.contains(path->host)) {
                            seen.insert(path->host);
                            VfsNode node;
                            node.path = *path;
                            node.kind = NodeKind::Folder;
                            above.append(node);
                        }
                        path = path->GetParent();
                    }
                }
                thumbnails_->RefreshThumbnails(above);
            });
    connect(file_actions_.get(), &FileActions::ImageRestored, this, [this](const VfsPath& path) {
        if (IsReadingMode()) {
            reading_->ShowPage(path);
        } else {
            preview_->ShowPage(path);
        }
    });
    // The archives read for covers are held off while a file operation
    // renames, moves or deletes items, and the covers not made meanwhile are
    // asked for once it is done (docs/milestones/M24-core-fixes.md,
    // M25-fixes-and-release.md).
    file_actions_->SetArchives(&archives_);
    connect(file_actions_.get(), &FileActions::HoldEnded, thumbnails_,
            &ThumbnailPanel::RequestThumbnailsAgain);

    CreateActions();
    CreateMenus();
    CreateToolBar();
    ConnectWelcome();
    bookmark_prompts_ = std::make_unique<BookmarkPrompts>();
    // The bookmarks bar on a row of its own below the toolbar
    // (docs/milestones/M18-bookmarks.md, 圖 2).
    addToolBarBreak(Qt::TopToolBarArea);
    bookmarks_toolbar_ = addToolBar(tr("Bookmarks"));
    bookmarks_toolbar_->setObjectName(QStringLiteral("bookmarksToolBar"));
    bookmarks_toolbar_->setMovable(false);
    // Shown or not by its own setting (show_bookmarks_bar_), not by the
    // menu of the tool bars.
    bookmarks_toolbar_->toggleViewAction()->setVisible(false);
    bookmark_bar_ = new BookmarkBar(bookmarks_, *bookmark_prompts_, bookmarks_toolbar_);
    bookmark_bar_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    // At the end of its context menus, as in Chrome.
    bookmark_bar_->SetMenuActions({bookmark_manager_action_, show_bookmarks_bar_});
    bookmarks_toolbar_->addWidget(bookmark_bar_);
    connect(bookmark_bar_, &BookmarkBar::OpenRequested, this, &MainWindow::OpenBookmark);
    // Dragging the thumbnails' items (docs/milestones/M18.3-thumbnail-drag.md):
    // the bar's drag goes on from there, onto the bar and its menus (bookmarks
    // added) or onto a folder of the thumbnails (moved into it).
    bookmark_bar_->AddDropTarget(thumbnails_);
    connect(thumbnails_, &ThumbnailPanel::DragRequested, this, &MainWindow::StartItemDrag);
    connect(thumbnails_, &ThumbnailPanel::MoveRequested, file_actions_.get(),
            &FileActions::MoveInto);
    connect(thumbnails_, &ThumbnailPanel::MoveRefused, this, &MainWindow::OnMoveRefused);
    bookmarks_toolbar_->setVisible(show_bookmarks_bar_->isChecked());
    UpdateBookmarkStar();  // nothing opened yet
    CreateStatusBar();
    CreatePreviewBars();
    CreateLeftBar();
    connect(error_list_, &ErrorListDialog::CountChanged, this, &MainWindow::OnErrorCountChanged);
    connect(error_list_, &ErrorListDialog::ItemActivated, this, &MainWindow::ShowErrorItem);
    connect(error_list_, &ErrorListDialog::ShownChanged, this, &MainWindow::UpdateErrorCheck);
    // The input method Weasel sets its own handler for the unhandled
    // exceptions when a window gets the focus (M10-02): the crash handler is
    // put back right after, not up to a second later.
    connect(qGuiApp, &QGuiApplication::focusWindowChanged, this,
            [this] { QTimer::singleShot(0, this, &MainWindow::KeepCrashHandler); });
    connect(thumbnail_service_.get(), &ThumbnailService::CheckProgress, error_list_,
            &ErrorListDialog::SetProgress);

    // The archive a listing is in is the one being read from the start of
    // the listing, which decompresses a solid one (docs/milestones/
    // M24-core-fixes.md); OnLocationChanged() comes after it started.
    connect(&navigator_, &ContentNavigator::ListingStarts, this,
            [this](const VfsPath& location) { archives_.SetReading(location.host); });
    connect(&navigator_, &ContentNavigator::LocationChanged, this, &MainWindow::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ResultsBrowsingChanged, this,
            &MainWindow::UpdateResultsBrowsing);
    connect(&navigator_, &ContentNavigator::LocationRenamed, this, &MainWindow::OnLocationRenamed);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &MainWindow::OnItemsReady);
    connect(thumbnails_, &ThumbnailPanel::SelectionChanged, this, &MainWindow::OnSelectionChanged);
    connect(thumbnails_, &ThumbnailPanel::ThumbnailSizeChanged, this,
            &MainWindow::OnThumbnailSizeChanged);
    // The items counted are those the search shows (M16.6). Its field is
    // only compared with in eventFilter(), which sees the views deleted.
    connect(thumbnails_, &ThumbnailPanel::FilterChanged, this, &MainWindow::UpdateItemCounts);
    // The results shown, or the search closed: the error list with them
    // (docs/milestones/M31-bug-fixes.md).
    // Only the rows: the check is of the location's items, which stay (code
    // review: started again with each batch of results, every 0.2 s).
    connect(thumbnails_, &ThumbnailPanel::FilterChanged, this, &MainWindow::UpdateErrorListRows);
    connect(thumbnails_, &ThumbnailPanel::ResultsShown, this, &MainWindow::UpdateErrorListRows);
    connect(thumbnails_, &ThumbnailPanel::SearchOptionsChanged, this, [this] {
        settings_.SetSearchOptions(thumbnails_->GetSearchOptions());
        ScheduleSave();
        toasts_->Remove(ThumbnailPanel::LimitNotice());  // another search (M29-09)
    });
    connect(thumbnails_, &ThumbnailPanel::SearchConditionsShownChanged, this, [this] {
        settings_.SetShowSearchConditions(thumbnails_->IsShowingSearchConditions());
        ScheduleSave();
    });
    search_field_ = thumbnails_->GetSearchField();
    save_timer_.setSingleShot(true);
    save_timer_.setInterval(kSaveDelayMs);
    connect(&save_timer_, &QTimer::timeout, this, &MainWindow::SaveSettings);
    cursor_timer_.setSingleShot(true);
    cursor_timer_.setInterval(kCursorHideMs);
    connect(&cursor_timer_, &QTimer::timeout, this, &MainWindow::HideCursorIfIdle);
    connect(thumbnails_, &ThumbnailPanel::ItemActivated, this, &MainWindow::OnItemActivated);
    connect(thumbnails_, &ThumbnailPanel::ThumbnailFailed, this,
            [this](const LoadError& error) { errors_.Report(error); });
    connect(thumbnails_, &ThumbnailPanel::FirstScreenShown, this, [this] {
        // A folder opened is shown in its mode once listed (M14-07).
        if (!IsViewerMode() && !opening_folder_) {
            emit LoadingFinished();
        }
    });
    connect(thumbnails_, &ThumbnailPanel::ContextMenuRequested, this,
            &MainWindow::OnContextMenuRequested);
    // Esc: out of full screen first, then back to the thumbnails.
    connect(preview_, &PreviewPanel::LeaveRequested, this, [this] {
        if (isFullScreen()) {
            ToggleFullScreen();
        } else {
            LeaveViewerBack();
        }
    });
    connect(preview_, &PreviewPanel::MouseActionRequested, this,
            [this](MouseInput input) { DoMouseAction(KeyContext::PreviewMode, input); });
    connect(preview_, &PreviewPanel::ControlBarsToggleRequested, this,
            &MainWindow::ToggleControlBars);
    // The mouse over the page, for the auto-hidden bars (eventFilter()).
    preview_->viewport()->setMouseTracking(true);
    for (ControlBar* bar : AllControlBars()) {
        bar->show_timer.setSingleShot(true);
        bar->show_timer.setInterval(kBarShowDelayMs);
        connect(&bar->show_timer, &QTimer::timeout, this, [this, bar] {
            // Not while a scroll bar is dragged or under the mouse
            // (M30-06): its content would move under it.
            if (!OverlayScrollBar::IsAnyInUse(this)) {
                SetFloating(*bar, true);
            }
        });
        bar->hide_timer.setSingleShot(true);
        bar->hide_timer.setInterval(kBarHideDelayMs);
        connect(&bar->hide_timer, &QTimer::timeout, this, [this, bar] { OnHideTimeout(*bar); });
    }
    // The ends of the folders beside, gone to from the thumbnails (M9.5);
    // the modes of pages say so themselves.
    connect(&navigator_, &ContentNavigator::FolderNotFound, this, [this](int step) {
        if (!IsViewerMode()) {
            ShowToast(SiblingNotFoundText(step, navigator_.GetFolderNotFound()));
        }
    });
    // No pages (a folder gone to has no images, M9.5; or they went): its
    // items in the thumbnails, and why. One that cannot be listed says why
    // there.
    connect(preview_, &PreviewPanel::NoPages, this, [this] {
        LeaveViewer();
        if (!navigator_.GetError()) {
            ShowToast(tr("There are no images in this folder"));
        }
    });
    // The page's notices (the folder gone to, the ends) are toasts too
    // (docs/milestones/M9.5-keyboard.md, 圖 4).
    connect(preview_, &PreviewPanel::NoticeShown, this,
            [this](const QString& text) { ShowToast(text); });
    connect(preview_, &PreviewPanel::PageChanged, this, &MainWindow::UpdateLocationField);
    // The star is of the first page of the spread (GetBookmarkTarget()): it
    // follows the pairing too, the page staying (D, the sizes read).
    connect(preview_, &PreviewPanel::SpreadsChanged, this, &MainWindow::UpdateBookmarkStar);
    connect(preview_, &PreviewPanel::DoublePageChanged, this, &MainWindow::UpdateBookmarkStar);
    // Its tooltip names the key of bookmarking, as set; the toolbar buttons'
    // tooltips theirs (M26), all of them again, as few as they are.
    connect(&shortcuts_, &KeyboardShortcutManager::ShortcutChanged, this,
            [this](KeyContext context, KeyAction action) {
                if (context == KeyContext::Global && action == KeyAction::AddBookmark) {
                    UpdateBookmarkStar();
                }
                UpdateToolBarTips();
            });
    connect(preview_, &PreviewPanel::AnimationChanged, this, &MainWindow::UpdateAnimationStatus);
    connect(reading_, &ReadingPanel::AnimationChanged, this, &MainWindow::UpdateAnimationStatus);
    // Its autoplay, loop or speed chosen in the reading mode: the one setting
    // of both modes (M16.5).
    connect(reading_, &ReadingPanel::AnimationSettingsChanged, this, [this] {
        settings_.SetPreviewAnimationAutoplay(reading_->GetAnimationAutoplay());
        settings_.SetPreviewAnimationLoop(reading_->GetAnimationLoop());
        settings_.SetPreviewAnimationSpeed(reading_->GetAnimationSpeed());
        preview_->SetAnimationAutoplay(reading_->GetAnimationAutoplay());
        preview_->SetAnimationLoop(reading_->GetAnimationLoop());
        preview_->SetAnimationSpeed(reading_->GetAnimationSpeed());
        ScheduleSave();
    });
    // An animation waiting for its frames (M12, 緩衝): the window's indicator.
    connect(preview_, &PreviewPanel::AnimationWaitingChanged, this,
            &MainWindow::UpdateAnimationWait);
    connect(reading_, &ReadingPanel::AnimationWaitingChanged, this,
            &MainWindow::UpdateAnimationWait);
    connect(preview_, &PreviewPanel::PageShown, this, &MainWindow::FinishOpeningViewer);
    connect(preview_, &PreviewPanel::PageShown, this, &MainWindow::ThawViewIfShown);
    // Shown, or its place known once the folder is listed (an image opened).
    connect(preview_, &PreviewPanel::PageShown, this, &MainWindow::RecordPage);
    connect(preview_, &PreviewPanel::PageChanged, this, &MainWindow::RecordPage);
    first_page_timer_.setSingleShot(true);
    first_page_timer_.setInterval(kFirstPageRecordMs);
    connect(&first_page_timer_, &QTimer::timeout, this, [this] {
        first_page_held_ = false;
        RecordPage();
    });
    connect(preview_, &PreviewPanel::PageChanged, this, &MainWindow::UpdateImageInfo);
    connect(preview_, &PreviewPanel::PageFailed, this, &MainWindow::ReportPageError);
    // A page shown that its thumbnail could not be made of (docs/milestones/
    // M29-search-covers-sort.md, M29-13): made again in the thumbnails.
    connect(preview_, &PreviewPanel::PageRead, thumbnail_service_.get(),
            &ThumbnailService::ForgetFailure);
    connect(preview_, &PreviewPanel::ContextMenuRequested, this, [this](const QPoint& global_pos) {
        const std::unique_ptr<QMenu> menu(CreatePreviewContextMenu(global_pos));
        menu->exec(global_pos);
    });
    // The reading mode's, as the preview mode's (docs/milestones/
    // M14-reading-mode.md).
    connect(reading_, &ReadingPanel::LeaveRequested, this, [this] {
        if (isFullScreen()) {
            ToggleFullScreen();
        } else {
            LeaveViewerBack();
        }
    });
    connect(reading_, &ReadingPanel::MouseActionRequested, this,
            [this](MouseInput input) { DoMouseAction(KeyContext::ReadingMode, input); });
    connect(reading_, &ReadingPanel::ControlBarsToggleRequested, this,
            &MainWindow::ToggleControlBars);
    connect(reading_, &ReadingPanel::GoToPageRequested, this, &MainWindow::StartGoingToPage);
    // I: the interpolation shared with the preview mode, chosen there (its
    // name shows, and it is saved and applied here).
    connect(reading_, &ReadingPanel::InterpolationCycleRequested, preview_,
            &PreviewPanel::CycleInterpolation);
    connect(reading_, &ReadingPanel::NoPages, this, [this] {
        LeaveViewer();
        if (!navigator_.GetError()) {
            ShowToast(tr("There are no images in this folder"));
        }
    });
    connect(reading_, &ReadingPanel::NoticeShown, this,
            [this](const QString& text) { ShowToast(text); });
    connect(reading_, &ReadingPanel::PageFailed, this, &MainWindow::ReportPageError);
    connect(reading_, &ReadingPanel::PageRead, thumbnail_service_.get(),
            &ThumbnailService::ForgetFailure);
    connect(reading_, &ReadingPanel::PagesShown, this, &MainWindow::FinishOpeningViewer);
    connect(reading_, &ReadingPanel::PagesShown, this, &MainWindow::ThawViewIfShown);
    // The end of the book reached, or left, without the page at the middle of
    // the view changing: read to the end, or not any more (M30-15).
    connect(reading_, &ReadingPanel::ViewChanged, this, [this] {
        const bool at_the_end = IsReadingMode() && reading_->IsAtTheEnd();
        if (at_the_end != reading_at_the_end_) {
            reading_at_the_end_ = at_the_end;
            RecordPage();
        }
    });
    connect(reading_, &ReadingPanel::CurrentPageChanged, this, [this] {
        UpdatePreviewStatus();
        RecordPage();
        info_page_.reset();  // the page at the middle again (M13-04's rule)
        UpdateImageInfo();
        UpdateLocationField();
    });
    connect(reading_, &ReadingPanel::ContextMenuRequested, this, [this](const QPoint& global_pos) {
        const std::unique_ptr<QMenu> menu(CreateReadingContextMenu(global_pos));
        menu->exec(global_pos);
    });
    // The page width chosen there is the setting from then on (待確認問題 13).
    connect(reading_, &ReadingPanel::WidthPercentChanged, this, [this] {
        settings_.SetReadingWidthPercent(reading_->GetWidthPercent());
        settings_.SetReadingOriginalSize(reading_->IsOriginalSize());  // M14-01
        ScheduleSave();
        UpdatePreviewStatus();
    });
    reading_->viewport()->setMouseTracking(true);  // for the auto-hidden bars
    UpdateNavigationActions();
    UpdateModeWidgets();
    qApp->installEventFilter(this);  // the side buttons of the mouse

    if (!restoreGeometry(settings_.GetWindowGeometry())) {
        resize(kDefaultSize);
    }
    // Closed in full screen, however it was entered: started as the window
    // was before it (maximized or not, at its size), which Qt saved too.
    setWindowState(windowState() & ~Qt::WindowFullScreen);
}

MainWindow::~MainWindow()
{
    // No event of the application comes to it while it is taken apart (M23).
    qApp->removeEventFilter(this);
    if (cursor_hidden_) {
        QGuiApplication::restoreOverrideCursor();  // not left blank for the application
    }
    // Its keys end first, while the window is whole: hidden, it would cancel
    // them and tell this window, which is gone by then.
    page_slider_->CancelKeyboard();
    // The views follow the navigator and send signals to this window: delete
    // them while both are still whole. So the slider's thumbnails, which use
    // the thumbnail service when hidden (as a shown window is, when deleted).
    // Their waits end as they go, the views half gone: not asked about then.
    disconnect(preview_, &PreviewPanel::LoadingChanged, this, nullptr);
    disconnect(reading_, &ReadingPanel::LoadingChanged, this, nullptr);
    disconnect(preview_, &PreviewPanel::AnimationWaitingChanged, this, nullptr);
    disconnect(reading_, &ReadingPanel::AnimationWaitingChanged, this, nullptr);
    delete views_;
    delete slider_thumbnails_;
    delete image_info_;  // its loading uses the scheduler, a member that goes first
    delete error_list_;  // it follows the error center, a member
    // The bookmark manager before the bar: its icons are the bar's.
    delete bookmark_manager_;
    // The folder tree and its items, which list with the file system, a
    // member: they wait for their listings while it is still whole.
    delete folder_panel_;
    delete folder_model_;
    // The bookmarks bar follows the bookmarks, a member: as it is deleted, it
    // may be told its style changed and list them again (M18).
    delete bookmarks_toolbar_;
}

void MainWindow::UpdatePageWait()
{
    // The pages of the mode shown: the other's are dropped when it is left.
    const bool loading =
        (IsPreviewMode() && preview_->IsLoading()) || (IsReadingMode() && reading_->IsLoading());
    loading_->SetWaiting(LoadingIndicator::Wait::Page, loading);
}

void MainWindow::UpdateAnimationWait()
{
    const bool waiting = (IsPreviewMode() && preview_->IsAnimationWaiting()) ||
                         (IsReadingMode() && reading_->IsAnimationWaiting());
    loading_->SetWaiting(LoadingIndicator::Wait::Animation, waiting);
}

bool MainWindow::IsLoading() const
{
    if (IsPreviewMode()) {
        return navigator_.IsListing() || preview_->IsLoading();
    }
    if (IsReadingMode()) {
        return navigator_.IsListing() || reading_->IsLoading();
    }
    return navigator_.IsListing() || thumbnails_->IsFirstScreenPending();
}

bool MainWindow::IsPreviewMode() const
{
    return views_->currentWidget() == preview_;
}

bool MainWindow::IsReadingMode() const
{
    return views_->currentWidget() == reading_;
}

bool MainWindow::IsViewerMode() const
{
    return IsPreviewMode() || IsReadingMode();
}

void MainWindow::ShowSettingsResetNotice(const QString& backup_file)
{
    ShowToast(tr("The settings file could not be read, so the defaults are used. "
                 "The old file was renamed to %1.")
                  .arg(QFileInfo(backup_file).fileName()),
              true);
}

void MainWindow::KeepCrashHandler()
{
    const QString module = CrashHandler::Reinstall();
    if (!module.isEmpty() && !crash_handler_replaced_by_.contains(module)) {
        crash_handler_replaced_by_.insert(module);
        qCInfo(lcApp).noquote() << "Another module had replaced the crash handler, which is back:"
                                << module;
    }
}

void MainWindow::ShowCrashNotice(const QString& dump_name)
{
    ShowToast(tr("Tsuzuku crashed the last time it ran. The log and a crash dump (%1) are in "
                 "the log folder: Help, Open Log Folder.")
                  .arg(dump_name),
              true);
}

void MainWindow::OpenPaths(const QStringList& paths)
{
    if (paths.isEmpty()) {
        return;
    }
    if (paths.size() > 1) {
        qCInfo(lcUi).noquote()
            << QStringLiteral("Opening only the first of %1 paths; not opened:").arg(paths.size())
            << paths.mid(1).join(QStringLiteral(", "));
    }
    if (const std::optional<VfsPath> location = vfs_.Parse(paths.first())) {
        OpenLocation(*location);
    }
}

void MainWindow::OpenLocation(const VfsPath& location)
{
    const QFileInfo info(location.host);
    // Inside an archive, an image by its name; anything else there is taken
    // for a folder, and a file found then is selected in its folder
    // (ContentNavigator).
    NodeKind kind = NodeKind::Folder;
    if (!location.inner.isEmpty()) {
        kind = KindFromFileName(location.GetName()) == NodeKind::Image ? NodeKind::Image
                                                                       : NodeKind::Folder;
    } else if (info.isFile()) {
        kind = KindFromFileName(info.fileName());
    }
    if (kind != NodeKind::Image) {
        LeaveViewer();  // the thumbnails show it
    }
    if (kind == NodeKind::Image || kind == NodeKind::Other) {
        // A file: its folder, with the file selected. An image is shown in
        // the preview mode (or the reading mode, as set) at once, while its
        // folder is listed.
        navigator_.Navigate(*location.GetParent(), location);
        if (kind == NodeKind::Image) {
            EnterImage(location);
        }
        return;
    }
    // A folder or an archive, entered as folders are (M9: the thumbnails
    // show what is in it, its first image in the mode set once listed,
    // M14-07); or a path that does not exist: listing it shows the error.
    navigator_.Navigate(location);
    opening_folder_ = true;  // after Navigate(): OnLocationChanged() resets it
}

void MainWindow::OpenLastLocation()
{
    const StartupOpen open = settings_.GetStartupOpen();
    const VfsPath last = settings_.GetLastLocation();
    if (open == StartupOpen::Welcome || last.host.isEmpty()) {
        thumbnails_->ShowWelcome();
        return;
    }
    // Cleaned like a path from the user: settings.json may have been edited.
    std::optional<VfsPath> location = vfs_.Parse(last.host);
    if (!location) {
        qCInfo(lcUi).noquote() << "The last location cannot be opened:"
                               << QDir::toNativeSeparators(last.host);
        thumbnails_->ShowWelcome();
        ShowToast(tr("The last location cannot be opened"));
        return;
    }
    location->inner = last.inner;
    navigator_.Navigate(*location);
    // After Navigate(): OnLocationChanged() resets them.
    opening_last_location_ = true;
    if (open == StartupOpen::LastLocation) {
        const LastView view = settings_.GetLastView();
        if (view.mode != ViewMode::Thumbnail) {
            // Its page once listed, as a book of the reading history's.
            ReadingHistory::Entry entry;
            entry.location = *location;
            entry.page_name = view.page_name;
            entry.page_index = view.page_index;
            entry.mode = view.mode == ViewMode::Reading ? ReadingHistory::Mode::Reading
                                                        : ReadingHistory::Mode::Preview;
            history_jump_ = entry;
        } else if (!view.selected.isEmpty()) {
            last_selected_ = view.selected;
        }
    }
}

LastView MainWindow::GetShownView() const
{
    LastView view;
    if (IsPreviewMode()) {
        view.mode = ViewMode::Preview;
        view.page_name = preview_->GetPagePath().GetName();
        view.page_index = std::max(preview_->GetPageIndex(), 0);
    } else if (IsReadingMode()) {
        view.mode = ViewMode::Reading;
        if (const int current = reading_->GetCurrentPage(); current >= 0) {
            view.page_name = reading_->GetPages().at(current).name;
            view.page_index = current;
        }
    } else if (const VfsNode* current = thumbnails_->GetCurrentNode()) {
        view.selected = current->name;
    }
    return view;
}

void MainWindow::BringToFront()
{
    // Back as it was before it was minimized, maximized or not.
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowActive);
    show();
    raise();
    activateWindow();
}

void MainWindow::changeEvent(QEvent* event)
{
    if (event->type() == QEvent::FontChange && toolbar_ != nullptr) {
        UpdateIconSizes();
    }
    if (event->type() == QEvent::FontChange && animation_frame_ != nullptr) {
        animation_widest_.clear();  // measured again in the new font
        UpdateAnimationStatus();
    }
    if (event->type() == QEvent::WindowStateChange && full_screen_ != nullptr) {
        full_screen_->setChecked(isFullScreen());
    }
    if (event->type() == QEvent::WindowStateChange && immersive_ && !isFullScreen()) {
        // Out of full screen by the system: out of immersive mode too.
        immersive_ = false;
        immersive_mode_->setChecked(false);
    }
    // In or out of full screen, another window in front: the pointer shown,
    // and hidden again only in full screen (M16).
    if (event->type() == QEvent::WindowStateChange || event->type() == QEvent::ActivationChange) {
        WakeCursor();
    }
    if (event->type() == QEvent::WindowStateChange && page_slider_bar_ != nullptr) {
        // In and out of full screen as the layout has them (docs/milestones/
        // M28-layout.md, 設計重點 3.2): those floating hidden, the place kept
        // under them another one.
        UnfloatControlBars();
        UpdateControlBars();
    }
    if (event->type() == QEvent::ActivationChange && !isActiveWindow() && page_slider_ != nullptr) {
        // Another window came forward (a dialog, Alt+Tab): the page slider
        // dragged would never see the mouse let go.
        page_slider_->CancelDrag();
    }
    QMainWindow::changeEvent(event);
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    settings_.SetWindowGeometry(saveGeometry());
    if (!navigator_.GetLocation().host.isEmpty()) {
        settings_.SetLastLocation(navigator_.GetLocation());
        settings_.SetLastView(GetShownView());  // M30
    }
    SaveSettings();
    history_.SaveNow();
    // Written again if the last write failed: it may be writable by now
    // (docs/milestones/M31-bug-fixes.md). The history's waits (SaveNow()).
    if (bookmarks_.IsSaveFailing()) {
        QString error;
        if (!bookmarks_.Save(&error)) {
            qCWarning(lcLibrary).noquote() << "Cannot write the bookmarks:" << error;
        }
    }
    QMainWindow::closeEvent(event);
}

void MainWindow::resizeEvent(QResizeEvent* event)
{
    QMainWindow::resizeEvent(event);
    // The slider's thumbnails were laid out for the window before (F11 while
    // the slider is dragged or the keys operate it): cancelled, as with Esc
    // (M9.5; the drag too, M14-04: M9.5-R1).
    if (page_slider_ != nullptr) {
        page_slider_->Cancel();
    }
    // The page's place kept under floating bars is another one now.
    UnfloatControlBars();
}

void MainWindow::keyPressEvent(QKeyEvent* event)
{
    // Esc that nothing in the window took (the thumbnails; the preview and
    // reading modes when leaving has another key, M26): out of full screen.
    // Leaving the mode goes out of it first (LeaveRequested).
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier && isFullScreen()) {
        ToggleFullScreen();
        event->accept();
        return;
    }
    QMainWindow::keyPressEvent(event);
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event)
{
    if (!LocalPaths(event->mimeData()).isEmpty()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent* event)
{
    const QStringList paths = LocalPaths(event->mimeData());
    if (paths.isEmpty()) {
        return;
    }
    event->acceptProposedAction();
    OpenPaths(paths);
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    // The page's cursor a key hid (M30-21): a press or the wheel anywhere in
    // this window shows it again, seen as the window gets them, before the
    // presses this filter takes there (going to a page canceled, the left
    // bar's panel closed) reach no widget (code review).
    if ((event->type() == QEvent::MouseButtonPress ||
         event->type() == QEvent::MouseButtonDblClick || event->type() == QEvent::Wheel) &&
        watched == windowHandle() && preview_ != nullptr) {
        preview_->ShowCursorAfterKeys();
    }
    // The icon bar as high as the views' room (docs/milestones/
    // M28.5-left-bar.md, 設計重點 1.1): it is out of the content's layout.
    // The views' own resize: the content's comes to this filter before its
    // layout has resized them.
    if (event->type() == QEvent::Resize && watched == views_) {
        UpdateLeftBar();
    }
    // The location field takes Delete, as it takes Ctrl+X, C, V and Z:
    // pressing them there edits the text and never works on the files. So
    // do the shortcuts of all the file operations, whatever keys they have
    // (M6-05, M6.5). So does the page slider while a page number is typed
    // with its keys (跳頁, M9.5): there they do nothing, and Delete never
    // deletes the page shown.
    // The search bar's field the same (docs/milestones/
    // M16.6-thumbnail-search.md, 搜尋列中的按鍵); every field: the tree's find
    // bar, a name edited in the tree or the thumbnails (code review, M29.5:
    // on Linux a field does not take Ctrl+Y, Redo there, as its own).
    const bool typing = qobject_cast<QLineEdit*>(watched) != nullptr ||
                        (watched == page_slider_ && page_slider_->IsKeyboardActive());
    if (typing && event->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool delete_key = key->key() == Qt::Key_Delete && key->modifiers() == Qt::NoModifier;
        // Enter opens the path typed in the location field, Esc puts the
        // location back, whatever keys the shortcuts have (M14-10); with
        // Ctrl, Shift or Alt as well: the field takes them all (code review).
        // The status bar's field of the scale too (MW-08, M31.5).
        const bool ending_key = (watched == location_ || watched == zoom_input_) &&
                                (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter ||
                                 key->key() == Qt::Key_Escape);
        // The keypad's Enter as the keys have it (M26-01).
        const QKeySequence pressed =
            KeyboardShortcutManager::Normalized(QKeySequence(key->keyCombination()));
        bool file_operation = false;
        for (const KeyAction action : file_actions_->GetActionKinds()) {
            file_operation = file_operation ||
                             shortcuts_.GetShortcuts(KeyContext::Global, action).contains(pressed);
        }
        if (delete_key || ending_key || file_operation) {
            event->accept();
            return true;
        }
    }
    // The folder tree's keys (docs/milestones/M28.5-left-bar.md, 設計重點
    // 7.5): with the focus in it, those without Ctrl or Alt move in it,
    // expand, open (Enter) and find a name as it is typed, whatever keys
    // the modes' actions have; Delete there never deletes the thumbnails.
    // Tab, Esc, the function keys, Backspace and Space stay theirs.
    if (watched == folder_tree_ && event->type() == QEvent::ShortcutOverride) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const Qt::KeyboardModifiers held =
            key->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier);
        const int code = key->key();
        const bool navigation =
            code == Qt::Key_Up || code == Qt::Key_Down || code == Qt::Key_Left ||
            code == Qt::Key_Right || code == Qt::Key_Home || code == Qt::Key_End ||
            code == Qt::Key_PageUp || code == Qt::Key_PageDown || code == Qt::Key_Return ||
            code == Qt::Key_Enter || code == Qt::Key_Delete || code == Qt::Key_F2;
        const bool typed =
            !key->text().isEmpty() && key->text().at(0).isPrint() && code != Qt::Key_Space;
        if (held == Qt::NoModifier && (navigation || typed)) {
            event->accept();
            return true;
        }
    }
    // A name edited in the folder tree (設計重點 9.2): its editor takes the
    // keys without Ctrl or Alt (Enter ends it, Esc cancels it), whatever
    // keys the modes' actions have.
    if (event->type() == QEvent::ShortcutOverride && qobject_cast<QLineEdit*>(watched) != nullptr &&
        folder_tree_ != nullptr && folder_tree_->isAncestorOf(static_cast<QWidget*>(watched))) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if ((key->modifiers() & ~(Qt::KeypadModifier | Qt::ShiftModifier)) == Qt::NoModifier) {
            event->accept();
            return true;
        }
    }
    // The zoom in the status bar, clicked: typed in (M14); the field ends with
    // Esc, or when the focus goes elsewhere.
    if (watched == zoom_ && event->type() == QEvent::MouseButtonPress &&
        static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton) {
        StartZoomInput();
        return true;
    }
    if (watched == zoom_input_ && zoom_input_active_) {
        if (event->type() == QEvent::KeyPress &&
            static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            EndZoomInput(false);
            return true;
        }
        if (event->type() == QEvent::FocusOut) {
            EndZoomInput(false);
        }
    }
    // The second click of a double-click on a thumbnail of the page slider,
    // gone with the first (docs/milestones/M29.5-tree-jump-redo.md, code
    // review): nothing on the page under it, its release neither.
    if ((event->type() == QEvent::MouseButtonPress ||
         event->type() == QEvent::MouseButtonDblClick) &&
        watched == windowHandle() && !thumbnail_clicked_.hasExpired() &&
        thumbnail_clicked_area_.contains(static_cast<QMouseEvent*>(event)->position().toPoint())) {
        swallow_release_ = true;
        return true;
    }
    // While the keys operate the page slider, a press of the mouse elsewhere
    // in this window cancels, as Esc (docs/milestones/M9.5-keyboard.md):
    // seen as the window gets it, before a widget takes the focus. On the
    // page, its thumbnails and the page number that is all it does: the page
    // does not turn, the keys do not start again.
    if (event->type() == QEvent::MouseButtonPress && watched == windowHandle() &&
        page_slider_ != nullptr && page_slider_->IsKeyboardActive()) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        const QWidget* target = childAt(mouse->position().toPoint());
        // What is left of a swipe moving the handle (its inertia) moves it no
        // more (docs/milestones/M29.5-tree-jump-redo.md, M29.5-01).
        page_slider_->StopSwipe();
        // The thumbnails with the left button: a thumbnail, or its number,
        // clicked goes to its page (設計重點 1); dragged, they move the
        // handle; their places left empty, clicked, cancel as elsewhere
        // (M29.5-01). They say which as the button is let go.
        if (target == slider_thumbnails_ && mouse->button() == Qt::LeftButton &&
            slider_thumbnails_->IsClickable()) {
            return false;
        }
        if (target != page_slider_) {
            page_slider_->CancelKeyboard();
            const auto within = [target](const QWidget* widget) {
                return target != nullptr && (target == widget || widget->isAncestorOf(target));
            };
            if (within(preview_) || within(reading_) || within(slider_thumbnails_) ||
                within(page_number_)) {
                return true;
            }
        }
    }
    // The left bar's panel open, not pinned (docs/milestones/
    // M28.5-left-bar.md, 設計重點 3.3, 3.7): a press of the mouse elsewhere in
    // this window closes it, seen as the window gets it. On the content that
    // is all it does, its release too: no thumbnail selected, no page
    // turned. Elsewhere (the toolbar, the status bar) the press goes on; on
    // the icon bar, its button closes the panel itself. Not on the menu
    // bar: its menu may be the one to close it, 檢視 → 資料夾樹, which would
    // open it again (code review).
    if (event->type() == QEvent::MouseButtonPress && watched == windowHandle() &&
        IsPanelClosingByItself()) {
        const QWidget* target = childAt(static_cast<QMouseEvent*>(event)->position().toPoint());
        const auto within = [target](const QWidget* widget) {
            return target != nullptr && (target == widget || widget->isAncestorOf(target));
        };
        if (!within(folder_panel_) && !within(icon_bar_) && !within(menuBar())) {
            SetOpenPanel(LeftPanel::None);
            if (within(views_) || within(page_slider_bar_)) {
                swallow_release_ = true;
                return true;
            }
        }
    }
    if (swallow_release_ && watched == windowHandle() &&
        event->type() == QEvent::MouseButtonRelease) {
        swallow_release_ = false;
        return true;
    }
    // Esc in this window while the page slider is dragged cancels the drag
    // (docs/milestones/M7-preview-mode.md, 頁面滑桿的縮圖預覽) rather than
    // leaving the preview mode; no shortcut takes it either.
    if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
        page_slider_ != nullptr && page_slider_->isSliderDown()) {
        const auto* widget = qobject_cast<QWidget*>(watched);
        const auto* key = static_cast<QKeyEvent*>(event);
        if (widget != nullptr && widget->window() == this && key->key() == Qt::Key_Escape &&
            key->modifiers() == Qt::NoModifier) {
            // The keys operating it too (docs/milestones/
            // M29.5-tree-jump-redo.md, M29.5-01): cancelled with the drag, as
            // Esc without it (code review).
            if (event->type() == QEvent::KeyPress) {
                if (page_slider_->IsKeyboardActive()) {
                    page_slider_->CancelKeyboard();
                } else {
                    page_slider_->CancelDrag();
                }
            }
            event->accept();
            return true;
        }
    }
    // The location field (M14-10): a click into it selects the whole path,
    // to type over it; Esc, or the focus elsewhere in the window, shows the
    // location again. Not the focus to another window or to a menu (the
    // field's own, to paste): the typing goes on after, as QLineEdit keeps
    // its selection then.
    if (watched == location_) {
        if (event->type() == QEvent::FocusIn) {
            location_clicked_into_ =
                static_cast<QFocusEvent*>(event)->reason() == Qt::MouseFocusReason;
        } else if (event->type() == QEvent::MouseButtonPress && location_clicked_into_) {
            location_pressed_at_ = static_cast<QMouseEvent*>(event)->position().toPoint();
        } else if (event->type() == QEvent::MouseButtonRelease && location_clicked_into_) {
            // Let go: the press placed the cursor, a drag selected what it
            // went over (code review: selected before, while the button was
            // down, the first move made the selection start at the
            // beginning).
            location_clicked_into_ = false;
            const QPoint moved =
                static_cast<QMouseEvent*>(event)->position().toPoint() - location_pressed_at_;
            if (moved.manhattanLength() < QApplication::startDragDistance()) {
                location_->selectAll();
            }
        } else if (event->type() == QEvent::KeyPress &&
                   static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
            RestoreLocationField();
            FocusView();
            return true;
        } else if (event->type() == QEvent::FocusOut) {
            location_clicked_into_ = false;
            const Qt::FocusReason reason = static_cast<QFocusEvent*>(event)->reason();
            if (reason != Qt::ActiveWindowFocusReason && reason != Qt::PopupFocusReason &&
                reason != Qt::MenuBarFocusReason) {
                RestoreLocationField();
            }
        }
    }
    // Esc closes that panel first (設計重點 3.3), before leaving the mode or
    // full screen: no shortcut takes it. Not in a menu, which closes itself.
    const auto tree_editor = [this](QObject* object) {
        auto* widget = qobject_cast<QLineEdit*>(object);
        return widget != nullptr && folder_tree_ != nullptr && folder_tree_->isAncestorOf(widget);
    };
    // Nor in the tree's find bar, which closes itself with Esc (M29.5).
    const auto find_field = [this](QObject* object) {
        return tree_find_bar_ != nullptr && object == tree_find_bar_->GetField();
    };
    const bool editing_in_tree = tree_editor(QApplication::focusWidget()) || tree_editor(watched) ||
                                 find_field(QApplication::focusWidget()) || find_field(watched);
    if ((event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress) &&
        IsPanelClosingByItself() && QApplication::activePopupWidget() == nullptr &&
        !editing_in_tree) {
        const auto* widget = qobject_cast<QWidget*>(watched);
        const auto* key = static_cast<QKeyEvent*>(event);
        if (widget != nullptr && widget->window() == this && key->key() == Qt::Key_Escape &&
            key->modifiers() == Qt::NoModifier) {
            if (event->type() == QEvent::KeyPress) {
                SetOpenPanel(LeftPanel::None);
            }
            event->accept();
            return true;
        }
    }
    // The pointer used over this window: shown, and hidden again after a
    // while in full screen (M16); hidden, used over another window of the
    // program as well (a dialog in front, a menu: M16 code review). A move to
    // where it was is none (one sent as widgets change under it). The window
    // it is over: the one its last event went to.
    if (event->type() == QEvent::MouseMove || event->type() == QEvent::MouseButtonPress ||
        event->type() == QEvent::Wheel || event->type() == QEvent::Enter) {
        if (auto* widget = qobject_cast<QWidget*>(watched)) {
            pointer_window_ = widget->window();
            bool used = event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Wheel;
            if (event->type() == QEvent::MouseMove) {
                const QPoint at = static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
                used = at != cursor_position_;
                cursor_position_ = at;
            }
            if (used && (cursor_hidden_ || widget->window() == this)) {
                WakeCursor();
            }
            // The page's cursor a key hid (M30-21): this filter takes the side
            // buttons and the wheel of a page being gone to from the page,
            // which never sees them (code review).
            if (used && widget->window() == this && preview_ != nullptr) {
                preview_->ShowCursorAfterKeys();
            }
        }
    }
    // While the keys operate the page slider, the wheel anywhere in this
    // window moves its handle as over it; the page under it does not move
    // meanwhile (docs/milestones/M29.5-tree-jump-redo.md, M29.5-01). Over the
    // slider, its own wheelEvent() does it.
    if (event->type() == QEvent::Wheel && page_slider_ != nullptr &&
        page_slider_->IsKeyboardActive()) {
        if (auto* widget = qobject_cast<QWidget*>(watched);
            widget != nullptr && widget != page_slider_ && widget->window() == this) {
            page_slider_->TakeWheel(*static_cast<QWheelEvent*>(event));
            event->accept();
            return true;
        }
    }
    // The auto-hidden control bars of the preview mode: where the mouse is
    // over the window (the page has mouse tracking); Alt for the menus as in
    // Windows (docs/milestones/M7-preview-mode.md, 控制列的隱藏; OnAltKeys()).
    if (event->type() == QEvent::ShortcutOverride || event->type() == QEvent::KeyPress ||
        event->type() == QEvent::KeyRelease) {
        const auto* widget = qobject_cast<QWidget*>(watched);
        if (widget != nullptr && widget->window() == this && !entering_menus_) {
            OnAltKeys(event->type(), *static_cast<QKeyEvent*>(event));
        }
    } else if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::Wheel ||
               (event->type() == QEvent::WindowDeactivate && watched == this)) {
        alt_alone_ = false;  // Alt with the mouse, or the window left (Alt+Tab)
    }
    if (event->type() == QEvent::MouseMove) {
        const auto* widget = qobject_cast<QWidget*>(watched);
        if (widget != nullptr && widget->window() == this) {
            OnMouseOverWindow(
                mapFromGlobal(static_cast<QMouseEvent*>(event)->globalPosition().toPoint()));
        } else if (widget != nullptr && IsPopupOfThisWindow(widget)) {
            // Over a menu of this window, which has the mouse while it is
            // open: where that is over the window, none out of it
            // (docs/milestones/M28.5-left-bar.md, 設計重點 2.7; M28.5-08).
            const QPoint at =
                mapFromGlobal(static_cast<QMouseEvent*>(event)->globalPosition().toPoint());
            OnMouseOverWindow(rect().contains(at) ? std::optional<QPoint>(at) : std::nullopt);
        }
    }
    // A press outside a menu of this window closes it, and on Windows Qt
    // gives it again to what is under it (M23). Not on the page when that
    // button does something there (R2-U150, M31.5): of any menu of the window
    // (the menu bar's, the toolbar's, the page's own), from a submenu too.
    // Set while the press is delivered (QApplication::notify() clears it
    // before), on each menu open: the last one closed decides (Qt 6.12.1,
    // QApplicationPrivate::closePopup()), the first opened, which a submenu's
    // parent need not be (the page's menu has the View menu's).
    if (event->type() == QEvent::MouseButtonPress && watched->isWidgetType()) {
        auto* popup = static_cast<QWidget*>(watched);
        const auto* mouse = static_cast<QMouseEvent*>(event);
        if (popup->windowType() == Qt::Popup && IsPopupOfThisWindow(popup) &&
            !popup->rect().contains(mouse->position().toPoint())) {
            const bool not_again = ActsOnThePage(
                mouse->button(), QApplication::widgetAt(mouse->globalPosition().toPoint()));
            for (QWidget* open : QApplication::topLevelWidgets()) {
                if (open->windowType() == Qt::Popup && open->isVisible()) {
                    open->setAttribute(Qt::WA_NoMouseReplay, not_again);
                }
            }
        }
    }
    // The page slider moved, the top bar floating in or out (the window's
    // layout), the window resized: its thumbnails against it (R3-U59, M31.5).
    if ((event->type() == QEvent::Move || event->type() == QEvent::Resize) &&
        watched == page_slider_bar_ && slider_thumbnails_ != nullptr &&
        slider_thumbnails_->isVisible()) {
        PlaceSliderThumbnails();
    }
    // Left: not as a menu of this window opens, the mouse not moved since:
    // the menu takes the mouse, which Windows tells this window as its
    // leaving, though the mouse is still over it (the moves over the menu
    // tell where it is). After a move, the mouse's own leaving: out over the
    // menu bar, say, which Wayland tells so only, the menu having no moves
    // out of the windows (M28.5-08).
    if (event->type() == QEvent::Show) {
        auto* widget = qobject_cast<QWidget*>(watched);
        if (widget != nullptr && widget->isWindow() && IsPopupOfThisWindow(widget)) {
            menu_before_moves_ = widget;
        }
    } else if (event->type() == QEvent::MouseMove) {
        menu_before_moves_ = nullptr;
    } else if (event->type() == QEvent::Leave && watched == this &&
               (menu_before_moves_ == nullptr || !menu_before_moves_->isVisible())) {
        OnMouseOverWindow(std::nullopt);
    }
    // The side buttons of the mouse move back and forward, as in a browser,
    // anywhere in the window: filtered for the whole application, because
    // widgets such as the location field and scroll bars take the press. In
    // the modes of pages, the actions set for them (M26). Each press: the
    // second of two quick ones comes as a double click.
    if (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonDblClick) {
        const auto* mouse = static_cast<QMouseEvent*>(event);
        const auto* widget = qobject_cast<QWidget*>(watched);
        const bool side_button = mouse->button() == Qt::XButton1 || mouse->button() == Qt::XButton2;
        if (side_button && widget != nullptr && widget->window() == this) {
            if (IsViewerMode()) {
                DoMouseAction(IsReadingMode() ? KeyContext::ReadingMode : KeyContext::PreviewMode,
                              mouse->button() == Qt::XButton1 ? MouseInput::BackButton
                                                              : MouseInput::ForwardButton);
            } else if (mouse->button() == Qt::XButton1) {
                navigator_.GoBack();
            } else {
                navigator_.GoForward();
            }
            // The press gave the location field the keys (a click does): they
            // go back to the view, not to type there (M14-10).
            if (watched == location_) {
                FocusView();
            }
            return true;
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::CreateActions()
{
    // Actions with keyboard shortcuts come from the shortcut manager, so that
    // the shortcuts the user set in settings.json apply.
    const auto make = [this](KeyAction action, const QString& text) {
        QAction* qaction = shortcuts_.CreateAction(KeyContext::Global, action, this);
        qaction->setText(text);
        addAction(qaction);  // works even while the menu bar is hidden
        global_actions_[action] = qaction;
        return qaction;
    };
    open_file_ = make(KeyAction::OpenFile, tr("Open &File…"));
    connect(open_file_, &QAction::triggered, this, &MainWindow::OnOpenFile);
    open_folder_ = make(KeyAction::OpenFolder, tr("Open F&older…"));
    connect(open_folder_, &QAction::triggered, this, &MainWindow::OnOpenFolder);
    quit_ = make(KeyAction::Quit, tr("E&xit"));
    connect(quit_, &QAction::triggered, this, &QWidget::close);
    settings_action_ = make(KeyAction::Settings, tr("&Settings…"));
    settings_action_->setMenuRole(QAction::PreferencesRole);  // the application menu on macOS
    connect(settings_action_, &QAction::triggered, this, &MainWindow::OnSettings);

    // In the modes of pages, back and up return to the thumbnails: the
    // image was entered from its folder.
    go_back_ = make(KeyAction::GoBack, tr("&Back"));
    go_back_->setIcon(ThemedIcon(QStringLiteral("back")));
    connect(go_back_, &QAction::triggered, this, [this] {
        if (IsViewerMode()) {
            LeaveViewerBack();
        } else {
            navigator_.GoBack();
        }
    });
    go_forward_ = make(KeyAction::GoForward, tr("&Forward"));
    go_forward_->setIcon(ThemedIcon(QStringLiteral("forward")));
    connect(go_forward_, &QAction::triggered, &navigator_, &ContentNavigator::GoForward);
    go_up_ = make(KeyAction::GoUp, tr("&Up"));
    go_up_->setIcon(ThemedIcon(QStringLiteral("up")));
    connect(go_up_, &QAction::triggered, this, [this] {
        // From the results of a search (docs/milestones/M29-search-covers-sort.md,
        // M29-07): an image opened from them, back to them as Esc; a folder
        // opened from them or browsed, in the thumbnails, back to them as the
        // tag. A folder's pages go to its thumbnails first, as anywhere.
        if (IsViewerMode()) {
            LeaveViewerBack();
        } else if (!navigator_.IsBrowsingResults() || !BackToResults()) {
            navigator_.GoUp();
        }
    });
    add_bookmark_ = make(KeyAction::AddBookmark, tr("&Bookmark This Location…"));
    // No key at first: Chrome's Ctrl+Shift+O opens a folder here.
    bookmark_manager_action_ = make(KeyAction::BookmarkManager, tr("Bookmark &Manager…"));
    connect(bookmark_manager_action_, &QAction::triggered, this, &MainWindow::ShowBookmarkManager);
    // The bookmarks bar (docs/milestones/M18-bookmarks.md, 圖 2), as in a
    // browser; with the top bars when they are hidden.
    // K: B is bookmarking it in the Bookmarks menu, which has it too.
    // The icon bar's button and 檢視 → 資料夾樹 (docs/milestones/
    // M28.5-left-bar.md, 設計重點 10): a key only when one is set.
    folder_tree_action_ = make(KeyAction::ToggleFolderTree, tr("F&older Tree"));
    folder_tree_action_->setIcon(ThemedIcon(QStringLiteral("folder-tree")));
    folder_tree_action_->setCheckable(true);
    // Named as the folder tree is, a check (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3, R2-U113).
    show_bookmarks_bar_ = make(KeyAction::ToggleBookmarksBar, tr("Boo&kmarks Bar"));
    show_bookmarks_bar_->setCheckable(true);
    show_bookmarks_bar_->setChecked(settings_.GetShowBookmarksBar());
    connect(show_bookmarks_bar_, &QAction::toggled, this, [this](bool show) {
        settings_.SetShowBookmarksBar(show);
        ScheduleSave();
        UpdateControlBars();
    });
    connect(add_bookmark_, &QAction::triggered, this, &MainWindow::BookmarkCurrentLocation);
    // docs/milestones/M28-layout.md, 設計重點 8: to type a path. In no menu,
    // as in a browser.
    connect(make(KeyAction::FocusLocation, tr("Go to the Address Bar")), &QAction::triggered, this,
            &MainWindow::FocusLocationField);
    refresh_ = make(KeyAction::Refresh, tr("Re&fresh"));
    refresh_->setIcon(ThemedIcon(QStringLiteral("refresh")));
    connect(refresh_, &QAction::triggered, this, [this] {
        // Everything again: the items, their thumbnails and their errors,
        // and the page shown; the folders looked into for a search (docs/
        // milestones/M29-search-covers-sort.md, M29-01).
        thumbnails_->RefreshThumbnails();
        folder_images_check_.RecheckAll();
        errors_.Clear();
        reported_pages_.clear();
        // The folder tree's drives read again (one connected since: docs/
        // milestones/M31-bug-fixes.md), its other folders listed (設計重點
        // 5.5).
        RefreshTreeRoots();
        folder_model_->RefreshListed(navigator_.GetLocation());
        if (IsPreviewMode()) {
            navigator_.Refresh(preview_->GetPagePath());
            preview_->Reload();  // the pages kept too
        } else if (IsReadingMode()) {
            navigator_.Refresh(reading_->GetCurrentPath());
            reading_->Reload();  // the pages kept too
        } else {
            preview_->ClearCache();
            // The results of a search of the subfolders: walked again
            // (docs/milestones/M29-search-covers-sort.md, 設計重點 2.7).
            if (thumbnails_->IsSearchingSubfolders()) {
                thumbnails_->RefreshSubfolderSearch();
            }
            navigator_.Refresh(GetCurrentPath());
        }
    });
    // Checked for the mode shown: once more when the preview mode could not
    // be entered (no images).
    modes_ = new QActionGroup(this);
    preview_mode_ = make(KeyAction::TogglePreviewMode, tr("&Preview Mode"));
    preview_mode_->setCheckable(true);
    // No pages to show before a location (docs/milestones/
    // M32.5-interface-structure.md, 規劃時找到的 1): off until one is opened,
    // the reading mode's too (OnLocationChanged()).
    preview_mode_->setEnabled(false);
    modes_->addAction(preview_mode_);
    connect(preview_mode_, &QAction::triggered, this, [this] {
        SwitchToPreview();
        UpdateModeWidgets();
    });
    // docs/milestones/M14-reading-mode.md, 進入與離開.
    reading_mode_ = make(KeyAction::ToggleReadingMode, tr("&Reading Mode"));
    reading_mode_->setCheckable(true);
    reading_mode_->setEnabled(false);
    modes_->addAction(reading_mode_);
    connect(reading_mode_, &QAction::triggered, this, [this] {
        SwitchToReading();
        UpdateModeWidgets();
    });
    thumbnail_mode_ = make(KeyAction::ToggleThumbnailMode, tr("&Thumbnail Mode"));
    thumbnail_mode_->setCheckable(true);
    modes_->addAction(thumbnail_mode_);
    // As Esc: to the results of a search, for an image opened from them (its
    // key 1 and the toolbar's button too, docs/milestones/
    // M32.5-interface-structure.md, 規劃時找到的 2).
    connect(thumbnail_mode_, &QAction::triggered, this, &MainWindow::LeaveViewerBack);
    full_screen_ = make(KeyAction::ToggleFullscreen, tr("F&ull Screen"));
    full_screen_->setCheckable(true);  // checked while it is (changeEvent())
    connect(full_screen_, &QAction::triggered, this, &MainWindow::ToggleFullScreen);
    // M: I is zooming in's in the modes of pages.
    immersive_mode_ = make(KeyAction::ToggleImmersiveMode, tr("Immersive &Mode"));
    immersive_mode_->setCheckable(true);
    connect(immersive_mode_, &QAction::triggered, this, &MainWindow::SetImmersive);
    // Kept for the next start; shown only in the preview mode, over the page
    // (docs/milestones/M8-cache-and-timing.md, 效能計時與除錯覆蓋層).
    // Named for what it shows (R2-U24, M32): the debug overlay before.
    debug_overlay_ =
        make(KeyAction::ToggleDebugOverlay, tr("Performance &Information (Debugging)"));
    debug_overlay_->setCheckable(true);
    debug_overlay_->setChecked(settings_.GetShowDebugOverlay());
    connect(debug_overlay_, &QAction::toggled, this, [this](bool show) {
        preview_->SetDebugOverlayVisible(show);
        reading_->SetDebugOverlayVisible(show);  // M14
        settings_.SetShowDebugOverlay(show);
        ScheduleSave();
    });
    image_info_action_ = make(KeyAction::ShowImageInfo, tr("Image &Information…"));
    connect(image_info_action_, &QAction::triggered, this, &MainWindow::ToggleImageInfo);
    error_list_action_ = make(KeyAction::ShowErrorList, tr("&Error List"));
    connect(error_list_action_, &QAction::triggered, this, &MainWindow::ToggleErrorList);
    // Its key closes it from the list too (R2-U160, M31.5).
    error_list_->addAction(error_list_action_);
    // In the History menu (docs/milestones/M30-startup-history.md, 設計重點
    // 3.2); Ctrl+H, as the browsers'.
    // Named as the bookmark manager is (docs/milestones/
    // M32.5-interface-structure.md, M32.5-05): what it does, not "all".
    all_history_action_ = make(KeyAction::AllReadingHistory, tr("Reading History &Manager…"));
    connect(all_history_action_, &QAction::triggered, this, &MainWindow::ShowAllHistory);
    // At the top of the Help menu, F1 as in Windows programs; the page of the
    // welcome screen's link (docs/milestones/M30-startup-history.md, M30-09).
    user_guide_action_ = make(KeyAction::UserGuide, tr("&User Guide…"));
    connect(user_guide_action_, &QAction::triggered, this, &MainWindow::OpenUserGuide);
    back_to_thumbnails_ = new QAction(tr("Back to &Thumbnails"), this);  // ShowKeyOfLeaving()
    back_to_thumbnails_->setObjectName(QStringLiteral("actionBackToThumbnails"));
    // As the key it says, Esc: to the results of a search, for an image
    // opened from them (docs/milestones/M32.5-interface-structure.md, 規劃時
    // 找到的 2).
    connect(back_to_thumbnails_, &QAction::triggered, this, &MainWindow::LeaveViewerBack);

    sort_keys_ = new QActionGroup(this);
    const auto make_sort = [this](const char* name, const QString& text) {
        auto* action = new QAction(text, sort_keys_);
        action->setObjectName(QLatin1String(name));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, &MainWindow::OnSortChanged);
        return action;
    };
    sort_by_name_ = make_sort("actionSortByName", tr("&Name"));
    sort_by_modified_ = make_sort("actionSortByModified", tr("Date &Modified"));
    sort_by_size_ = make_sort("actionSortBySize", tr("&Size"));
    sort_descending_ = new QAction(tr("&Reverse Order"), this);
    sort_descending_->setObjectName(QStringLiteral("actionSortDescending"));
    sort_descending_->setCheckable(true);
    connect(sort_descending_, &QAction::triggered, this, &MainWindow::OnSortChanged);
    // docs/milestones/M29-search-covers-sort.md, 設計重點 5; named so since
    // M29-11.
    sort_natural_ = new QAction(tr("Na&tural Sort"), this);
    sort_natural_->setObjectName(QStringLiteral("actionSortNumbersByValue"));
    sort_natural_->setCheckable(true);
    connect(sort_natural_, &QAction::triggered, this, &MainWindow::OnSortChanged);
    // docs/milestones/M29-search-covers-sort.md, 設計重點 2.5 (圖 4).
    group_by_folder_ = new QAction(tr("&Path"), this);  // M29-05
    group_by_folder_->setObjectName(QStringLiteral("actionGroupByFolder"));
    group_by_folder_->setCheckable(true);
    connect(group_by_folder_, &QAction::triggered, this, &MainWindow::OnGroupingChanged);
    group_descending_ = new QAction(tr("&Reverse Order"), this);
    group_descending_->setObjectName(QStringLiteral("actionGroupDescending"));
    group_descending_->setCheckable(true);
    connect(group_descending_, &QAction::triggered, this, &MainWindow::OnGroupingChanged);
    const SearchGrouping grouping = settings_.GetSearchGrouping();
    group_by_folder_->setChecked(grouping.by_folder);
    group_descending_->setChecked(grouping.descending);
    thumbnails_->SetSearchGrouping(grouping);
    connect(thumbnails_, &ThumbnailPanel::FilterChanged, this, &MainWindow::UpdateGroupActions);
    UpdateGroupActions();

    const SortOptions sort = navigator_.GetSortOptions();
    switch (sort.key) {
        case SortKey::Name:
            sort_by_name_->setChecked(true);
            break;
        case SortKey::Modified:
            sort_by_modified_->setChecked(true);
            break;
        case SortKey::Size:
            sort_by_size_->setChecked(true);
            break;
    }
    sort_descending_->setChecked(sort.descending);
    sort_natural_->setChecked(sort.natural);
    thumbnail_service_->SetNumbersByValue(sort.natural);

    // The steps of the thumbnail size; none is checked for a size between
    // them (settings.json).
    thumbnail_sizes_ = new QActionGroup(this);
    for (const int size : kThumbnailSizeSteps) {
        auto* action = new QAction(tr("%1 pixels").arg(size), thumbnail_sizes_);
        action->setObjectName(QStringLiteral("actionThumbnailSize%1").arg(size));
        action->setData(size);
        action->setCheckable(true);
        action->setChecked(size == thumbnails_->GetThumbnailSize());
        connect(action, &QAction::triggered, this,
                [this, size] { thumbnails_->SetThumbnailSize(size); });
    }
    show_filenames_ = new QAction(tr("Show &Names"), this);
    show_filenames_->setObjectName(QStringLiteral("actionShowFilenames"));
    show_filenames_->setCheckable(true);
    show_filenames_->setChecked(settings_.GetShowFilenames());
    connect(show_filenames_, &QAction::toggled, this, [this](bool show) {
        thumbnails_->SetShowFilenames(show);
        settings_.SetShowFilenames(show);
        ScheduleSave();
    });
}

void MainWindow::CreateMenus()
{
    QMenu* file_menu = menuBar()->addMenu(tr("&File"));
    file_menu->setObjectName(QStringLiteral("menuFile"));
    file_menu->addAction(open_file_);
    file_menu->addAction(open_folder_);
    file_menu->addSeparator();
    file_menu->addAction(file_actions_->GetAction(KeyAction::OpenExternally));
    // Each program and the system's (docs/milestones/M30-startup-history.md,
    // 設計重點 4.2, 待確認問題 7).
    file_menu->addMenu(file_actions_->GetOpenWithMenu());
    file_menu->addAction(file_actions_->GetAction(KeyAction::ShowInExplorer));
    file_menu->addSeparator();
    file_menu->addAction(file_actions_->GetAction(KeyAction::NewFolder));  // M10-03
    file_menu->addAction(file_actions_->GetAction(KeyAction::MoveToTrash));
    file_menu->addAction(file_actions_->GetAction(KeyAction::Rename));
    // docs/milestones/M10-progress-diagnostics.md, 圖 4; a group of its own
    // since M32.5 (docs/milestones/M32.5-interface-structure.md, 工作項目 3):
    // it changes nothing.
    file_menu->addSeparator();
    file_menu->addAction(image_info_action_);
    // The preview mode works on the image shown: there is nothing to open
    // with another program or rename (docs/milestones/M7-preview-mode.md, 圖 7).
    thumbnail_only_ << file_actions_->GetAction(KeyAction::OpenExternally)
                    << file_actions_->GetOpenWithMenu()->menuAction()
                    << file_actions_->GetAction(KeyAction::NewFolder)
                    << file_actions_->GetAction(KeyAction::Rename);
    file_menu->addSeparator();
    file_menu->addAction(settings_action_);
    file_menu->addSeparator();
    file_menu->addAction(quit_);

    QMenu* edit_menu = menuBar()->addMenu(tr("&Edit"));
    edit_menu->setObjectName(QStringLiteral("menuEdit"));
    edit_menu->addAction(file_actions_->GetAction(KeyAction::Undo));
    edit_menu->addAction(file_actions_->GetAction(KeyAction::Redo));  // M29.5, 圖 3
    edit_menu->addSeparator();
    edit_menu->addAction(file_actions_->GetAction(KeyAction::Cut));
    edit_menu->addAction(file_actions_->GetAction(KeyAction::Copy));
    edit_menu->addAction(file_actions_->GetAction(KeyAction::Paste));
    // With them since M32.5 (docs/milestones/M32.5-interface-structure.md,
    // 工作項目 3); choosing all a group of its own.
    edit_menu->addAction(file_actions_->GetAction(KeyAction::CopyImage));
    edit_menu->addSeparator();
    edit_menu->addAction(thumbnails_->GetAction(KeyAction::SelectAll));
    // docs/milestones/M16.6-thumbnail-search.md, 圖 1.
    edit_menu->addSeparator();
    edit_menu->addAction(thumbnails_->GetAction(KeyAction::Search));
    thumbnail_only_ << file_actions_->GetAction(KeyAction::Cut)
                    << file_actions_->GetAction(KeyAction::Copy)
                    << file_actions_->GetAction(KeyAction::Paste)
                    << thumbnails_->GetAction(KeyAction::SelectAll)
                    << thumbnails_->GetAction(KeyAction::Search);

    QMenu* view_menu = menuBar()->addMenu(tr("&View"));
    view_menu->setObjectName(QStringLiteral("menuView"));
    view_menu->addAction(thumbnail_mode_);
    view_menu->addAction(preview_mode_);
    view_menu->addAction(reading_mode_);
    // In groups since M32.5 (docs/milestones/M32.5-interface-structure.md,
    // 工作項目 3, R2-U110): how the page shows; its playing and quality; the
    // bars and the window; the order; the window's lists. Each mode shows
    // its own of them (UpdateModeWidgets()); QMenu leaves out the separators
    // in a row.
    view_menu->addSeparator();
    // The preview mode's.
    display_mode_menu_ = view_menu->addMenu(tr("&Display Mode"));
    display_mode_menu_->setObjectName(QStringLiteral("menuDisplayMode"));
    // docs/milestones/M13-double-page.md, 圖 5: the double page and its shift.
    // docs/milestones/M27-display-and-switching.md, 圖 4: shrinking only after
    // the modes; the reading direction (in a menu of its own before M27) and
    // auto-rotate under titles (MenuSection), their choices seen at once.
    display_mode_menu_->addActions(preview_->GetDisplayModeActions());
    display_mode_menu_->addAction(preview_->GetShrinkOnlyAction());
    display_mode_menu_->addSeparator();
    display_mode_menu_->addAction(preview_->GetAction(KeyAction::ToggleDoublePage));
    display_mode_menu_->addAction(preview_->GetAction(KeyAction::ToggleFirstPageSingle));
    display_mode_menu_->addAction(preview_->GetAction(KeyAction::ToggleWidePageSingle));
    display_mode_menu_->addAction(preview_->GetAction(KeyAction::ShiftPagePairing));
    display_mode_menu_->addAction(preview_->GetAction(KeyAction::ShiftPagePairingAfter));
    display_mode_menu_->addAction(new MenuSection(tr("Reading Direction"), display_mode_menu_));
    display_mode_menu_->addActions(preview_->GetReadingDirectionActions());
    display_mode_menu_->addAction(new MenuSection(tr("Auto-Rotate"), display_mode_menu_));
    display_mode_menu_->addActions(preview_->GetAutoRotationActions());
    display_mode_menu_->addSeparator();
    display_mode_menu_->addAction(preview_->GetAction(KeyAction::SwitchDisplayMode));
    // The scale typed in (docs/milestones/M14-reading-mode.md, 圖 5, 6).
    display_mode_menu_->addAction(preview_->GetAction(KeyAction::InputZoom));
    // The reading mode's (docs/milestones/M14-reading-mode.md, 圖 4).
    page_width_menu_ = view_menu->addMenu(tr("Page &Width"));
    page_width_menu_->setObjectName(QStringLiteral("menuPageWidth"));
    page_width_menu_->addActions(reading_->GetWidthActions());
    // The preview mode's, one setting (M27, 圖 5).
    page_width_menu_->addAction(preview_->GetShrinkOnlyAction());
    page_width_menu_->addSeparator();
    page_width_menu_->addAction(reading_->GetAction(KeyAction::ZoomIn));
    page_width_menu_->addAction(reading_->GetAction(KeyAction::ZoomOut));
    page_width_menu_->addAction(reading_->GetAction(KeyAction::InputZoom));
    reading_only_ << page_width_menu_->menuAction();
    // Zooming and turning, the turning in a submenu as the page's menu has it
    // (M27, 圖 6; in the View menu since M32.5), mirrored after turned (M27,
    // 設計重點 6.3).
    view_menu->addAction(preview_->GetAction(KeyAction::ZoomIn));
    view_menu->addAction(preview_->GetAction(KeyAction::ZoomOut));
    rotate_flip_menu_ = view_menu->addMenu(tr("Rotate and F&lip"));  // a letter of its own
    rotate_flip_menu_->setObjectName(QStringLiteral("menuRotateAndFlip"));
    rotate_flip_menu_->addActions({preview_->GetAction(KeyAction::RotateClockwise),
                                   preview_->GetAction(KeyAction::RotateCounterclockwise),
                                   preview_->GetAction(KeyAction::FlipHorizontally),
                                   preview_->GetAction(KeyAction::FlipVertically)});
    preview_only_ << preview_->GetAction(KeyAction::ZoomIn)
                  << preview_->GetAction(KeyAction::ZoomOut) << rotate_flip_menu_->menuAction();
    // The thumbnail mode's.
    QMenu* size_menu = view_menu->addMenu(tr("Thumbnail Si&ze"));
    size_menu->setObjectName(QStringLiteral("menuThumbnailSize"));
    size_menu->addAction(thumbnails_->GetAction(KeyAction::ZoomIn));
    size_menu->addAction(thumbnails_->GetAction(KeyAction::ZoomOut));
    size_menu->addSeparator();
    size_menu->addActions(thumbnail_sizes_->actions());
    view_menu->addAction(show_filenames_);
    thumbnail_only_ << size_menu->menuAction() << show_filenames_;
    view_menu->addSeparator();
    // The animation playing (docs/milestones/M16.5-loading-and-reading-animation.md,
    // 閱讀模式的動畫): the reading mode's actions, the speeds shared with the
    // preview mode.
    QMenu* reading_animation_menu = view_menu->addMenu(tr("A&nimation"));
    reading_animation_menu->setObjectName(QStringLiteral("menuReadingAnimation"));
    for (const KeyAction action :
         {KeyAction::ToggleAnimation, KeyAction::NextFrame, KeyAction::PreviousFrame}) {
        reading_animation_menu->addAction(reading_->GetAction(action));
    }
    reading_animation_menu->addSeparator();
    for (const KeyAction action : {KeyAction::SpeedUpAnimation, KeyAction::SlowDownAnimation,
                                   KeyAction::ResetAnimationSpeed}) {
        reading_animation_menu->addAction(reading_->GetAction(action));
    }
    QMenu* reading_speed_menu = reading_animation_menu->addMenu(tr("Playback &Speed"));
    reading_speed_menu->setObjectName(QStringLiteral("menuReadingAnimationSpeed"));
    reading_speed_menu->addActions(preview_->GetAnimationSpeedActions());
    reading_animation_menu->addSeparator();
    reading_animation_menu->addAction(reading_->GetAction(KeyAction::ToggleAnimationAutoplay));
    reading_animation_menu->addAction(reading_->GetAction(KeyAction::ToggleAnimationLoop));
    reading_only_ << reading_animation_menu->menuAction();
    // docs/milestones/M12-animation.md, 圖 3: playing and the steps are grey
    // on other pages.
    QMenu* animation_menu = view_menu->addMenu(tr("A&nimation"));
    animation_menu->setObjectName(QStringLiteral("menuAnimation"));
    animation_menu->addAction(preview_->GetAction(KeyAction::ToggleAnimation));
    animation_menu->addAction(preview_->GetAction(KeyAction::NextFrame));
    animation_menu->addAction(preview_->GetAction(KeyAction::PreviousFrame));
    animation_menu->addSeparator();
    animation_menu->addAction(preview_->GetAction(KeyAction::SpeedUpAnimation));
    animation_menu->addAction(preview_->GetAction(KeyAction::SlowDownAnimation));
    animation_menu->addAction(preview_->GetAction(KeyAction::ResetAnimationSpeed));
    QMenu* speed_menu = animation_menu->addMenu(tr("Playback &Speed"));
    speed_menu->setObjectName(QStringLiteral("menuAnimationSpeed"));
    speed_menu->addActions(preview_->GetAnimationSpeedActions());
    animation_menu->addSeparator();
    animation_menu->addAction(preview_->GetAnimationAutoplayAction());
    animation_menu->addAction(preview_->GetAnimationLoopAction());
    preview_only_ << display_mode_menu_->menuAction() << animation_menu->menuAction();
    // docs/milestones/M11-interpolation.md, 圖 1; shared with the reading mode
    // (M14). "Scaling quality" since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 待確認問題 6): the term was image
    // processing's.
    QMenu* interpolation_menu = view_menu->addMenu(tr("Scaling &Quality"));
    interpolation_menu->setObjectName(QStringLiteral("menuInterpolation"));
    interpolation_menu->addActions(preview_->GetInterpolationActions());
    interpolation_menu->addSeparator();
    interpolation_menu->addAction(preview_->GetAction(KeyAction::SwitchInterpolation));
    viewer_only_ << interpolation_menu->menuAction();
    view_menu->addSeparator();
    // docs/milestones/M28-layout.md, 圖 2 (M28-02): a check for each bar,
    // checked when it always shows; set as in the settings. The preview and
    // the reading modes' only: the thumbnail mode shows its bars always. The
    // left bar third (docs/milestones/M28.5-left-bar.md, 圖 6).
    QMenu* layout_menu = view_menu->addMenu(tr("La&yout"));
    layout_menu->setObjectName(QStringLiteral("menuLayout"));
    const auto add_layout_bar = [this, layout_menu](LayoutBar bar, const QString& text,
                                                    const QString& name) {
        QAction* action = layout_menu->addAction(text);
        action->setObjectName(name);
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, [this, bar](bool shown) {
            SetLayoutBar(bar, shown ? BarMode::Shown : BarMode::AutoHide);
        });
        return action;
    };
    // What the check means said since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3, R2-U112).
    layout_top_bar_ = add_layout_bar(LayoutBar::Top, tr("Always Show the &Top Bar"),
                                     QStringLiteral("actionLayoutTopBar"));
    layout_bottom_bar_ = add_layout_bar(LayoutBar::Bottom, tr("Always Show the &Bottom Bar"),
                                        QStringLiteral("actionLayoutBottomBar"));
    layout_left_bar_ = add_layout_bar(LayoutBar::Left, tr("Always Show the &Left Bar"),
                                      QStringLiteral("actionLayoutLeftBar"));
    viewer_only_ << layout_menu->menuAction();
    UpdateLayoutMenu();
    // Tab, in the reading mode's menu (M14, 圖 4); the preview mode's too since
    // M32.5 (R2-U118).
    view_menu->addAction(preview_->GetAction(KeyAction::ToggleControlBars));
    view_menu->addAction(reading_->GetAction(KeyAction::ToggleControlBars));
    preview_only_ << preview_->GetAction(KeyAction::ToggleControlBars);
    reading_only_ << reading_->GetAction(KeyAction::ToggleControlBars);
    view_menu->addAction(folder_tree_action_);  // the three modes' (圖 6)
    view_menu->addAction(show_bookmarks_bar_);
    view_menu->addAction(full_screen_);
    view_menu->addAction(immersive_mode_);  // the three modes' (圖 6, M28.5-17)
    view_menu->addSeparator();
    QMenu* sort_menu = view_menu->addMenu(tr("&Sort By"));
    sort_menu->setObjectName(QStringLiteral("menuSort"));
    sort_menu->addActions(sort_keys_->actions());
    sort_menu->addSeparator();
    sort_menu->addAction(sort_natural_);
    sort_menu->addAction(sort_descending_);
    // The thumbnails' results only (docs/milestones/M29-search-covers-sort.md,
    // 設計重點 2.5), expanding and collapsing the groups beside (M29-05):
    // shown only where they apply (M29-18, UpdateGroupActions()).
    view_group_menu_ = AddGroupMenu(view_menu);
    thumbnail_only_ << view_menu->addSeparator();
    for (const KeyAction action : {KeyAction::ExpandAllGroups, KeyAction::CollapseAllGroups}) {
        view_menu->addAction(thumbnails_->GetAction(action));
    }
    view_menu->addSeparator();
    view_menu->addAction(error_list_action_);  // docs/milestones/M10-progress-diagnostics.md, 圖 4
    view_menu->addAction(refresh_);

    // docs/milestones/M7-preview-mode.md, 圖 7: the preview mode's below.
    QMenu* go_menu = menuBar()->addMenu(tr("&Go"));
    go_menu->setObjectName(QStringLiteral("menuGo"));
    go_menu->addAction(go_back_);
    go_menu->addAction(go_forward_);
    go_menu->addAction(go_up_);
    // As Esc, with its key as the page's menu says it, in the page modes
    // (docs/milestones/M32.5-interface-structure.md, 工作項目 3).
    go_menu->addAction(back_to_thumbnails_);
    viewer_only_ << back_to_thumbnails_;
    connect(go_menu, &QMenu::aboutToShow, this, [this] {
        if (IsPreviewMode()) {
            ShowKeyOfLeaving(KeyContext::PreviewMode);
        } else if (IsReadingMode()) {
            ShowKeyOfLeaving(KeyContext::ReadingMode);
        }
    });
    go_menu->addSeparator();
    const auto add = [this, go_menu](KeyAction action) {
        go_menu->addAction(preview_->GetAction(action));
        preview_only_ << preview_->GetAction(action);
    };
    add(KeyAction::NextImage);
    add(KeyAction::PreviousImage);
    add(KeyAction::FirstImage);
    add(KeyAction::LastImage);
    add(KeyAction::GoToPage);
    // The reading mode's (docs/milestones/M14-reading-mode.md, 圖 4), in the
    // preview mode's order since M32.5 (工作項目 3).
    const auto add_reading = [this, go_menu](KeyAction action) {
        go_menu->addAction(reading_->GetAction(action));
        reading_only_ << reading_->GetAction(action);
    };
    for (const KeyAction action :
         {KeyAction::NextImage, KeyAction::PreviousImage, KeyAction::ScrollToTop,
          KeyAction::ScrollToBottom, KeyAction::GoToPage}) {
        add_reading(action);
    }
    go_menu->addSeparator();
    add(KeyAction::NextFolder);
    add(KeyAction::PreviousFolder);
    add_reading(KeyAction::NextFolder);
    add_reading(KeyAction::PreviousFolder);
    // The thumbnail mode's, in the same place (M9.5).
    for (const KeyAction action : {KeyAction::NextFolder, KeyAction::PreviousFolder}) {
        go_menu->addAction(thumbnails_->GetAction(action));
        thumbnail_only_ << thumbnails_->GetAction(action);
    }

    // docs/milestones/M10-progress-diagnostics.md, 圖 4: filled when opened.
    history_menu_ = menuBar()->addMenu(tr("Hi&story"));
    history_menu_->setObjectName(QStringLiteral("menuHistory"));
    history_menu_->setToolTipsVisible(true);  // the whole path of an entry
    connect(history_menu_, &QMenu::aboutToShow, this, &MainWindow::UpdateHistoryMenu);

    // docs/milestones/M18-bookmarks.md, 圖 3: filled when opened, so that it
    // follows the bookmarks.
    bookmarks_menu_ = menuBar()->addMenu(tr("&Bookmarks"));
    bookmarks_menu_->setObjectName(QStringLiteral("menuBookmarks"));
    bookmarks_menu_->setToolTipsVisible(true);  // where a bookmark leads
    connect(bookmarks_menu_, &QMenu::aboutToShow, this, &MainWindow::UpdateBookmarksMenu);

    QMenu* help_menu = menuBar()->addMenu(tr("&Help"));
    help_menu->setObjectName(QStringLiteral("menuHelp"));
    help_menu->addAction(user_guide_action_);
    help_menu->addAction(tr("Open &Log Folder"), this, &MainWindow::OnOpenLogFolder)
        ->setObjectName(QStringLiteral("actionOpenLogFolder"));
    help_menu->addSeparator();
    help_menu->addAction(tr("&About Tsuzuku"), this, &MainWindow::OnAbout)
        ->setObjectName(QStringLiteral("actionAbout"));
}

void MainWindow::CreateToolBar()
{
    toolbar_ = addToolBar(tr("Navigation"));
    toolbar_->setObjectName(QStringLiteral("navigationToolBar"));
    toolbar_->setMovable(false);
    // Their tooltips with their keys (UpdateToolBarTips()).
    for (QAction* action : {go_back_, go_forward_, go_up_, refresh_}) {
        toolbar_->addAction(action);
    }
    toolbar_->addSeparator();
    // The results of a search browsed (docs/milestones/
    // M29-search-covers-sort.md, M29-02): their tag, before the location,
    // while browsing them.
    results_tag_ = new ResultsTag(toolbar_);
    results_tag_->setObjectName(QStringLiteral("resultsTag"));
    results_tag_->SetIconSize(toolbar_->iconSize());
    connect(toolbar_, &QToolBar::iconSizeChanged, results_tag_, &ResultsTag::SetIconSize);
    connect(results_tag_, &ResultsTag::Clicked, this, &MainWindow::BackToResults);
    connect(results_tag_, &ResultsTag::CloseClicked, &navigator_,
            &ContentNavigator::StopBrowsingResults);
    results_tag_action_ = toolbar_->addWidget(results_tag_);
    results_tag_action_->setObjectName(QStringLiteral("resultsTagAction"));
    results_tag_action_->setVisible(false);
    // The location: shown, selected and copied; or a path typed, opened with
    // Enter (M14-10; only shown before). A click gives it the keys.
    location_ = new QLineEdit(toolbar_);
    location_->setObjectName(QStringLiteral("locationEdit"));
    location_->setFocusPolicy(Qt::ClickFocus);
    location_->setAcceptDrops(false);  // a file dropped there opens, as anywhere (M3)
    connect(location_, &QLineEdit::returnPressed, this, &MainWindow::OnLocationEntered);
    // The star at its end, as in a browser's address bar (docs/milestones/
    // M18-bookmarks.md, 圖 1).
    star_icon_ = ThemedIcon(QStringLiteral("star"));
    filled_star_icon_ = ThemedIcon(QStringLiteral("star-filled"));
    bookmark_star_ = location_->addAction(star_icon_, QLineEdit::TrailingPosition);
    bookmark_star_->setObjectName(QStringLiteral("bookmarkStarAction"));
    connect(bookmark_star_, &QAction::triggered, this, &MainWindow::BookmarkCurrentLocation);
    toolbar_->addWidget(location_);
    // Play or pause, on animations only (docs/milestones/M12-animation.md,
    // 圖 1): the location is wider without it. Autoplay and loop before it,
    // the speed after it (docs/milestones/M13-double-page.md, 圖 8). Buttons
    // of their own for the actions, as the toolbar's own buttons are: hiding
    // them leaves the menus' items alone; autoplay and loop pressed while on.
    animation_separator_ = toolbar_->addSeparator();
    const auto button_for = [this](const char* name, QAction* action) {
        auto* button = new QToolButton(toolbar_);
        button->setObjectName(QLatin1String(name));
        button->setAutoRaise(true);
        button->setFocusPolicy(Qt::NoFocus);  // the keys stay with the page
        button->setDefaultAction(action);
        connect(toolbar_, &QToolBar::iconSizeChanged, button, &QToolButton::setIconSize);
        return toolbar_->addWidget(button);
    };
    animation_autoplay_action_ =
        button_for("animationAutoplayButton", preview_->GetAnimationAutoplayAction());
    animation_loop_action_ = button_for("animationLoopButton", preview_->GetAnimationLoopAction());
    animation_button_action_ =
        button_for("animationButton", preview_->GetAction(KeyAction::ToggleAnimation));
    animation_button_ = toolbar_->findChild<QToolButton*>(QStringLiteral("animationButton"));
    animation_autoplay_button_ =
        toolbar_->findChild<QToolButton*>(QStringLiteral("animationAutoplayButton"));
    animation_loop_button_ =
        toolbar_->findChild<QToolButton*>(QStringLiteral("animationLoopButton"));
    animation_speed_button_ = new QToolButton(toolbar_);
    animation_speed_button_->setObjectName(QStringLiteral("animationSpeedButton"));
    animation_speed_button_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    animation_speed_button_->setPopupMode(QToolButton::InstantPopup);
    animation_speed_button_->setFocusPolicy(Qt::NoFocus);
    animation_speed_button_->setToolTip(tr("Playback Speed"));
    auto* speeds = new QMenu(animation_speed_button_);
    speeds->addActions(preview_->GetAnimationSpeedActions());
    animation_speed_button_->setMenu(speeds);
    animation_speed_action_ = toolbar_->addWidget(animation_speed_button_);
    // The viewing buttons (docs/milestones/M7-preview-mode.md, 圖 1, 方案 B).
    // The display mode is the preview mode's; zooming changes the size of
    // the thumbnails in the thumbnail mode, as Ctrl+= and Ctrl+- do there,
    // and the page width in the reading mode (M14).
    toolbar_->addSeparator();
    display_mode_button_ = new QToolButton(toolbar_);
    display_mode_button_->setObjectName(QStringLiteral("displayModeButton"));
    display_mode_button_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    display_mode_button_->setPopupMode(QToolButton::InstantPopup);
    display_mode_button_->setFocusPolicy(Qt::NoFocus);  // the keys stay with the page
    display_mode_button_->setToolTip(WithoutMnemonic(display_mode_menu_->title()));
    // As the View menu's (docs/milestones/M13-double-page.md, 圖 5).
    auto* modes = new QMenu(display_mode_button_);
    modes->addActions(display_mode_menu_->actions());
    display_mode_button_->setMenu(modes);
    preview_only_ << toolbar_->addWidget(display_mode_button_);
    // The reading mode's page width in its place (docs/milestones/
    // M14-reading-mode.md, 圖 1), as the View menu's.
    page_width_button_ = new QToolButton(toolbar_);
    page_width_button_->setObjectName(QStringLiteral("pageWidthButton"));
    page_width_button_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    page_width_button_->setPopupMode(QToolButton::InstantPopup);
    page_width_button_->setFocusPolicy(Qt::NoFocus);  // the keys stay with the pages
    page_width_button_->setToolTip(WithoutMnemonic(page_width_menu_->title()));
    page_width_button_->setText(GetPageWidthText());
    auto* widths = new QMenu(page_width_button_);
    widths->addActions(page_width_menu_->actions());
    page_width_button_->setMenu(widths);
    reading_only_ << toolbar_->addWidget(page_width_button_);
    // Each mode's zooming: the thumbnail size, the scale, the page width; the
    // action of the mode shown.
    const auto zoom = [this](const char* name, const char* icon, KeyAction zoom_action) {
        auto* action = new QAction(ThemedIcon(QLatin1String(icon)),
                                   WithoutMnemonic(preview_->GetAction(zoom_action)->text()), this);
        action->setObjectName(QLatin1String(name));
        connect(action, &QAction::triggered, this,
                [this, zoom_action] { GetShownAction(zoom_action)->trigger(); });
        toolbar_->addAction(action);
        return action;
    };
    zoom_out_ = zoom("actionZoomOut", "zoom-out", KeyAction::ZoomOut);
    zoom_in_ = zoom("actionZoomIn", "zoom-in", KeyAction::ZoomIn);
    full_screen_->setIcon(ThemedIcon(QStringLiteral("full-screen")));
    toolbar_->addAction(full_screen_);
    // The modes' buttons at the end (docs/milestones/
    // M32.5-interface-structure.md, 實作時的決定 2, M32.5-01, R2-U04): the
    // buttons that come and go with the modes are all before them, so that
    // they stay in place. The mode shown pressed (the actions are checkable,
    // in a group); their tips say what each is (UpdateToolBarTips()). Hidden
    // with the toolbar, as the top bar hides.
    toolbar_->addSeparator();
    thumbnail_mode_->setIcon(ThemedIcon(QStringLiteral("thumbnail-mode")));
    preview_mode_->setIcon(ThemedIcon(QStringLiteral("preview-mode")));
    reading_mode_->setIcon(ThemedIcon(QStringLiteral("reading-mode")));
    for (QAction* mode : {thumbnail_mode_, preview_mode_, reading_mode_}) {
        toolbar_->addAction(mode);
    }
    UpdateIconSizes();
    UpdateToolBarTips();
}

void MainWindow::UpdateToolBarTips()
{
    if (zoom_in_ == nullptr) {
        return;  // the toolbar not made yet
    }
    // The menu items' names: without the mnemonic, which Qt leaves as "(B)"
    // in a translation's "返回(&B)".
    // The modes' with a line of what each is, the user guide's words (M32.5,
    // R2-U05).
    const std::pair<QAction*, QString> modes[] = {
        {thumbnail_mode_, tr("Browse as in a file manager")},
        {preview_mode_, tr("One page, or two side by side, at a time")},
        {reading_mode_, tr("All the pages, one below the other, for webtoons")}};
    for (const auto& [action, what] : modes) {
        action->setToolTip(WithKey(WithoutMnemonic(action->text()), action->shortcut()) + u'\n' +
                           what);
    }
    for (QAction* action : {go_back_, go_forward_, go_up_, refresh_, full_screen_}) {
        action->setToolTip(WithKey(WithoutMnemonic(action->text()), action->shortcut()));
    }
    if (folder_tree_action_ != nullptr) {  // the icon bar's (M28.5)
        folder_tree_action_->setToolTip(
            WithKey(WithoutMnemonic(folder_tree_action_->text()), folder_tree_action_->shortcut()));
    }
    // Named as the mode shown has them, with the global keys (M26.5).
    const auto shown_tip = [this](KeyAction key_action) {
        const QAction* action = GetShownAction(key_action);
        return WithKey(WithoutMnemonic(action->text()), action->shortcut());
    };
    const auto zoom_tip = [this, &shown_tip](KeyAction zoom_action) {
        if (IsViewerMode()) {
            return shown_tip(zoom_action);
        }
        // Its menu item is only "Larger" (in "Thumbnail Size"): the
        // thumbnail mode's name of it.
        return WithKey(ShortcutsPage::ActionText(KeyContext::ThumbnailMode, zoom_action),
                       thumbnails_->GetAction(zoom_action)->shortcut());
    };
    zoom_out_->setToolTip(zoom_tip(KeyAction::ZoomOut));
    zoom_in_->setToolTip(zoom_tip(KeyAction::ZoomIn));
}

QAction* MainWindow::GetShownAction(KeyAction action) const
{
    if (IsPreviewMode()) {
        return preview_->GetAction(action);
    }
    if (IsReadingMode()) {
        return reading_->GetAction(action);
    }
    return thumbnails_->GetAction(action);
}

void MainWindow::UpdateIconSizes()
{
    const int side = ToolBarIconSide(font());
    toolbar_->setIconSize(QSize(side, side));
    if (error_count_ != nullptr) {
        error_count_->setIconSize(QSize(side, side));
    }
    if (icon_bar_ != nullptr) {
        icon_bar_->SetIconSide(side);  // and its room with it
        folder_panel_->SetIconSide(side);
        tree_find_bar_->SetIconSide(side);
        folder_tree_->setIconSize(QSize(side, side));  // as large as the text (設計重點 4.4)
        UpdateLeftBar();
    }
}

void MainWindow::CreateStatusBar()
{
    // No resize grip, as in VS Code: the window is resized from its edges.
    statusBar()->setSizeGripEnabled(false);
    // On the left, the item counts or the page number, in one widget: the
    // mode shows one of the two. The status bar shows no messages, which
    // would hide them (the hints are toasts, M9.5-01).
    auto* left = new QWidget(this);
    auto* left_layout = new QHBoxLayout(left);
    left_layout->setContentsMargins(0, 0, 0, 0);
    left_layout->setSpacing(0);
    item_counts_ = new QLabel(left);
    item_counts_->setObjectName(QStringLiteral("itemCountLabel"));
    item_counts_->setTextFormat(Qt::PlainText);  // a search's folder's name, as written
    left_layout->addWidget(item_counts_);
    page_number_ = new QToolButton(left);
    page_number_->setObjectName(QStringLiteral("pageNumberButton"));
    page_number_->setToolButtonStyle(Qt::ToolButtonTextOnly);
    page_number_->setFocusPolicy(Qt::NoFocus);  // the keys stay with the page
    page_number_->setToolTip(tr("Go to Page"));
    // As high as the line it is in: the status bar is as high as in the
    // thumbnail mode, where it has only labels.
    page_number_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
    connect(page_number_, &QToolButton::clicked, this, &MainWindow::StartGoingToPage);
    left_layout->addWidget(page_number_);
    // The errors here, as VS Code shows its problems (docs/milestones/
    // M10-progress-diagnostics.md, 圖 3).
    error_count_ = new QToolButton(left);
    error_count_->setObjectName(QStringLiteral("errorCountButton"));
    error_count_->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    error_count_->setIcon(ThemedIcon(QStringLiteral("image-error")));
    error_count_->setIconSize(toolbar_->iconSize());  // as the toolbar's (UpdateIconSizes())
    error_count_->setFocusPolicy(Qt::NoFocus);
    error_count_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Ignored);
    error_count_->hide();
    connect(error_count_, &QToolButton::clicked, this, &MainWindow::ShowErrorList);
    left_layout->addSpacing(12);
    left_layout->addWidget(error_count_);
    left_layout->addStretch(1);
    statusBar()->addWidget(left, 1);
    // On the right, the selection; or the name of the page and the zoom.
    selection_ = new QLabel(this);
    selection_->setObjectName(QStringLiteral("selectionLabel"));
    statusBar()->addPermanentWidget(selection_);
    page_name_ = new ElidedLabel(this);
    page_name_->setObjectName(QStringLiteral("pageNameLabel"));
    statusBar()->addPermanentWidget(page_name_);
    // The frame of an animation (docs/milestones/M12-animation.md, 圖 1).
    animation_frame_ = new QLabel(this);
    animation_frame_->setObjectName(QStringLiteral("animationFrameLabel"));
    statusBar()->addPermanentWidget(animation_frame_);
    zoom_ = new QLabel(this);
    zoom_->setObjectName(QStringLiteral("zoomLabel"));
    zoom_->setCursor(Qt::PointingHandCursor);  // a click types it in (eventFilter())
    statusBar()->addPermanentWidget(zoom_);
    zoom_input_ = new QLineEdit(this);
    zoom_input_->setObjectName(QStringLiteral("zoomInput"));
    // Digits only, clamped to the range when applied: a number below it is
    // not refused as it is typed.
    zoom_input_->setValidator(
        new QRegularExpressionValidator(QRegularExpression(QStringLiteral("[0-9]{0,4}")), this));
    zoom_input_->setMaximumWidth(zoom_input_->fontMetrics().horizontalAdvance(QStringLiteral("0")) *
                                 8);
    zoom_input_->hide();
    statusBar()->addPermanentWidget(zoom_input_);
    connect(zoom_input_, &QLineEdit::returnPressed, this, [this] { EndZoomInput(true); });
}

void MainWindow::CreatePreviewBars()
{
    // The page slider, in a row of its own between the page and the status
    // bar, as wide as the window.
    page_slider_bar_ = new QWidget(centralWidget());
    page_slider_bar_->setObjectName(QStringLiteral("pageSliderBar"));
    auto* layout = new QHBoxLayout(page_slider_bar_);
    layout->setContentsMargins(kPageSliderMargin, 0, kPageSliderMargin, 0);
    page_slider_ = new PageSlider(page_slider_bar_);
    layout->addWidget(page_slider_);
    centralWidget()->layout()->addWidget(page_slider_bar_);
    // Over the page, out of the layout: shown while the slider is dragged.
    slider_thumbnails_ = new PageSliderPreview(centralWidget());
    slider_thumbnails_->SetThumbnailService(thumbnail_service_.get());
    slider_thumbnails_->hide();
    // Dragged, it shows the number of the page it is at and the thumbnails
    // around it, and that page is shown when it is let go. A click beside the
    // handle goes there. Esc cancels (eventFilter()). The keys move it as a
    // drag does (StartGoingToPage()), until Enter or Esc.
    connect(page_slider_, &QSlider::sliderPressed, this, [this] {
        const int position = page_slider_->sliderPosition();
        ShowPageNumber(PageOfSliderPosition(position));
        ShowSliderThumbnails(position);
    });
    const auto moved = [this](int position) {
        if (slider_typed_ && slider_typed_->position != position) {
            slider_typed_.reset();  // moved by other keys
        }
        ShowPageNumber(GetSliderTarget(position));
        if (slider_thumbnails_->isVisible()) {
            slider_thumbnails_->SetTarget(position - 1);
        }
    };
    // A page number typed: in the double page, the spread holding it.
    page_slider_->SetPositionOfPage([this](int number) {
        const int last = static_cast<int>(GetViewerPages().size()) - 1;
        const int page = std::clamp(number - 1, 0, std::max(0, last));
        slider_typed_ = TypedPage{page, SliderPositionOfPage(page)};
        return slider_typed_->position;
    });
    connect(page_slider_, &QSlider::sliderMoved, this, moved);
    connect(page_slider_, &PageSlider::KeyboardMoved, this, moved);
    connect(page_slider_, &QSlider::sliderReleased, this,
            [this] { EndSliderOperation(page_slider_->sliderPosition()); });
    connect(page_slider_, &PageSlider::KeyboardAccepted, this,
            [this](int position) { EndSliderOperation(position); });
    connect(page_slider_, &PageSlider::DragCanceled, this,
            [this] { EndSliderOperation(std::nullopt); });
    connect(page_slider_, &PageSlider::KeyboardCanceled, this,
            [this] { EndSliderOperation(std::nullopt); });
    // A thumbnail clicked while the keys operate it: its page (spread), as
    // Enter there (docs/milestones/M29.5-tree-jump-redo.md, 設計重點 1). A
    // place left empty clicked: cancelled, as a click elsewhere (M29.5-01).
    // Either way they are gone: the second click of a double-click does
    // nothing on the page under them.
    const auto clicked_away = [this] {
        thumbnail_clicked_area_ =
            QRect(slider_thumbnails_->mapTo(this, QPoint(0, 0)), slider_thumbnails_->size());
        thumbnail_clicked_.setRemainingTime(QApplication::doubleClickInterval());
    };
    connect(slider_thumbnails_, &PageSliderPreview::PlaceClicked, this,
            [this, clicked_away](int index) {
                clicked_away();
                page_slider_->AcceptKeyboard(index + 1);
            });
    connect(slider_thumbnails_, &PageSliderPreview::EmptyClicked, this, [this, clicked_away] {
        clicked_away();
        page_slider_->CancelKeyboard();
    });
    // Dragged: the handle to the place in the middle, as the keys move it.
    connect(slider_thumbnails_, &PageSliderPreview::TargetDragged, this,
            [this](int index) { page_slider_->MoveKeyboard(index + 1); });
    // The wheel over it turns the pages (M7-05) as → and ← do: past the last
    // one as the settings say in the preview mode; at the end of the reading
    // mode, the key that goes on said (M27-02).
    connect(page_slider_, &PageSlider::PagesTurned, this, [this](int pages) {
        for (int i = 0; i < std::abs(pages); ++i) {
            if (IsReadingMode()) {
                if (pages > 0) {
                    reading_->NextPage();
                } else {
                    reading_->PreviousPage();
                }
            } else if (pages > 0) {
                preview_->NextPage();
            } else {
                preview_->PreviousPage();
            }
        }
    });
    connect(page_slider_, &QSlider::valueChanged, this, [this](int value) {
        if (!page_slider_->isSliderDown()) {
            GoToViewerPage(PageOfSliderPosition(value));
        }
    });

    connect(preview_, &PreviewPanel::PageChanged, this, &MainWindow::UpdatePreviewStatus);
    connect(preview_, &PreviewPanel::PageShown, this, &MainWindow::UpdatePreviewStatus);
    connect(preview_, &PreviewPanel::ViewChanged, this, &MainWindow::UpdatePreviewStatus);
    connect(preview_, &PreviewPanel::GoToPageRequested, this, &MainWindow::StartGoingToPage);
    connect(preview_, &PreviewPanel::ZoomInputRequested, this, &MainWindow::StartZoomInput);
    connect(reading_, &ReadingPanel::ZoomInputRequested, this, &MainWindow::StartZoomInput);
}

void MainWindow::UpdatePreviewStatus()
{
    if (IsReadingMode()) {
        UpdateReadingStatus();
        return;
    }
    const int count = preview_->GetPageCount();
    const int index = preview_->GetPageIndex();
    // The number is known once the location is listed.
    page_number_->setVisible(IsPreviewMode() && index >= 0);
    // While the slider is dragged or the keys operate it, the number is of
    // the page it is at; the keys are where the name is.
    const bool keyboard = page_slider_->IsKeyboardActive();
    if (!page_slider_->isSliderDown() && !keyboard) {
        // In the double page, a position for each spread (M13).
        slider_spreads_ = preview_->IsDoublePage() ? preview_->GetSpreads() : QList<Spread>();
        const int positions = slider_spreads_.isEmpty() ? count : int(slider_spreads_.size());
        const QSignalBlocker blocker(page_slider_);
        page_slider_->setRange(1, std::max(1, positions));
        page_slider_->setValue(SliderPositionOfPage(index));
        page_slider_->setEnabled(positions > 1);
        ShowPageNumber(index);
    }
    // In the double page, the pages of the spread shown, in their order; the
    // keys' file operations are on the first one (docs/milestones/
    // M13-double-page.md, 雙頁時的對象).
    const QList<int> spread = preview_->GetSpreadPages();
    if (!keyboard && !zoom_input_active_) {
        if (spread.size() == 2) {
            page_name_->SetFullText(tr("%1  %2", "the names of the two pages side by side")
                                        .arg(preview_->GetPages().at(spread.first()).name,
                                             preview_->GetPages().at(spread.last()).name));
        } else {
            page_name_->SetFullText(preview_->GetPagePath().GetName());
        }
    }
    // While a context menu is open over a page, its operations stay on it
    // (code review: the status is updated meanwhile, as sizes are read).
    if (IsPreviewMode() && !context_page_) {
        file_actions_->SetPreviewPage(!spread.isEmpty()
                                          ? std::optional(preview_->GetPages().at(spread.first()))
                                          : std::nullopt);
        UpdatePreviewFrame();
    }
    for (const QAction* action : preview_->GetDisplayModeActions()) {
        if (action->isChecked()) {
            const QString mode = WithoutMnemonic(action->text());
            display_mode_button_->setText(
                preview_->IsDoublePage() ? tr("%1 · Double Page").arg(mode) : mode);
        }
    }
    // Of the original size; none for a page that failed.
    const PageGeometry& geometry = preview_->GetGeometry();
    zoom_->setText(geometry.HasPage() ? QStringLiteral("%1%").arg(qRound(geometry.GetScale() * 100))
                                      : QStringLiteral("\u2014"));
    zoom_->setToolTip(tr("Click to type in the scale"));
    // Laid out at once: a longer name gets its room now, not shortened until
    // the layout's request comes round.
    statusBar()->layout()->activate();
}

void MainWindow::UpdateReadingStatus()
{
    const int index = reading_->GetCurrentPage();
    // The number is known once the location is listed.
    page_number_->setVisible(index >= 0);
    const bool keyboard = page_slider_->IsKeyboardActive();
    if (!page_slider_->isSliderDown() && !keyboard) {
        slider_spreads_.clear();  // a position for each page
        const int count = reading_->GetPageCount();
        const QSignalBlocker blocker(page_slider_);
        page_slider_->setRange(1, std::max(1, count));
        page_slider_->setValue(index + 1);
        page_slider_->setEnabled(count > 1);
        ShowPageNumber(index);
    }
    if (!keyboard && !zoom_input_active_) {
        page_name_->SetFullText(reading_->GetCurrentPath().GetName());
    }
    // The keys' file operations are on it.
    if (!context_page_) {
        file_actions_->SetPreviewPage(index >= 0 ? std::optional(reading_->GetPages().at(index))
                                                 : std::nullopt);
        UpdatePreviewFrame();  // its frame shown, if it plays (M16.5)
    }
    zoom_->setText(reading_->IsOriginalSize() ? tr("Original Size")
                                              : tr("Width %1%").arg(reading_->GetWidthPercent()));
    zoom_->setToolTip(tr("Click to type in the page width"));
    page_width_button_->setText(GetPageWidthText());
    statusBar()->layout()->activate();
}

QString MainWindow::GetPageWidthText() const
{
    return reading_->IsOriginalSize() ? tr("Original Size")
                                      : QStringLiteral("%1%").arg(reading_->GetWidthPercent());
}

void MainWindow::UpdateAnimationStatus()
{
    // The animations of the mode shown; in the reading mode the one playing
    // (M16.5), its play button the reading mode's action.
    const bool reading = IsReadingMode();
    QList<const AnimationPlayer*> players;
    if (IsPreviewMode()) {
        players = preview_->GetAnimations();
    } else if (reading && reading_->IsAnimated()) {
        players << &reading_->GetAnimation();
    }
    // The buttons do the mode's actions, their tooltips with its keys (code
    // review: autoplay and loop had the preview mode's).
    const auto use = [](QToolButton* button, QAction* action) {
        if (QAction* before = button->defaultAction(); before != action) {
            button->removeAction(before);
            button->setDefaultAction(action);
        }
    };
    use(animation_button_, reading ? reading_->GetAction(KeyAction::ToggleAnimation)
                                   : preview_->GetAction(KeyAction::ToggleAnimation));
    use(animation_autoplay_button_, reading
                                        ? reading_->GetAction(KeyAction::ToggleAnimationAutoplay)
                                        : preview_->GetAnimationAutoplayAction());
    use(animation_loop_button_, reading ? reading_->GetAction(KeyAction::ToggleAnimationLoop)
                                        : preview_->GetAnimationLoopAction());
    const bool shown = !players.isEmpty();
    animation_separator_->setVisible(shown);
    for (QAction* action : {animation_autoplay_action_, animation_loop_action_,
                            animation_button_action_, animation_speed_action_}) {
        action->setVisible(shown);
    }
    animation_frame_->setVisible(shown);
    UpdatePreviewFrame();  // what is copied
    if (!shown) {
        return;
    }
    const double speed = reading ? reading_->GetAnimationSpeed() : preview_->GetAnimationSpeed();
    animation_speed_button_->setText(AnimationSpeedText(speed));
    // "3 / 24", with the speed when it is not 1x: "3 / 24 (1.5x)"; the double
    // page's two in the order of the pages, "3 / 24  10 / 30" (docs/
    // milestones/M13-double-page.md, 雙頁時的動畫).
    const bool normal_speed = qFuzzyCompare(speed, 1.0);
    const auto text = [&players, speed, normal_speed](bool widest) {
        QList<int> numbers;  // each frame shown and the frames
        for (const AnimationPlayer* player : players) {
            numbers << (widest ? player->GetFrameCount() : player->GetFrameIndex() + 1)
                    << player->GetFrameCount();
        }
        if (numbers.size() == 4) {
            const QString frames =
                normal_speed ? tr("%1 / %2  %3 / %4") : tr("%1 / %2  %3 / %4 (%5)");
            const QString joined =
                frames.arg(numbers[0]).arg(numbers[1]).arg(numbers[2]).arg(numbers[3]);
            return normal_speed ? joined : joined.arg(AnimationSpeedText(speed));
        }
        return normal_speed ? tr("%1 / %2").arg(numbers[0]).arg(numbers[1])
                            : tr("%1 / %2 (%3)")
                                  .arg(numbers[0])
                                  .arg(numbers[1])
                                  .arg(AnimationSpeedText(speed));
    };
    animation_frame_->setText(text(false));
    // As wide as with the largest number: the name beside it stays still
    // while it plays. Measured again only when that text changes, not for
    // each frame (code review).
    if (const QString widest = text(true); widest != animation_widest_) {
        animation_widest_ = widest;
        animation_frame_->setMinimumWidth(
            animation_frame_->fontMetrics().horizontalAdvance(widest));
    }
}

void MainWindow::UpdatePreviewFrame()
{
    // Of the page the file operations are on: in the double page the first
    // one, or the one a context menu is over.
    const std::optional<VfsNode>& page = file_actions_->GetPreviewPage();
    int frame = 0;
    if (page && IsPreviewMode()) {
        frame = preview_->GetAnimationFrameOf(page->path);
    } else if (page && IsReadingMode()) {
        frame = reading_->GetAnimationFrameOf(page->path);  // M16.5
    }
    file_actions_->SetPreviewFrame(frame);
}

void MainWindow::ShowPageNumber(int index)
{
    if (IsReadingMode()) {
        page_number_->setText(tr("Page %1 of %2").arg(index + 1).arg(reading_->GetPageCount()));
        return;
    }
    // In the double page, the pages of the spread holding it: "Pages 4–5 of
    // 180" (the blank page not counted).
    const int count = preview_->GetPageCount();
    if (preview_->IsDoublePage()) {
        const QList<Spread>& spreads = preview_->GetSpreads();
        if (const int spread = PagePairing::FindSpread(spreads, index);
            spread >= 0 && spreads.at(spread).page_count == 2) {
            const int first = spreads.at(spread).first_page;
            page_number_->setText(tr("Pages %1–%2 of %3").arg(first + 1).arg(first + 2).arg(count));
            return;
        }
    }
    page_number_->setText(tr("Page %1 of %2").arg(index + 1).arg(count));
}

void MainWindow::EndSliderOperation(std::optional<int> position)
{
    preview_->SetGoingToPage(false);  // the clicks' cursor again (M30-20)
    slider_thumbnails_->SetClickable(false);
    slider_thumbnails_->hide();  // first: their jobs give way to the page
    if (position) {
        GoToViewerPage(GetSliderTarget(*position));
    }
    slider_typed_.reset();
    UpdatePreviewStatus();  // the number and the name of the page shown
    if (bottom_bar_.floating) {
        bottom_bar_.hide_timer.start();  // waits while the mouse is there
    }
}

int MainWindow::PageOfSliderPosition(int position) const
{
    if (slider_spreads_.isEmpty()) {
        return position - 1;
    }
    const int spread = std::clamp(position - 1, 0, int(slider_spreads_.size()) - 1);
    return slider_spreads_.at(spread).first_page;
}

int MainWindow::GetSliderTarget(int position) const
{
    return slider_typed_ && slider_typed_->position == position ? slider_typed_->page
                                                                : PageOfSliderPosition(position);
}

const QList<VfsNode>& MainWindow::GetViewerPages() const
{
    return IsReadingMode() ? reading_->GetPages() : preview_->GetPages();
}

void MainWindow::GoToViewerPage(int index)
{
    if (IsReadingMode()) {
        reading_->GoToPage(index);
    } else {
        preview_->GoToPage(index);
    }
}

int MainWindow::SliderPositionOfPage(int index) const
{
    if (slider_spreads_.isEmpty()) {
        return index + 1;
    }
    const int last = slider_spreads_.last().GetLastPage();
    const int spread = PagePairing::FindSpread(slider_spreads_, std::clamp(index, 0, last));
    return std::max(spread, 0) + 1;
}

void MainWindow::ShowSliderThumbnails(int position)
{
    // Shown again: a click on them is a new one, not the second of a
    // double-click.
    thumbnail_clicked_ = QDeadlineTimer();
    if (!settings_.GetSliderThumbnails() || GetViewerPages().isEmpty()) {
        return;
    }
    // In the double page, a place for each spread, as the slider's positions.
    slider_thumbnails_->SetSpreads(slider_spreads_, preview_->GetReadingDirection());
    PlaceSliderThumbnails();
    slider_thumbnails_->SetPages(GetViewerPages(), position - 1);
    slider_thumbnails_->raise();
    slider_thumbnails_->show();
    toasts_->Raise();   // the hints over them
    loading_->raise();  // and what is waited for
}

void MainWindow::PlaceSliderThumbnails()
{
    // As wide as the window, its bottom against the slider: over the page,
    // which does not move.
    slider_thumbnails_->SetTargetSize(PageSliderPreview::TargetSizeFor(views_->height()));
    const int height = slider_thumbnails_->sizeHint().height();
    slider_thumbnails_->setGeometry(0, page_slider_bar_->y() - height, centralWidget()->width(),
                                    height);
}

void MainWindow::StartGoingToPage()
{
    // Not with one page (the slider is disabled), nor while the slider is
    // dragged: it is operated already.
    if (!IsViewerMode() || GetViewerPages().size() < 2 || page_slider_->isSliderDown() ||
        page_slider_->IsKeyboardActive()) {
        return;
    }
    // The scale being typed ends first, nothing applied: ending it as the
    // slider takes the focus gave the focus to the page, and the keys ended
    // before they started (M23).
    EndZoomInput(false);
    // An auto-hidden bottom bar (full screen too) floats meanwhile, laid out
    // now: the thumbnails go against the slider.
    SetFloating(bottom_bar_, true);
    layout()->activate();
    centralWidget()->layout()->activate();
    if (!page_slider_->StartKeyboard()) {
        if (bottom_bar_.floating) {
            bottom_bar_.hide_timer.start();
        }
        return;
    }
    // A click on the page ends it: the pointer meanwhile (M30-20).
    preview_->SetGoingToPage(true);
    const int position = page_slider_->sliderPosition();
    ShowPageNumber(PageOfSliderPosition(position));
    ShowSliderThumbnails(position);
    // The thumbnails shown can be clicked meanwhile (docs/milestones/
    // M29.5-tree-jump-redo.md, 設計重點 1); the hint says so, and that a
    // touchpad swipes sideways (R3-U56, M31.5: down and up do nothing). How
    // to go there first: too long for the bar, the hint is elided in its
    // middle (R3-U06, U25, M33).
    const bool thumbnails = slider_thumbnails_->isVisible();
    slider_thumbnails_->SetClickable(thumbnails);
    QString hint;
    if (slider_spreads_.isEmpty()) {
        hint = thumbnails ? tr("Click a thumbnail, Enter: Go   ← →, wheel, touchpad sideways: "
                               "One page   PageUp/PageDown: Ten pages   Digits: Page number   "
                               "Drag the thumbnails: Move   Esc: Cancel")
                          : tr("Enter: Go   ← →, wheel, touchpad sideways: One page   "
                               "PageUp/PageDown: Ten pages   Digits: Page number   Esc: Cancel");
    } else {
        hint = thumbnails ? tr("Click a thumbnail, Enter: Go   ← →, wheel, touchpad sideways: "
                               "One spread   PageUp/PageDown: Ten spreads   Digits: Page number   "
                               "Drag the thumbnails: Move   Esc: Cancel")
                          : tr("Enter: Go   ← →, wheel, touchpad sideways: One spread   "
                               "PageUp/PageDown: Ten spreads   Digits: Page number   Esc: Cancel");
    }
    page_name_->SetFullText(hint);
    statusBar()->layout()->activate();
}

void MainWindow::StartZoomInput()
{
    if (!IsViewerMode() || zoom_input_active_) {
        return;
    }
    const bool reading = IsReadingMode();
    const int min =
        reading ? ReadingLayout::kMinWidthPercent : qRound(PageGeometry::kMinScale * 100);
    const int max =
        reading ? ReadingLayout::kMaxWidthPercent : qRound(PageGeometry::kMaxScale * 100);
    // The scale shown (the width of the page shown, in the original size:
    // M14-01); a page that failed has none: the custom scale.
    const PageGeometry& geometry = preview_->GetGeometry();
    const int value = reading              ? reading_->GetShownWidthPercent()
                      : geometry.HasPage() ? qRound(geometry.GetScale() * 100)
                                           : preview_->GetCustomScale();
    zoom_input_active_ = true;
    // An auto-hidden bottom bar floats meanwhile, as for Ctrl+G.
    SetFloating(bottom_bar_, true);
    zoom_input_->setText(QString::number(value));
    zoom_->hide();
    zoom_input_->show();
    zoom_input_->selectAll();
    zoom_input_->setFocus();
    page_name_->SetFullText((reading ? tr("Page width (%1–%2): Enter to apply, Esc to cancel")
                                     : tr("Scale (%1–%2): Enter to apply, Esc to cancel"))
                                .arg(min)
                                .arg(max));
    statusBar()->layout()->activate();
}

void MainWindow::EndZoomInput(bool apply)
{
    if (!zoom_input_active_) {
        return;
    }
    zoom_input_active_ = false;  // first: hiding the field takes its focus
    // Ended by a click into the location field: the keys stay there, to
    // type a path (M14-10); else back to the page.
    const bool to_location = QApplication::focusWidget() == location_;
    const QString text = zoom_input_->text();
    zoom_input_->hide();
    zoom_->show();
    if (apply && !text.isEmpty()) {
        if (IsReadingMode()) {
            reading_->ChooseWidthPercent(text.toInt());
        } else if (IsPreviewMode()) {
            preview_->ChooseCustomScale(text.toInt());
        }
    }
    if (!to_location) {
        if (IsReadingMode()) {
            reading_->setFocus();
        } else if (IsPreviewMode()) {
            preview_->setFocus();
        }
    }
    if (bottom_bar_.floating) {
        bottom_bar_.hide_timer.start();  // waits while the mouse is there
    }
    UpdatePreviewStatus();  // the name back
}

void MainWindow::UpdateModeWidgets()
{
    UpdateImageInfo();  // the page, or the current item
    // The pointer hidden over the pages only (M16): shown in the thumbnails;
    // between the two page modes, hidden it stays, the mouse still (M16 code
    // review).
    if (!cursor_hidden_ || !IsViewerMode()) {
        WakeCursor();
    }
    UpdatePageWait();
    UpdateAnimationWait();
    const bool preview = IsPreviewMode();
    const bool reading = IsReadingMode();
    const bool pages = preview || reading;
    preview_mode_->setChecked(preview);
    reading_mode_->setChecked(reading);
    thumbnail_mode_->setChecked(!pages);
    for (QAction* action : std::as_const(preview_only_)) {
        action->setVisible(preview);
    }
    for (QAction* action : std::as_const(reading_only_)) {
        action->setVisible(reading);
    }
    for (QAction* action : std::as_const(viewer_only_)) {
        action->setVisible(pages);
    }
    for (QAction* action : std::as_const(thumbnail_only_)) {
        action->setVisible(!pages);
    }
    UpdateGroupActions();  // the thumbnails' only
    item_counts_->setVisible(!pages);
    selection_->setVisible(!pages);
    page_name_->setVisible(pages);
    zoom_->setVisible(pages);
    UpdateToolBarTips();  // the zoom buttons' keys are the mode's
    UpdateAnimationStatus();
    UpdateControlBars();    // the mode's layout, and the page slider
    UpdatePreviewStatus();  // and the page number
    UpdateTreeKeys();
}

void MainWindow::UpdateTreeKeys()
{
    if (folder_panel_ == nullptr) {
        return;
    }
    // The current mode's only: the same key on two actions of a widget
    // triggers neither (Qt: ambiguous). The panel's find field takes them
    // too, which only edits text.
    for (QAction* action : std::as_const(tree_keys_)) {
        folder_panel_->removeAction(action);
    }
    tree_keys_.clear();
    for (const KeyAction kind : {KeyAction::ZoomIn, KeyAction::ZoomOut, KeyAction::NextFolder,
                                 KeyAction::PreviousFolder}) {
        QAction* action = IsPreviewMode()   ? preview_->GetAction(kind)
                          : IsReadingMode() ? reading_->GetAction(kind)
                                            : thumbnails_->GetAction(kind);
        if (action != nullptr) {
            folder_panel_->addAction(action);
            tree_keys_ << action;
        }
    }
}

void MainWindow::SetLayoutBar(LayoutBar bar, BarMode mode)
{
    settings_.SetBarMode(bar, mode);
    ScheduleSave();
    // As when the settings are applied: as set now, none floating.
    UnfloatControlBars();
    UpdateControlBars();
    UpdateLayoutMenu();
}

void MainWindow::FocusLocationField()
{
    // The auto-hidden top bar floats with it, while the field has the keys
    // (IsControlBarInUse()); hidden once it has not, the mouse still, as with
    // Alt.
    SetFloating(top_bar_, true);
    if (top_bar_.floating) {
        top_bar_.hide_timer.start();
    }
    location_->setFocus(Qt::ShortcutFocusReason);
    location_->selectAll();  // when it has the keys already
}

void MainWindow::UpdateLayoutMenu()
{
    layout_top_bar_->setChecked(settings_.GetBarMode(LayoutBar::Top) == BarMode::Shown);
    layout_bottom_bar_->setChecked(settings_.GetBarMode(LayoutBar::Bottom) == BarMode::Shown);
    layout_left_bar_->setChecked(settings_.GetBarMode(LayoutBar::Left) == BarMode::Shown);
}

void MainWindow::ApplyPreviewSettings()
{
    preview_->SetCustomScale(settings_.GetPreviewCustomScale());  // before the mode
    if (preview_->GetDisplayMode() != settings_.GetPreviewDisplayMode()) {
        preview_->SetDisplayMode(settings_.GetPreviewDisplayMode());
    }
    preview_->SetShrinkOnly(settings_.GetShrinkOnly());  // M27
    preview_->SetPageBackground(settings_.GetPageBackground());
    preview_->SetAutoRotation(settings_.GetAutoRotation());
    preview_->SetInterpolation(settings_.GetPreviewInterpolation());
    preview_->SetAnimationAutoplay(settings_.GetPreviewAnimationAutoplay());
    preview_->SetAnimationLoop(settings_.GetPreviewAnimationLoop());
    preview_->SetAnimationSpeed(settings_.GetPreviewAnimationSpeed());
    preview_->SetAnimationFramesAtOnce(AnimationPlayer::FramesAtOnceFor(
        settings_.GetPreviewAnimationFramesAtOnce(), QThread::idealThreadCount(),
        scheduler_->GetThreadCount(TaskScheduler::Lane::Decode)));
    preview_->SetAnimationStopWhenTooSlow(settings_.GetPreviewAnimationStopWhenTooSlow());
    preview_->SetReadingDirection(settings_.GetReadingDirection());
    preview_->SetArrowKeyTurn(settings_.GetArrowKeyTurn());  // M26.5
    // docs/milestones/M13-double-page.md: the rules first, then on or off.
    preview_->SetPairingOptions(PairingOptions{
        .first_page_single = settings_.GetDoublePageFirstPageSingle(),
        .wide_page_single = settings_.GetDoublePageWidePageSingle(),
        .wide_page_percent = qRound(settings_.GetDoublePageWidePageRatio() * 100),  // M27
        .animation_single =
            settings_.GetPreviewAnimationDoublePage() == DoublePageAnimation::Single});
    preview_->SetAnimationDoublePage(settings_.GetPreviewAnimationDoublePage());
    preview_->SetDoublePage(settings_.GetDoublePage());
    preview_->SetAtLastPage(settings_.GetAtLastPage());
    preview_->SetPreviousFolderPage(settings_.GetPreviousFolderPage());  // M27-01
    preview_->SetWheelZooms(settings_.GetPreviewWheelZooms());
    preview_->SetClickLayout(settings_.GetPreviewClickLayout());
    preview_->SetRightButtonOpensMenu(
        !settings_.GetMouseAction(KeyContext::PreviewMode, MouseInput::RightClick).has_value());
}

void MainWindow::ApplyReadingSettings()
{
    reading_->SetRightButtonOpensMenu(
        !settings_.GetMouseAction(KeyContext::ReadingMode, MouseInput::RightClick).has_value());
    reading_->SetWidthPercent(settings_.GetReadingWidthPercent());
    reading_->SetOriginalSize(settings_.GetReadingOriginalSize());
    reading_->SetShrinkOnly(settings_.GetShrinkOnly());          // M27, the preview mode's
    reading_->SetPageBackground(settings_.GetPageBackground());  // M27, the same
    reading_->SetMaxWidth(settings_.GetReadingMaxWidth());
    reading_->SetPageGap(settings_.GetReadingPageGap());
    reading_->SetSmoothScrolling(settings_.GetReadingSmoothScrolling());
    reading_->SetInterpolation(settings_.GetPreviewInterpolation());
    reading_->SetPreloadPages(settings_.GetPreloadPages());
    reading_->SetAtLastPage(settings_.GetAtLastPage());
    reading_->SetPreviousFolderPage(settings_.GetPreviousFolderPage());  // M27-01, the same
    // The animations play as the preview mode's (M16.5, 閱讀模式的動畫).
    reading_->SetAnimationAutoplay(settings_.GetPreviewAnimationAutoplay());
    reading_->SetAnimationLoop(settings_.GetPreviewAnimationLoop());
    reading_->SetAnimationSpeed(settings_.GetPreviewAnimationSpeed());
    reading_->SetAnimationFramesAtOnce(AnimationPlayer::FramesAtOnceFor(
        settings_.GetPreviewAnimationFramesAtOnce(), QThread::idealThreadCount(),
        scheduler_->GetThreadCount(TaskScheduler::Lane::Decode)));
    reading_->SetAnimationStopWhenTooSlow(settings_.GetPreviewAnimationStopWhenTooSlow());
    if (IsReadingMode()) {
        UpdateReadingStatus();  // the page width, changed in the settings
    }
}

void MainWindow::ReportPageError(const LoadError& error)
{
    if (!reported_pages_.contains(error.path)) {
        reported_pages_.insert(error.path);
        errors_.Report(error);
    }
}

bool MainWindow::IsAutoHidden(const ControlBar& bar) const
{
    // The preview and the reading modes' (docs/milestones/M28-layout.md,
    // 設計重點 1, 3); the thumbnail mode shows them always (M28-01), the
    // left one too (docs/milestones/M28.5-left-bar.md, 設計重點 2.2).
    if (!IsViewerMode()) {
        return false;
    }
    // In immersive mode, all of them (docs/milestones/M28.5-left-bar.md,
    // 設計重點 11.1).
    return immersive_ || settings_.GetBarMode(bar.which) == BarMode::AutoHide;
}

bool MainWindow::IsAtPlaceOf(const ControlBar& bar, QPoint pos) const
{
    // Where the bars are when shown, also while they are hidden.
    switch (bar.which) {
        case LayoutBar::Top:
            return pos.y() < GetTopBarHeight();
        case LayoutBar::Bottom: {
            // The page slider is the page modes' only.
            const int slider = IsViewerMode() ? page_slider_bar_->sizeHint().height() : 0;
            return pos.y() >= height() - slider - statusBar()->sizeHint().height();
        }
        case LayoutBar::Left:
            break;
    }
    // The icon bar's, also while it is hidden: the left edge of the views,
    // between the top and the bottom bars, over the page slider in the
    // modes of pages (docs/milestones/M28.5-left-bar.md, 設計重點 1.1,
    // M28.5-02); and its panel while it shows (設計重點 3.8).
    const bool at_edge =
        icon_bar_ != nullptr &&
        QRect(icon_bar_->mapTo(this, QPoint(0, 0)), icon_bar_->size()).contains(pos);
    const bool on_panel =
        folder_panel_ != nullptr && folder_panel_->isVisibleTo(this) &&
        QRect(folder_panel_->mapTo(this, QPoint(0, 0)), folder_panel_->size()).contains(pos);
    return at_edge || on_panel;
}

int MainWindow::GetTopBarHeight() const
{
    // On macOS the menu bar is at the top of the screen.
    const int menu_bar = menuBar()->isNativeMenuBar() ? 0 : menuBar()->sizeHint().height();
    const int bookmarks = bookmarks_toolbar_ != nullptr && show_bookmarks_bar_->isChecked()
                              ? bookmarks_toolbar_->sizeHint().height()
                              : 0;
    return menu_bar + toolbar_->sizeHint().height() + bookmarks;
}

void MainWindow::UpdateControlBars()
{
    const bool top = !IsAutoHidden(top_bar_) || top_bar_.floating;
    const bool bottom = !IsAutoHidden(bottom_bar_) || bottom_bar_.floating;
    const bool floating = top_bar_.floating || bottom_bar_.floating;
    // The page's place is kept before floating bars take room from it, and
    // given up once they gave the room back (laid out at once for that); in
    // the reading mode, the pages' (M14).
    if (floating) {
        if (IsReadingMode()) {
            reading_->KeepPagePlace(true);
        } else {
            preview_->KeepPagePlace(true);
        }
    }
    if (!menuBar()->isNativeMenuBar()) {
        menuBar()->setVisible(top);
    }
    toolbar_->setVisible(top);
    if (bookmarks_toolbar_ != nullptr) {  // made after the toolbar
        bookmarks_toolbar_->setVisible(top && show_bookmarks_bar_->isChecked());
    }
    page_slider_bar_->setVisible(IsViewerMode() && bottom);
    statusBar()->setVisible(bottom);
    UpdateLeftBar();
    if (!floating) {
        layout()->activate();
        preview_->KeepPagePlace(false);
        reading_->KeepPagePlace(false);
    }
}

void MainWindow::UnfloatControlBars()
{
    for (ControlBar* bar : AllControlBars()) {
        SetFloating(*bar, false);
    }
}

void MainWindow::CreateLeftBar()
{
    QWidget* central = centralWidget();
    // The folder tree's panel (docs/milestones/M28.5-left-bar.md, 設計重點 3,
    // 8): the folders beside after its title, the tree's buttons at the
    // right, then the pin; the shadow beside it while it floats.
    panel_shadow_ = new PanelShadow(central);
    panel_shadow_->hide();
    folder_panel_ = new SidePanel(tr("Folders"), central);
    folder_panel_->hide();
    // The tree (設計重點 4～7): this computer's roots, the drives named by
    // their labels once read (Windows).
    folder_tree_ = new FolderTreeView;
    folder_panel_->SetContent(folder_tree_);
    // Its find bar under the title (docs/milestones/M29.5-tree-jump-redo.md,
    // 設計重點 2): opened with the thumbnails' Search keys (Ctrl+F) while the
    // keys are in the panel, its tree or the bar.
    tree_find_bar_ = new TreeFindBar;
    folder_panel_->SetFindBar(tree_find_bar_);
    tree_find_action_ =
        shortcuts_.CreateAction(KeyContext::ThumbnailMode, KeyAction::Search, folder_panel_);
    tree_find_action_->setObjectName(QStringLiteral("action_folder_tree_find"));
    folder_panel_->addAction(tree_find_action_);
    connect(tree_find_action_, &QAction::triggered, this, &MainWindow::OpenTreeFind);
    connect(tree_find_bar_, &TreeFindBar::TextChanged, this, [this] { FindInTree(true, true); });
    connect(tree_find_bar_, &TreeFindBar::NextRequested, this, [this] { FindInTree(true, false); });
    connect(tree_find_bar_, &TreeFindBar::PreviousRequested, this,
            [this] { FindInTree(false, false); });
    connect(tree_find_bar_, &TreeFindBar::CloseRequested, this, &MainWindow::CloseTreeFind);
    // A count longer than the bar keeps room for (M31.5, R3-U42): the panel as
    // wide as the bar needs (SidePanel::GetMinimumWidth()).
    connect(tree_find_bar_, &TreeFindBar::MinimumWidthChanged, this, [this] { UpdateLeftBar(); });
    // Its count and the parts matched follow the rows seen (M29.5-03).
    connect(folder_tree_, &FolderTreeView::FindRowsChanged, this, &MainWindow::UpdateTreeFind);
    // The texts found, kept in its own history (M29.5-07).
    tree_find_bar_->SetHistory(tree_find_history_.GetEntries());
    connect(tree_find_bar_, &TreeFindBar::TextUsed, &tree_find_history_, &SearchHistory::Add);
    connect(&tree_find_history_, &SearchHistory::Changed, this,
            [this] { tree_find_bar_->SetHistory(tree_find_history_.GetEntries()); });
    tree_roots_ = &FolderTreeModel::SystemRoots;
#ifdef Q_OS_WIN
    MakeFolderTreeModel(tree_roots_(), &FolderTreeModel::ReadVolumeLabel);
#else
    MakeFolderTreeModel(tree_roots_());
#endif
    connect(folder_tree_, &FolderTreeView::OpenRequested, this, &MainWindow::OpenFromTree);
    connect(folder_tree_, &FolderTreeView::DeleteRequested, this, &MainWindow::DeleteFromTree);
    connect(folder_tree_, &FolderTreeView::RenameRequested, this, &MainWindow::RenameInTree);
    // The thumbnails' items dragged onto its folders (設計重點 9.4～9.6): the
    // bar's drag goes on there too, moved as onto the thumbnails' folders;
    // not while another file operation runs; the folder listed again.
    bookmark_bar_->AddDropTarget(folder_tree_);
    connect(folder_tree_, &FolderTreeView::MoveRequested, file_actions_.get(),
            &FileActions::MoveInto);
    connect(folder_tree_, &FolderTreeView::MoveRefused, this, &MainWindow::OnMoveRefused);
    connect(folder_tree_, &FolderTreeView::DragRequested, this, &MainWindow::StartTreeDrag);
    connect(file_actions_.get(), &FileActions::BusyChanged, folder_tree_,
            [this](bool busy) { folder_tree_->SetMoveEnabled(!busy); });
    connect(folder_tree_, &QWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        const std::unique_ptr<QMenu> menu(CreateFolderTreeMenu(folder_tree_->indexAt(pos)));
        if (menu) {
            menu->exec(folder_tree_->viewport()->mapToGlobal(pos));
        }
    });
    // The tree's (設計重點 8.4, 8.5): down to the location again, after
    // scrolling, collapsing or moving elsewhere with the keys; only the roots
    // left, until the location changes or is revealed again. In its menu
    // (M28.5-16; on the title bar before), the first also by clicking the
    // title (the location's name).
    locate_ = new QAction(tr("Reveal Current &Location"), this);
    locate_->setObjectName(QStringLiteral("actionLocate"));
    locate_->setEnabled(false);  // a location opened (UpdateNavigationActions())
    connect(locate_, &QAction::triggered, this, &MainWindow::RevealLocationInTree);
    connect(folder_panel_, &SidePanel::TitleClicked, this, &MainWindow::RevealLocationInTree);
    collapse_all_ = new QAction(tr("&Collapse All"), this);
    collapse_all_->setObjectName(QStringLiteral("actionCollapseAll"));
    connect(collapse_all_, &QAction::triggered, folder_tree_, &QTreeView::collapseAll);
    // Pinned, remembered with the panel open (設計重點 3.2, 3.9).
    QAction* pin = folder_panel_->GetPinAction();
    pin->setChecked(settings_.GetLeftPanelPinned());
    connect(pin, &QAction::toggled, this, [this](bool pinned) {
        settings_.SetLeftPanelPinned(pinned);
        settings_.SetOpenLeftPanel(pinned ? open_panel_ : LeftPanel::None);
        ScheduleSave();
        UpdateLeftBar();
    });
    // Its width as dragged, remembered once let go (設計重點 3.5).
    panel_width_ = settings_.GetLeftPanelWidth();
    connect(folder_panel_, &SidePanel::WidthDragged, this, [this](int width) {
        panel_width_ = std::max(width, 1);  // 0 would be "by the font"
        UpdateLeftBar();
    });
    connect(folder_panel_, &SidePanel::WidthDragFinished, this, [this] {
        panel_width_ = GetPanelWidth();  // as it shows
        settings_.SetLeftPanelWidth(panel_width_);
        ScheduleSave();
    });

    icon_bar_ = new IconBar(central);
    QToolButton* tree_button = icon_bar_->AddButton(folder_tree_action_);
    // Clicked, the keys stay where they are; from the keys or the menu, they
    // go to the panel (設計重點 3.10). The button triggers its action before
    // it says it was released.
    connect(tree_button, &QToolButton::pressed, this, [this] { icon_clicked_ = true; });
    connect(tree_button, &QToolButton::released, this, [this] { icon_clicked_ = false; });
    connect(folder_tree_action_, &QAction::triggered, this, [this](bool open) {
        const bool clicked = std::exchange(icon_clicked_, false);
        SetOpenPanel(open ? LeftPanel::FolderTree : LeftPanel::None, !clicked);
    });
    // Over the page and the page slider's bar, the icon bar over its panel;
    // under the slider's thumbnails, which show over everything while it is
    // dragged.
    panel_shadow_->raise();
    folder_panel_->raise();
    icon_bar_->raise();
    slider_thumbnails_->raise();
    UpdateIconSizes();
    UpdateToolBarTips();
    // Pinned and open when the program was closed: open again.
    if (settings_.GetLeftPanelPinned() && settings_.GetOpenLeftPanel() == LeftPanel::FolderTree) {
        SetOpenPanel(LeftPanel::FolderTree);
    } else {
        UpdateLeftBar();
    }
}

void MainWindow::UpdateLeftBar()
{
    if (icon_bar_ == nullptr) {
        return;  // made after the other bars
    }
    // The icon bar shown always (the thumbnail mode; the layout's 固定顯示):
    // beside the views, in the left margin of their room. Auto-hidden:
    // over the views while it floats, the page where it was
    // (docs/milestones/M28.5-left-bar.md, 設計重點 2.3).
    const bool auto_hidden = IsAutoHidden(left_bar_);
    const bool bar_shown = !auto_hidden || left_bar_.floating;
    const bool pinned = settings_.GetLeftPanelPinned();
    // A panel not pinned goes with its bar: closed (設計重點 3.3); a pinned
    // one shows again with it.
    if (open_panel_ != LeftPanel::None && !bar_shown && !pinned) {
        SetOpenPanel(LeftPanel::None);
        return;
    }
    const bool panel_shown = open_panel_ != LeftPanel::None && bar_shown;
    // Pinned beside a bar shown always, the panel takes the content's room;
    // otherwise it floats over the content, a shadow beside it (設計重點 3.3,
    // 3.6).
    const bool beside = panel_shown && pinned && !auto_hidden;
    const int bar_width = icon_bar_->sizeHint().width();
    const int panel_width = GetPanelWidth();
    // The views' room only: the page slider under the left bar, as wide as
    // the window as the status bar is (設計重點 1.1, M28.5-02).
    const int margin = (auto_hidden ? 0 : bar_width) + (beside ? panel_width : 0);
    if (views_room_->contentsMargins().left() != margin) {
        views_room_->setContentsMargins(margin, 0, 0, 0);
    }
    // As high as the views, laid out first: the page slider may have been
    // shown or hidden just now.
    centralWidget()->layout()->activate();
    const int height = views_->height();
    icon_bar_->setGeometry(0, 0, bar_width, height);
    icon_bar_->setVisible(bar_shown);
    folder_panel_->setGeometry(bar_width, 0, panel_width, height);
    const bool newly_shown = panel_shown && !folder_panel_->isVisibleTo(this);
    folder_panel_->setVisible(panel_shown);
    panel_shadow_->setGeometry(bar_width + panel_width, 0, PanelShadow::kWidth, height);
    panel_shadow_->SetColor(QColor(0, 0, 0, CurrentTheme().dark ? 160 : 80));
    panel_shadow_->setVisible(panel_shown && !beside);
    // The loading indicator, at the content's bottom left, beside a panel
    // floating over it; the toasts leave it its corner.
    const int covered = panel_shown && !beside ? (auto_hidden ? bar_width : 0) + panel_width : 0;
    loading_->SetLeftInset(covered);
    toasts_->SetLeftRoom(covered + LoadingIndicator::kSize + LoadingIndicator::kMargin);
    // Shown, the tree shows where the location is (設計重點 5.6, 6.1): it
    // lists nothing while hidden. Drawn once there, not the levels on the
    // way to it first (設計重點 5.7, M28.5-11); none open yet, once at the
    // one opened next, unless the tree is seen meanwhile (M28.5-14).
    if (newly_shown) {
        folder_tree_->HoldPaintAtNextReveal();
        RevealLocationInTree();
    }
}

void MainWindow::MakeFolderTreeModel(QList<FolderTreeModel::Root> roots,
                                     FolderTreeModel::LabelReader read_label)
{
    FolderTreeModel* before = folder_model_;
    folder_model_ = new FolderTreeModel(vfs_, std::move(roots), std::move(read_label), this);
    folder_model_->SetSortOptions(navigator_.GetSortOptions());
    folder_tree_->setModel(folder_model_);
    // Its names edited (設計重點 9.2): renamed as the thumbnails' are. Not
    // the location or a folder holding it, which it may have become while
    // the name was edited (gone back with Alt+←, M28.5-18).
    connect(folder_model_, &FolderTreeModel::RenameRequested, this,
            [this](const VfsPath& path, const QString& old_name, const QString& name) {
                if (HoldsLocation(path)) {
                    ShowToast(
                        tr("Cannot rename: this is the current location or one of its "
                           "parent folders"));
                    return;
                }
                file_actions_->Rename(path, old_name, name);
            });
    // A folder made there, listed: its name edited.
    connect(folder_model_, &FolderTreeModel::Listed, this, [this] {
        if (!edit_when_listed_) {
            return;
        }
        const QModelIndex made = folder_model_->IndexOf(*edit_when_listed_);
        if (made.isValid()) {
            edit_when_listed_.reset();
            folder_tree_->setCurrentIndex(made);
            folder_tree_->scrollTo(made);
            folder_tree_->edit(made);
        }
    });
    delete before;  // waits for its listings
    UpdateFolderTree();
}

void MainWindow::SetFolderTreeRoots(QList<FolderTreeModel::Root> roots)
{
    SetFolderTreeRootsSource([roots] { return roots; });
}

void MainWindow::SetFolderTreeRootsSource(std::function<QList<FolderTreeModel::Root>()> source)
{
    tree_roots_ = std::move(source);
    MakeFolderTreeModel(tree_roots_());
}

void MainWindow::RefreshTreeRoots()
{
    folder_model_->UpdateRoots(tree_roots_());
}

#ifdef Q_OS_WIN
bool MainWindow::nativeEvent(const QByteArray& type, void* message, qintptr* result)
{
    if (type == "windows_generic_MSG") {
        const auto* msg = static_cast<const MSG*>(message);
        // A volume came or went (a USB disk, a card): once the system has it.
        constexpr WPARAM kArrived = 0x8000;  // DBT_DEVICEARRIVAL
        constexpr WPARAM kRemoved = 0x8004;  // DBT_DEVICEREMOVECOMPLETE
        if (msg->message == WM_DEVICECHANGE &&
            (msg->wParam == kArrived || msg->wParam == kRemoved)) {
            QMetaObject::invokeMethod(this, &MainWindow::RefreshTreeRoots, Qt::QueuedConnection);
        }
    }
    return QMainWindow::nativeEvent(type, message, result);
}
#endif

void MainWindow::UpdateFolderTree()
{
    // The share of a location on the network (//server/share/...): the
    // tree's last root while the location is in it (設計重點 4.1).
    const VfsPath location = navigator_.GetLocation();
    std::optional<VfsPath> share;
    if (location.host.startsWith(QLatin1String("//"))) {
        const QStringList parts = location.host.mid(2).split(u'/');
        if (parts.size() >= 2) {
            share = VfsPath{QStringLiteral("//%1/%2").arg(parts[0], parts[1]), QString()};
        }
    }
    folder_model_->SetNetworkRoot(share);
    // On a drive the tree does not have (connected since): the drives read
    // again (docs/milestones/M31-bug-fixes.md).
    if (!location.host.isEmpty() && !share && !folder_model_->HasRootFor(location)) {
        RefreshTreeRoots();
    }
    // Its name the title, the whole path in the tooltip (設計重點 8.1,
    // M28.5-12), then what a click on it does (M28.5-16); none open, the
    // panel's own.
    folder_panel_->SetTitle(FolderTreeModel::TitleOf(location),
                            location.host.isEmpty() ? QString()
                                                    : location.ToDisplayString() + u'\n' +
                                                          tr("Click to reveal it in the tree"));
    if (folder_panel_->isVisibleTo(this)) {
        RevealLocationInTree();
    }
}

void MainWindow::RevealLocationInTree()
{
    const VfsPath location = navigator_.GetLocation();
    if (!location.host.isEmpty()) {
        folder_tree_->Reveal(location);
    }
}

QMenu* MainWindow::CreateFolderTreeMenu(const QModelIndex& index)
{
    const std::optional<VfsNode> item = folder_model_->ItemOf(index);
    // Its empty space (or a level still loading): the tree's own only
    // (M28.5-16).
    if (!item) {
        auto* menu = new QMenu(this);
        menu->setObjectName(QStringLiteral("menuFolderTree"));
        menu->addActions({locate_, collapse_all_});
        return menu;
    }
    // 圖 7: as the thumbnails' menu has them, by their names (the deletion
    // as set); a drive, the location and the folders holding it (M28.5-18)
    // not renamed or deleted, nothing made in an archive, none of them
    // while another file operation runs.
    const QPersistentModelIndex persistent(index);
    const bool root = folder_model_->IsRoot(index);
    const bool busy = file_actions_->IsBusy();
    const bool kept = root || busy || HoldsLocation(item->path);
    auto* menu = new QMenu(this);
    menu->setObjectName(QStringLiteral("menuFolderTree"));
    const auto add = [this, menu](const QString& text, const char* name, bool enabled,
                                  std::function<void()> act) {
        QAction* action = menu->addAction(text);
        action->setObjectName(QLatin1String(name));
        action->setEnabled(enabled);
        connect(action, &QAction::triggered, this, std::move(act));
        return action;
    };
    add(thumbnails_->GetAction(KeyAction::OpenSelected)->text(), "actionTreeOpen", true,
        [this, persistent] { OpenFromTree(persistent, true); });
    add(file_actions_->GetAction(KeyAction::ShowInExplorer)->text(), "actionTreeShowInExplorer",
        true, [this, path = item->path] { file_actions_->ShowItemInFileManager(path); });
    // In four groups since M32.5 (docs/milestones/
    // M32.5-interface-structure.md, 工作項目 3): opening; what makes something
    // new; renaming and deleting; the tree's own.
    menu->addSeparator();
    add(file_actions_->GetAction(KeyAction::NewFolder)->text(), "actionTreeNewFolder",
        item->kind != NodeKind::Archive && !busy,
        [this, persistent] { NewFolderInTree(persistent); });
    // As the star says it (UpdateBookmarkStar()); the bubble where the menu
    // was, once it is gone.
    const bool bookmarked = bookmarks_.FindBookmark(item->path, std::nullopt) != nullptr;
    const BookmarkTarget target{item->path, std::nullopt, item->name};
    add(bookmarked ? tr("Edit Boo&kmark…") : tr("&Add Bookmark…"), "actionTreeBookmark", true,
        [this, target, menu] { Bookmark(target, menu->pos()); });
    menu->addSeparator();
    add(file_actions_->GetAction(KeyAction::Rename)->text(), "actionTreeRename", !kept,
        [this, persistent] { RenameInTree(persistent); });
    add(file_actions_->GetAction(KeyAction::MoveToTrash)->text(), "actionTreeDelete", !kept,
        [this, persistent] { DeleteFromTree(persistent); });
    menu->addSeparator();
    add(refresh_->text(), "actionTreeRefresh", true, [this, path = item->path] {
        if (IsSameLocation(path, VfsPath{navigator_.GetLocation().host, QString()})) {
            refresh_->trigger();  // the thumbnails' level
        } else {
            folder_model_->RefreshItem(path);
        }
    });
    // The tree's own last (M28.5-16), with refreshing since M32.5.
    menu->addActions({locate_, collapse_all_});
    return menu;
}

void MainWindow::DeleteFromTree(const QModelIndex& index)
{
    const std::optional<VfsNode> item = folder_model_->ItemOf(index);
    if (!item || folder_model_->IsRoot(index) || file_actions_->IsBusy()) {
        return;
    }
    // Not the location or a folder holding it (M28.5-18; before it, the
    // location left first, 待確認問題 11 的 B): Delete pressed there, why.
    if (HoldsLocation(item->path)) {
        ShowToast(tr("Cannot delete: this is the current location or one of its parent folders"));
        return;
    }
    file_actions_->DeleteItem(*item);
}

void MainWindow::RenameInTree(const QModelIndex& index)
{
    const std::optional<VfsNode> item = folder_model_->ItemOf(index);
    if (!item || !index.flags().testFlag(Qt::ItemIsEditable)) {
        return;  // a drive
    }
    // As DeleteFromTree() (M28.5-18): F2 pressed there, why.
    if (HoldsLocation(item->path)) {
        ShowToast(tr("Cannot rename: this is the current location or one of its parent folders"));
        return;
    }
    folder_tree_->setCurrentIndex(index);
    folder_tree_->edit(index);
}

void MainWindow::OpenTreeFind()
{
    tree_find_bar_->Open();
    UpdateLeftBar();  // as wide as the bar needs (SidePanel::GetMinimumWidth())
}

void MainWindow::FindInTree(bool forward, bool from_current)
{
    const NameFilter filter(tree_find_bar_->GetText());
    if (filter.IsEmpty()) {
        tree_find_bar_->SetNoMatch(false);  // nothing looked for
        UpdateTreeFind();
        return;
    }
    const FolderTreeView::Found found = folder_tree_->Find(filter, forward, from_current);
    // None: the field framed, the selection where it was (設計重點 2.5).
    tree_find_bar_->SetNoMatch(!found.index.isValid());
    if (!found.index.isValid()) {
        UpdateTreeFind();
        return;
    }
    folder_tree_->setCurrentIndex(found.index);
    UpdateTreeFind();
    // Gone on from the other end (設計重點 2.3): with Enter, F3 or the
    // arrows, not as it is typed (R3-U41, M31.5).
    if (found.wrapped && !from_current) {
        ShowToast(forward ? tr("Reached the last folder, found from the top again")
                          : tr("Reached the first folder, found from the bottom again"));
    }
}

void MainWindow::UpdateTreeFind()
{
    // What the bar looks for while it is open: the parts of the names seen
    // that it matches, and how many there are (docs/milestones/
    // M29.5-tree-jump-redo.md, M29.5-03).
    const NameFilter filter(tree_find_bar_->IsOpen() ? tree_find_bar_->GetText() : QString());
    folder_tree_->SetFindHighlight(filter);
    if (!filter.IsEmpty()) {
        const FolderTreeView::FindCount count = folder_tree_->CountMatches(filter);
        tree_find_bar_->SetCount(count.current, count.total);
        // As the tree changes too (expanded, listed again): framed as the
        // count says (docs/milestones/M31-bug-fixes.md).
        tree_find_bar_->SetNoMatch(count.total == 0);
    }
}

void MainWindow::CloseTreeFind()
{
    const bool keys_in_it = tree_find_bar_->isAncestorOf(QApplication::focusWidget());
    tree_find_bar_->Close();
    UpdateTreeFind();
    UpdateLeftBar();  // as wide as it was
    // The keys back in the tree, the folder found selected: Enter opens it.
    if (keys_in_it) {
        folder_tree_->setFocus(Qt::OtherFocusReason);
    }
}

bool MainWindow::HoldsLocation(const VfsPath& path) const
{
    // A folder or an archive of the file system: the location's file, or a
    // folder above it.
    return path.inner.isEmpty() && IsAtOrIn(navigator_.GetLocation(), path.host);
}

void MainWindow::NewFolderInTree(const QModelIndex& index)
{
    const std::optional<VfsPath> folder = folder_model_->PathOf(index);
    if (!folder) {
        return;
    }
    const std::optional<VfsPath> made = file_actions_->NewFolderIn(*folder);
    if (!made) {
        return;
    }
    // Listed with it (the location's by the thumbnails), its name edited.
    edit_when_listed_ = made;
    if (folder_model_->IsListed(index)) {
        folder_model_->RefreshItem(*folder);
    } else if (folder_model_->canFetchMore(index)) {
        folder_model_->fetchMore(index);
    }
    folder_tree_->expand(index);
}

void MainWindow::OnPathMoved(const QString& from, const QString& to)
{
    // Copies: what they refer to may be renamed here.
    const QString old_path = from;
    const QString new_path = to;
    // The views' pages and the navigator's location renamed with it: the
    // location in it listed again by its new name (LocationRenamed()).
    // The folder tree first: revealing the location by its new name finds it.
    folder_model_->RenamePaths(old_path, new_path);
    // What was read and bookmarked by the new name (docs/milestones/
    // M31-bug-fixes.md).
    history_.RenamePaths(old_path, new_path);
    bookmarks_.RenamePaths(old_path, new_path);
    preview_->RenamePaths(old_path, new_path);
    reading_->RenamePaths(old_path, new_path);
    navigator_.RenamePaths(old_path, new_path);
    // What a search of the subfolders found follows (設計重點 2.7), its
    // selection too.
    thumbnails_->RenamePaths(old_path, new_path);
    if (const std::optional<VfsPath> folder = VfsPath{new_path, QString()}.GetParent()) {
        subfolder_search_.Relist({folder->host});
        // An image renamed cover, or from it (M29-01).
        folder_images_check_.Recheck({folder->host});
    }
}

void MainWindow::OnLocationRenamed()
{
    const VfsPath location = navigator_.GetLocation();
    archives_.SetReading(location.host);
    setWindowTitle(QStringLiteral("%1 - Tsuzuku").arg(location.GetName()));
    location_->setModified(false);
    UpdateLocationField();
    UpdateBookmarkStar();
    folder_model_->SetLocation(location);  // its items the thumbnails' once listed again
    UpdateFolderTree();
}

void MainWindow::OpenFromTree(const QModelIndex& index, bool by_mouse)
{
    const std::optional<VfsPath> path = folder_model_->PathOf(index);
    // The location's own item (its archive, in one): nothing, the page
    // where it is (設計重點 7.4).
    if (path && !IsSameLocation(*path, VfsPath{navigator_.GetLocation().host, QString()})) {
        navigator_.Navigate(*path);
        if (!IsViewerMode()) {
            // As a folder of the thumbnails opened: its first image in the
            // mode set (待確認問題 4 的 B), after OnLocationChanged().
            opening_folder_ = true;
        }
    }
    if (by_mouse) {
        FocusView();
    }
}

void MainWindow::SetOpenPanel(LeftPanel panel, bool focus)
{
    const bool focus_in_it = folder_panel_->isAncestorOf(QApplication::focusWidget());
    open_panel_ = panel;
    // Its find bar closes with it.
    if (panel == LeftPanel::None) {
        tree_find_bar_->Close();
        UpdateTreeFind();
    }
    folder_tree_action_->setChecked(panel == LeftPanel::FolderTree);
    if (settings_.GetLeftPanelPinned()) {
        settings_.SetOpenLeftPanel(panel);
        ScheduleSave();
    }
    // The bar auto-hidden: it floats with the panel, hidden after a while
    // unless it is used or the mouse is over it (設計重點 10.2).
    if (panel != LeftPanel::None && IsAutoHidden(left_bar_) && !left_bar_.floating) {
        SetFloating(left_bar_, true);
        left_bar_.hide_timer.start();
    }
    UpdateLeftBar();
    if (panel != LeftPanel::None && focus) {
        folder_panel_->GetContent()->setFocus(Qt::ShortcutFocusReason);
    } else if (panel == LeftPanel::None && focus_in_it) {
        FocusView();
    }
}

bool MainWindow::IsPanelClosingByItself() const
{
    return open_panel_ != LeftPanel::None && !settings_.GetLeftPanelPinned() &&
           folder_panel_ != nullptr && folder_panel_->isVisibleTo(this);
}

int MainWindow::GetPanelWidth() const
{
    const int least = folder_panel_->GetMinimumWidth();
    const int by_font = std::max(fontMetrics().horizontalAdvance(QString(15, QChar(0x4E00))),
                                 folder_panel_->GetTitleBarWidth());
    const int wanted = panel_width_ > 0 ? panel_width_ : by_font;
    return std::clamp(wanted, least, std::max(least, width() / 2));
}

void MainWindow::SetFloating(ControlBar& bar, bool floating)
{
    bar.show_timer.stop();
    bar.hide_timer.stop();
    bar.waiting = false;
    floating = floating && IsAutoHidden(bar);
    if (!floating) {
        bar.by_tab = false;
    }
    if (bar.floating == floating) {
        return;
    }
    bar.floating = floating;
    UpdateControlBars();
}

void MainWindow::ToggleControlBars()
{
    // The auto-hidden ones only, as in 1.3.0 (docs/milestones/M28-layout.md,
    // 設計重點 5.1; M28-04): shown over the page when none floats, else
    // hidden; those always shown stay as they are. The left one with them
    // (docs/milestones/M28.5-left-bar.md, 設計重點 2.3).
    const auto bars = AllControlBars();
    const bool show =
        std::none_of(bars.begin(), bars.end(), [](const ControlBar* bar) { return bar->floating; });
    for (ControlBar* bar : bars) {
        SetFloating(*bar, show);
        bar->by_tab = bar->floating;  // until Tab again (R2-U107, M31.5)
    }
}

bool MainWindow::IsAboutToFloat(LayoutBar which) const
{
    for (const ControlBar* bar : AllControlBars()) {
        if (bar->which == which) {
            return bar->show_timer.isActive();
        }
    }
    return false;
}

bool MainWindow::IsAboutToHide(LayoutBar which) const
{
    for (const ControlBar* bar : AllControlBars()) {
        if (bar->which == which) {
            return bar->hide_timer.isActive();
        }
    }
    return false;
}

bool MainWindow::IsCalledOutAt(const ControlBar& bar, QPoint pos) const
{
    // Over another bar shown there, that one's: the left one floating as
    // high as the window, say, its button at the top bar's place
    // (docs/milestones/M28.5-left-bar.md, 設計重點 2.5; M28.5-02).
    for (const ControlBar* other : AllControlBars()) {
        if (other != &bar && IsShown(*other) && IsAtPlaceOf(*other, pos)) {
            return false;
        }
    }
    // None shown there: the left edge's ends the top and the bottom ones'
    // (the menus at the top-left corner, the page slider's first page at
    // the bottom-left).
    return bar.which != LayoutBar::Left ||
           (!IsAtPlaceOf(top_bar_, pos) && !IsAtPlaceOf(bottom_bar_, pos));
}

void MainWindow::OnMouseOverWindow(std::optional<QPoint> pos)
{
    mouse_pos_ = pos;
    // None called out while a menu is open, the mouse over it or the menu
    // bar (docs/milestones/M28.5-left-bar.md, 設計重點 2.7), nor while a
    // scroll bar drawn over the content is dragged or under the mouse
    // (M30-06): the content would move, the bar with it, under the mouse.
    const bool held_back =
        QApplication::activePopupWidget() != nullptr || OverlayScrollBar::IsAnyInUse(this);
    for (ControlBar* bar : AllControlBars()) {
        if (!IsAutoHidden(*bar)) {
            continue;
        }
        if (pos && IsAtPlaceOf(*bar, *pos)) {
            bar->hide_timer.stop();
            bar->waiting = false;
            bar->by_tab = false;  // hidden once the mouse leaves it (R2-U107, M31.5)
            if (bar->floating) {
                continue;
            }
            if (held_back || !IsCalledOutAt(*bar, *pos)) {
                bar->show_timer.stop();
            } else if (!bar->show_timer.isActive()) {
                bar->show_timer.start();
            }
        } else {
            bar->show_timer.stop();
            if (bar->floating && !bar->waiting && !bar->by_tab && !bar->hide_timer.isActive()) {
                bar->hide_timer.start();
            }
        }
    }
}

bool MainWindow::IsPopupOfThisWindow(const QWidget* widget) const
{
    // A popup's parent is what it was opened from: the menu bar, a button,
    // the menu of a submenu.
    for (const QWidget* popup = widget->window();
         popup != nullptr && popup->windowType() == Qt::Popup;) {
        const QWidget* opener = popup->parentWidget();
        if (opener == nullptr) {
            return false;
        }
        if (opener->window() == this) {
            return true;
        }
        popup = opener->window();
    }
    return false;
}

void MainWindow::OnHideTimeout(ControlBar& bar)
{
    if (bar.by_tab) {
        return;  // until Tab again (R2-U107, M31.5)
    }
    // Not while it is used, or the mouse is back over it: later.
    if (IsInUse(bar) || (mouse_pos_ && IsAtPlaceOf(bar, *mouse_pos_))) {
        bar.hide_timer.start();
        return;
    }
    // While the left one floats, the floating ones stay together: the mouse
    // over another, or having left it a moment ago (its while going on),
    // this one waits, not timed again as the mouse moves elsewhere (the
    // whiles would hold each other up, code review); once the mouse left
    // them all, they hide together, the left one first, which the others
    // made shorter once each as they floated
    // (docs/milestones/M28.5-left-bar.md, 設計重點 2.6; M28.5-03, M28.5-07).
    // One in use keeps itself only (R2-U108, M31.5): it neither holds the
    // others nor hides with them.
    if (left_bar_.floating) {
        for (const ControlBar* other : AllControlBars()) {
            if (other != &bar && other->floating && !IsInUse(*other) &&
                (other->hide_timer.isActive() ||
                 (mouse_pos_ && IsAtPlaceOf(*other, *mouse_pos_)))) {
                bar.waiting = true;
                return;
            }
        }
        for (ControlBar* each : {&left_bar_, &top_bar_, &bottom_bar_}) {
            if (each == &bar || !IsInUse(*each)) {
                SetFloating(*each, false);
            }
        }
        return;
    }
    SetFloating(bar, false);
}

bool MainWindow::IsInUse(const ControlBar& bar) const
{
    if (QApplication::activePopupWidget() != nullptr || OverlayScrollBar::IsAnyInUse(this)) {
        return true;
    }
    const QWidget* focus = QApplication::focusWidget();
    switch (bar.which) {
        case LayoutBar::Top:
            return menuBar()->hasFocus() || location_->hasFocus();
        case LayoutBar::Bottom:
            return page_slider_->isSliderDown() || page_slider_->IsKeyboardActive() ||
                   zoom_input_active_;
        case LayoutBar::Left:
            return folder_panel_ != nullptr && folder_panel_->isAncestorOf(focus);
    }
    return false;
}

void MainWindow::OnAltKeys(QEvent::Type type, const QKeyEvent& key)
{
    // Each key comes here once for each widget it goes up through.
    if (key.key() == Qt::Key_Alt) {
        if (type == QEvent::ShortcutOverride && !key.isAutoRepeat()) {
            // The menu bar shown sees Alt itself; AltGr (Ctrl+Alt) types.
            alt_alone_ = IsAutoHidden(top_bar_) && !top_bar_.floating &&
                         (key.modifiers() & ~(Qt::AltModifier | Qt::KeypadModifier)) == 0;
        } else if (type == QEvent::KeyRelease && std::exchange(alt_alone_, false)) {
            FloatTopBarForMenus();
            // After the release, which the menu bar would take as its own.
            QTimer::singleShot(0, this, &MainWindow::EnterMenuBarByKeys);
        }
        return;
    }
    if (type == QEvent::KeyRelease) {
        return;
    }
    alt_alone_ = false;  // any other key, Shift too (Alt+Shift: the keyboard's language)
    if (type == QEvent::ShortcutOverride && (key.modifiers() & Qt::AltModifier) &&
        IsAutoHidden(top_bar_) && !top_bar_.floating && IsMenuLetter(key)) {
        FloatTopBarForMenus();  // before the menu bar's shortcut is looked for
    }
}

bool MainWindow::IsMenuLetter(const QKeyEvent& key) const
{
    if (menuBar()->isNativeMenuBar()) {
        return false;
    }
    const QKeySequence pressed(QKeyCombination(Qt::AltModifier, Qt::Key(key.key())));
    for (const QAction* menu : menuBar()->actions()) {
        if (menu->isVisible() && menu->isEnabled() &&
            QKeySequence::mnemonic(menu->text()) == pressed) {
            return true;
        }
    }
    return false;
}

void MainWindow::FloatTopBarForMenus()
{
    SetFloating(top_bar_, true);
    // Hidden again once the menus are left, though the mouse may not move
    // (OnHideTimeout() waits while they are used).
    if (top_bar_.floating) {
        top_bar_.hide_timer.start();
    }
}

void MainWindow::EnterMenuBarByKeys()
{
    if (menuBar()->isNativeMenuBar() || !menuBar()->isVisible() || menuBar()->hasFocus()) {
        return;
    }
    // Alt's own events report Alt the other way round (QKeyEvent::
    // modifiers()): this press says Alt, as the menu bar looks for.
    entering_menus_ = true;
    QKeyEvent press(QEvent::ShortcutOverride, Qt::Key_Alt, Qt::NoModifier);
    QCoreApplication::sendEvent(this, &press);
    QKeyEvent release(QEvent::KeyRelease, Qt::Key_Alt, Qt::AltModifier);
    QCoreApplication::sendEvent(this, &release);
    entering_menus_ = false;
}

bool MainWindow::ActsOnThePage(Qt::MouseButton button, const QWidget* under) const
{
    const QWidget* page = IsReadingMode()   ? static_cast<const QWidget*>(reading_)
                          : IsPreviewMode() ? static_cast<const QWidget*>(preview_)
                                            : nullptr;
    if (page == nullptr || under == nullptr || (under != page && !page->isAncestorOf(under))) {
        return false;
    }
    const KeyContext mode = IsReadingMode() ? KeyContext::ReadingMode : KeyContext::PreviewMode;
    switch (button) {
        case Qt::LeftButton:
            return true;  // turns the page, drags it
        case Qt::MiddleButton:
            return settings_.GetMouseAction(mode, MouseInput::MiddleClick).has_value();
        case Qt::RightButton:  // none: the page's menu
            return settings_.GetMouseAction(mode, MouseInput::RightClick).has_value();
        case Qt::BackButton:
            return settings_.GetMouseAction(mode, MouseInput::BackButton).has_value();
        case Qt::ForwardButton:
            return settings_.GetMouseAction(mode, MouseInput::ForwardButton).has_value();
        default:
            return false;
    }
}

void MainWindow::ShowToast(const QString& text, bool lasting)
{
    toasts_->Show(text, lasting ? ToastStack::Lifetime::UntilClicked : ToastStack::Lifetime::Timed);
}

void MainWindow::OnLocationChanged()
{
    // The pages being dragged over, or moved over by the keys, are gone; so
    // are the hints about the location left (M9.5-01), and that its search
    // stopped at the limit (M29-09).
    page_slider_->Cancel();
    toasts_->ClearHints();
    // Pages to show now (規劃時找到的 1): the preview and the reading modes on.
    const bool located = !navigator_.GetLocation().host.isEmpty();
    preview_mode_->setEnabled(located);
    reading_mode_->setEnabled(located);
    toasts_->Remove(ThumbnailPanel::LimitNotice());
    opening_last_location_ = false;
    opening_folder_ = false;
    continue_from_.reset();
    errors_.Clear();  // the errors are of the location left
    reported_pages_.clear();
    history_.SaveNow();  // the page last seen there
    HoldFirstPage();     // and the one first seen here
    history_jump_.reset();
    last_selected_.reset();
    UpdateErrorList();
    const VfsPath location = navigator_.GetLocation();
    // Another folder from the image opened from the results (the next one):
    // Esc goes to its thumbnails as usual.
    if (results_viewer_folder_ && !IsSameLocation(*results_viewer_folder_, location)) {
        results_viewer_folder_.reset();
    }
    // The archive it is in, if any, is the one being read: only it keeps its
    // decompressors (docs/milestones/M18.5-memory.md, 工作項目 4).
    archives_.SetReading(location.host);
    setWindowTitle(location.host.isEmpty()
                       ? QStringLiteral("Tsuzuku")
                       : QStringLiteral("%1 - Tsuzuku").arg(location.GetName()));
    // A path typed in the location field was for there: gone elsewhere
    // another way (the toolbar's buttons, a folder dropped), the field shows
    // where the window is (M14-10).
    location_->setModified(false);
    UpdateLocationField();
    item_counts_->clear();
    UpdateNavigationActions();
    folder_model_->SetLocation(location);  // its items the thumbnails' (M28.5)
    UpdateFolderTree();
}

void MainWindow::TellNamesNotUtf8()
{
    const VfsPath location = navigator_.GetLocation();
    const int count = navigator_.GetNamesNotUtf8();
    const bool told = location == names_not_utf8_location_ && count <= names_not_utf8_told_;
    if (count > 0 && !told) {
        ShowToast(count == 1 ? tr("An item here cannot be shown: its name is not UTF-8. The User "
                                  "Guide tells how to convert it.")
                             : tr("%1 items here cannot be shown: their names are not UTF-8. The "
                                  "User Guide tells how to convert them.")
                                   .arg(QString::number(count)));
    }
    names_not_utf8_location_ = location;
    names_not_utf8_told_ = count;
}

void MainWindow::OnItemsReady()
{
    // The folder tree's level of the location is what the thumbnails
    // listed (docs/milestones/M28.5-left-bar.md, 設計重點 5.5).
    folder_model_->SetListing(navigator_.GetLocation(), navigator_.GetItems(),
                              navigator_.GetError());
    // Listed again (refreshed, a file operation finished): the pages being
    // dragged over, or moved over by the keys, are others now.
    page_slider_->Cancel();
    if (opening_last_location_) {
        opening_last_location_ = false;
        if (const std::optional<VfsError> error = navigator_.GetError()) {
            qCInfo(lcUi).noquote() << "The last location cannot be opened:" << error->ToLogString();
            navigator_.Clear();  // the welcome screen
            // After the location changed, which takes the hints away.
            ShowToast(tr("The last location cannot be opened"));
            return;
        }
    }
    UpdateItemCounts();
    UpdateErrorList();  // the names that cannot be decoded, why it cannot be listed
    TellNamesNotUtf8();
    if (std::exchange(opening_folder_, false)) {
        if (const std::optional<ReadingHistory::Entry> entry =
                std::exchange(continue_from_, std::nullopt)) {
            ContinueReading(*entry);
        } else {
            ShowOpenedFolder();
        }
        if (!IsViewerMode() && !thumbnails_->IsFirstScreenPending()) {
            emit LoadingFinished();  // its first screen shown meanwhile
        }
    }
    if (IsViewerMode()) {
        // The count of the pages, also when the current page keeps its number
        // (a page deleted or put back at its place, M14-05). The panels were
        // listed first: they took the signal before the window.
        UpdatePreviewStatus();
    }
    FinishOpeningViewer();  // the page may have been shown before its folder was listed
    if (history_jump_) {
        ShowHistoryPage(*std::exchange(history_jump_, std::nullopt));
    }
    if (last_selected_) {
        // The item chosen as the program closed, by its name (M30).
        const QString name = *std::exchange(last_selected_, std::nullopt);
        for (const VfsNode& node : navigator_.GetItems()) {
            if (node.name == name) {
                thumbnails_->SelectItems(QList<VfsPath>{node.path});
                break;
            }
        }
    }
}

void MainWindow::OnSelectionChanged()
{
    UpdateImageInfo();  // the current item may be another
    selected_image_.reset();
    const ThumbnailPanel::SelectionSummary selected = thumbnails_->GetSelectionSummary();
    if (selected.count == 0) {
        selection_->clear();
        return;
    }
    const QLocale locale;
    if (selected.single == nullptr) {
        // How many, and how large the files are (a folder's size is unknown).
        selection_->setText(selected.has_files ? tr("%1 items selected, %2")
                                                     .arg(selected.count)
                                                     .arg(FileSizeText(selected.file_bytes, locale))
                                               : tr("%1 items selected").arg(selected.count));
        return;
    }
    const VfsNode& node = *selected.single;
    const QString modified = locale.toString(node.modified.toLocalTime(), QLocale::ShortFormat);
    if (node.kind == NodeKind::Folder) {
        selection_->setText(modified);
        return;
    }
    QString text = QStringLiteral("%1  ·  %2").arg(FileSizeText(node.size, locale), modified);
    if (node.kind == NodeKind::Image) {
        // Its size first, known once its thumbnail is made (docs/milestones/
        // M7-preview-mode.md, M7-04): until then, without it.
        selected_image_ = node.path;
        const Thumbnail* thumbnail = thumbnail_service_->Find(node, thumbnails_->GetThumbnailBox());
        if (thumbnail != nullptr && !thumbnail->image_size.isEmpty()) {
            text = QStringLiteral("%1 × %2  ·  %3")
                       .arg(thumbnail->image_size.width())
                       .arg(thumbnail->image_size.height())
                       .arg(text);
        }
    }
    selection_->setText(text);
}

void MainWindow::OnItemActivated(const VfsNode& node)
{
    switch (node.kind) {
        case NodeKind::Folder:
        case NodeKind::Archive: {
            // The book read last, its page marked on it (M10), not read to
            // the end: at that page once it is listed (docs/milestones/
            // M30-startup-history.md, M30-14). A copy: going there may change
            // the history.
            std::optional<ReadingHistory::Entry> read_last;
            if (const QList<ReadingHistory::Entry>& entries = history_.GetEntries();
                !entries.isEmpty() && !entries.first().finished &&
                IsSameLocation(entries.first().location, node.path)) {
                read_last = entries.first();
            }
            if (thumbnails_->IsFiltered()) {
                // One of a search's results (docs/milestones/
                // M29-search-covers-sort.md, M29-02): browsing them from
                // there, the search kept for coming back. Copies: the
                // thumbnails' node and results, which another location
                // replaces.
                const VfsPath result = node.path;
                const QList<VfsPath> results = thumbnails_->GetResultStops();
                const QString text = thumbnails_->GetFilterText().trimmed();
                const quint64 tag = thumbnails_->KeepSearchForBrowsing();
                navigator_.OpenResult(tag, text, results, result);
            } else {
                navigator_.Navigate(node.path);
            }
            opening_folder_ = true;  // opened (M14-07), after OnLocationChanged()
            continue_from_ = std::move(read_last);
            break;
        }
        case NodeKind::Image:
            EnterThumbnailImage(node.path, [this](const VfsPath& image) { EnterImage(image); });
            break;
        case NodeKind::Other:
            break;
    }
}

void MainWindow::EnterThumbnailImage(const VfsPath& path,
                                     const std::function<void(const VfsPath&)>& enter)
{
    // Copied: path may be the thumbnails', which another location replaces.
    const VfsPath image = path;
    if (const std::optional<VfsPath> folder = image.GetParent();
        folder && thumbnails_->IsShowingSubfolderResults() &&
        !IsSameLocation(*folder, navigator_.GetLocation())) {
        // A result in a subfolder (docs/milestones/M29-search-covers-sort.md,
        // 設計重點 2.8.2): the pages of its folder, as an image opened from
        // outside; the search kept for coming back. After the location
        // changed: OnLocationChanged() forgets it.
        navigator_.Navigate(*folder, image);
        enter(image);
        results_viewer_folder_ = *folder;
        return;
    }
    enter(image);
}

void MainWindow::LeaveViewerBack()
{
    if (!IsViewerMode()) {
        return;  // the thumbnail mode's 1, as LeaveViewer()
    }
    const bool to_results = results_viewer_folder_ &&
                            IsSameLocation(*results_viewer_folder_, navigator_.GetLocation()) &&
                            navigator_.CanGoBack();
    LeaveViewer();
    if (to_results) {
        navigator_.GoBack();  // the results shown again, the image selected
    }
}

void MainWindow::UpdateResultsBrowsing()
{
    const bool browsing = navigator_.IsBrowsingResults();
    if (browsing) {
        results_tag_->SetResults(navigator_.GetResultsText(), navigator_.GetResultIndex(),
                                 navigator_.GetResultCount());
    }
    results_tag_action_->setVisible(browsing);
    // The Go menu's and the context menus' (the three modes' actions).
    for (QAction* next :
         {thumbnails_->GetAction(KeyAction::NextFolder), preview_->GetAction(KeyAction::NextFolder),
          reading_->GetAction(KeyAction::NextFolder)}) {
        next->setText(browsing ? tr("Ne&xt Search Result") : tr("Next F&older"));
    }
    for (QAction* previous : {thumbnails_->GetAction(KeyAction::PreviousFolder),
                              preview_->GetAction(KeyAction::PreviousFolder),
                              reading_->GetAction(KeyAction::PreviousFolder)}) {
        previous->setText(browsing ? tr("Pre&vious Search Result") : tr("Pre&vious Folder"));
    }
}

bool MainWindow::BackToResults()
{
    if (!navigator_.IsBrowsingResults()) {
        return false;
    }
    if (!navigator_.CanGoBackToResults()) {
        // Their place no longer in the history (code review): not browsing
        // them any more, the folders beside again.
        navigator_.StopBrowsingResults();
        return false;
    }
    const VfsPath left = navigator_.GetLocation();
    if (IsViewerMode()) {
        LeaveViewer();  // the results are the thumbnails'
    }
    navigator_.GoBackToResults();
    thumbnails_->SelectOnReturn(left);
    return true;
}

void MainWindow::EnterPreview(const VfsPath& path)
{
    if (!IsViewerMode()) {
        HoldFirstPage();  // from the thumbnails: a book opened
    }
    if (IsReadingMode()) {
        // The page is scaled again for this mode: until it is shown, the
        // reading mode's view stays (M16).
        frozen_view_->Freeze(kLongestFreezeMs);
        ClearViewer();
    }
    // The file operations work on the page (docs/milestones/M7-preview-mode.md,
    // 預覽模式的檔案操作), once it is known (UpdatePreviewStatus()).
    file_actions_->SetPreviewMode(true);
    // First the view with its bars, laid out: the page is scaled for the
    // room left, not again once the page slider shows.
    views_->setCurrentWidget(preview_);
    UpdateModeWidgets();
    centralWidget()->layout()->activate();
    preview_->ShowPage(path);
    preview_->setFocus();
    opening_viewer_ = true;
    UpdateNavigationActions();
    UpdateLocationField();
    ThawViewIfShown();  // the page may be in the cache
}

void MainWindow::EnterReading(const VfsPath& path)
{
    if (!IsViewerMode()) {
        HoldFirstPage();  // from the thumbnails: a book opened
    }
    if (IsPreviewMode()) {
        // The pages are scaled again for this mode: until they are shown, the
        // preview mode's view stays (M16).
        frozen_view_->Freeze(kLongestFreezeMs);
        ClearViewer();
    }
    // The file operations work on the page at the middle of the view, once
    // it is known (UpdateReadingStatus()).
    file_actions_->SetPreviewMode(true);
    // First the view with its bars, laid out: the column is laid out for the
    // room left.
    views_->setCurrentWidget(reading_);
    UpdateModeWidgets();
    centralWidget()->layout()->activate();
    reading_->ShowPage(path);
    reading_->setFocus();
    opening_viewer_ = true;
    UpdateNavigationActions();
    UpdateLocationField();
    FinishOpeningViewer();  // its pages may all be in the cache
    ThawViewIfShown();
}

void MainWindow::EnterImage(const VfsPath& path)
{
    if (settings_.GetOpenImageMode() == ViewMode::Reading) {
        EnterReading(path);
    } else {
        EnterPreview(path);
    }
}

void MainWindow::SwitchToPreview()
{
    if (IsPreviewMode()) {
        return;
    }
    if (IsReadingMode()) {
        // Before its folder is listed, it has no page: it stays.
        if (const VfsPath page = reading_->GetCurrentPath(); !page.host.isEmpty()) {
            EnterPreview(page);
        }
        return;
    }
    // As a double click: a result in a subfolder too (docs/milestones/
    // M31-bug-fixes.md).
    if (const std::optional<VfsPath> image = GetImageToEnter()) {
        EnterThumbnailImage(*image, [this](const VfsPath& page) { EnterPreview(page); });
    }
}

void MainWindow::SwitchToReading()
{
    if (IsReadingMode()) {
        return;
    }
    if (IsPreviewMode()) {
        if (const std::optional<VfsNode> page = GetCurrentImage()) {
            EnterReading(page->path);
        }
        return;
    }
    if (const std::optional<VfsPath> image = GetImageToEnter()) {
        EnterThumbnailImage(*image, [this](const VfsPath& page) { EnterReading(page); });
    }
}

std::optional<VfsPath> MainWindow::GetImageToEnter()
{
    const VfsNode* current = thumbnails_->GetCurrentNode();
    if (current != nullptr && current->kind == NodeKind::Image) {
        return current->path;
    }
    const QList<VfsNode> images = navigator_.GetImages();
    if (images.isEmpty()) {
        // Not while the folder is being listed: it may have some.
        if (!navigator_.IsListing()) {
            ShowToast(tr("There are no images in this folder"));
        }
        return std::nullopt;
    }
    return images.first().path;
}

VfsPath MainWindow::ClearViewer()
{
    page_slider_->Cancel();  // left while using it: the page seen stays
    history_.SaveNow();
    UnfloatControlBars();  // each mode hides its own
    VfsPath page;
    if (IsPreviewMode()) {
        page = preview_->GetPagePath();
        preview_->Clear();
    } else if (IsReadingMode()) {
        page = reading_->GetCurrentPath();
        reading_->Clear();
    }
    return page;
}

void MainWindow::LeaveViewer()
{
    if (!IsViewerMode()) {
        return;
    }
    // In immersive mode still: full screen, the thumbnail mode's bars shown
    // (M28.5-17).
    results_viewer_folder_.reset();
    const VfsPath page = ClearViewer();
    const bool opening = opening_viewer_;
    opening_viewer_ = false;
    // What was opened may have been downloaded from the cloud meanwhile:
    // asked again (docs/milestones/M25-fixes-and-release.md).
    thumbnail_service_->ForgetOnlyInTheCloud();
    frozen_view_->Thaw();  // switched just before: the thumbnails at once
    views_->setCurrentWidget(thumbnails_);
    file_actions_->SetPreviewMode(false);
    if (!page.host.isEmpty()) {
        thumbnails_->SelectItems(QList<VfsPath>{page});  // in an archive too
    }
    thumbnails_->setFocus();
    UpdateNavigationActions();
    UpdateLocationField();
    UpdateModeWidgets();
    // Left while opening (the folder has no images): the loading finishes
    // with the thumbnails, now or once their first screen is shown.
    if (opening && !IsLoading()) {
        emit LoadingFinished();
    }
}

void MainWindow::WakeCursor()
{
    if (cursor_hidden_) {
        cursor_hidden_ = false;
        QGuiApplication::restoreOverrideCursor();
    }
    if (isFullScreen() && IsViewerMode()) {
        cursor_timer_.start();
    } else {
        cursor_timer_.stop();
    }
}

void MainWindow::HideCursorIfIdle()
{
    if (cursor_hidden_ || !isFullScreen() || !IsViewerMode()) {
        return;
    }
    // In use, or over another window of the program: not now; tried again
    // after a while, the pointer may stand still once it is not (a menu
    // closed with the keys; M16 code review). On the bars too, shown in full
    // screen by the layout (docs/milestones/M28-layout.md, 設計重點 3.2) as
    // floating ones: not over the page. Where auto-hidden ones would be is
    // the page's (code review).
    const auto on = [this](const ControlBar& bar) {
        return mouse_pos_ && !IsAutoHidden(bar) && IsAtPlaceOf(bar, *mouse_pos_);
    };
    const bool on_bars = on(top_bar_) || on(bottom_bar_) || on(left_bar_);
    const bool floating = top_bar_.floating || bottom_bar_.floating || left_bar_.floating;
    if (!isActiveWindow() || QApplication::activePopupWidget() != nullptr ||
        QApplication::activeModalWidget() != nullptr || floating || on_bars ||
        QGuiApplication::mouseButtons() != Qt::NoButton ||
        (pointer_window_ != nullptr && pointer_window_ != this)) {
        cursor_timer_.start();
        return;
    }
    cursor_hidden_ = true;
    QGuiApplication::setOverrideCursor(Qt::BlankCursor);
}

void MainWindow::ToggleFullScreen()
{
    // In immersive mode, F11, Esc and the full screen button leave it, back
    // to the window before (設計重點 11.2): full screen still when it was.
    if (immersive_) {
        SetImmersive(false);
        return;
    }
    // Only the full screen state changes: a maximized window stays so under
    // it, and is maximized again after.
    setWindowState(windowState() ^ Qt::WindowFullScreen);
}

void MainWindow::SetImmersive(bool immersive)
{
    if (immersive == immersive_) {
        immersive_mode_->setChecked(immersive_);  // the check as it is
        return;
    }
    if (immersive) {
        full_screen_before_immersive_ = isFullScreen();
    }
    immersive_ = immersive;
    immersive_mode_->setChecked(immersive);
    if (isFullScreen() != (immersive || full_screen_before_immersive_)) {
        setWindowState(windowState() ^ Qt::WindowFullScreen);  // the bars: changeEvent()
    } else {
        // F11 unchecked its action, which no change of the window state checks
        // again (R2-B15).
        full_screen_->setChecked(isFullScreen());
        UnfloatControlBars();
        UpdateControlBars();
    }
}

void MainWindow::ShowOpenedFolder()
{
    const ViewMode mode = settings_.GetOpenFolderMode();
    if (mode == ViewMode::Thumbnail || navigator_.GetError() || IsViewerMode()) {
        return;
    }
    const QList<VfsNode> images = navigator_.GetImages();
    if (images.isEmpty()) {
        return;  // folders, other files: the thumbnails show them
    }
    if (mode == ViewMode::Reading) {
        EnterReading(images.first().path);
    } else {
        EnterPreview(images.first().path);
    }
}

void MainWindow::ContinueReading(const ReadingHistory::Entry& entry)
{
    if (navigator_.GetError() || IsViewerMode()) {
        return;
    }
    const QList<VfsNode> images = navigator_.GetImages();
    if (images.isEmpty()) {
        return;  // folders, other files: the thumbnails show them
    }
    // The page read to by its name; gone, the page now at its place.
    const auto named = std::find_if(images.cbegin(), images.cend(), [&entry](const VfsNode& image) {
        return image.path.GetName() == entry.page_name;
    });
    const int index = named != images.cend()
                          ? static_cast<int>(std::distance(images.cbegin(), named))
                          : std::clamp(entry.page_index, 0, static_cast<int>(images.size()) - 1);
    const VfsPath page = images.at(index).path;
    switch (settings_.GetOpenFolderMode()) {
        case ViewMode::Thumbnail:
            thumbnails_->SelectItems(QList<VfsPath>{page});
            ShowToast(tr("Read to page %1 last time").arg(index + 1));
            return;
        case ViewMode::Reading:
            EnterReading(page);
            break;
        case ViewMode::Preview:
            EnterPreview(page);
            break;
    }
    ShowToast(tr("Continuing at page %1, where you read to").arg(index + 1));
}

void MainWindow::FinishOpeningViewer()
{
    if (opening_viewer_ && IsViewerMode() && !IsLoading()) {
        opening_viewer_ = false;
        emit LoadingFinished();
    }
}

void MainWindow::ThawViewIfShown()
{
    // The page of the mode switched to, whether its folder is listed yet or
    // not: an image opened is shown while it is (M16 code review).
    const bool loading = IsPreviewMode()   ? preview_->IsLoading()
                         : IsReadingMode() ? reading_->IsLoading()
                                           : false;
    if (!loading) {
        frozen_view_->Thaw();
    }
}

void MainWindow::RecordPage()
{
    VfsPath page;
    int index = -1;
    int count = 0;
    ReadingHistory::Mode mode = ReadingHistory::Mode::Preview;
    // Read to the end (docs/milestones/M30-startup-history.md, M30-15): the
    // last page shown, or the spread or the view with it.
    bool finished = false;
    if (IsReadingMode()) {
        // In the reading mode, the page at the middle of the view (目前的頁),
        // as the view moves.
        index = reading_->GetCurrentPage();
        if (index < 0) {
            return;
        }
        page = reading_->GetPages().at(index).path;
        count = reading_->GetPageCount();
        mode = ReadingHistory::Mode::Reading;
        // The view at the end: the page at its middle may be the one before
        // the last, a short one.
        finished = index == count - 1 || reading_->IsAtTheEnd();
    } else {
        // Not a page asked for and still loading (the page shown stays until
        // it is ready), nor the pages the page slider passes over, which are
        // not asked for; a page that failed was seen all the same.
        const int shown = preview_->GetPageIndex();
        if (!IsPreviewMode() || preview_->IsLoading() || shown < 0) {
            return;
        }
        // In the double page, the first page of the spread (docs/milestones/
        // M13-double-page.md, 雙頁時的對象).
        const QList<int> spread = preview_->GetSpreadPages();
        index = spread.isEmpty() ? shown : spread.first();
        page = preview_->GetPages().at(index).path;
        count = preview_->GetPageCount();
        finished = spread.isEmpty() ? shown == count - 1 : spread.contains(count - 1);
    }
    // The page shown as the book was opened: not yet (M30-08).
    if (first_page_held_) {
        if (!first_page_) {
            first_page_ = page;
            first_page_timer_.start();
            return;
        }
        if (*first_page_ == page) {
            return;  // still it, its place known now, say
        }
        first_page_held_ = false;
        first_page_timer_.stop();
    }
    if (const std::optional<VfsPath> folder = page.GetParent()) {
        history_.Update(*folder, page.GetName(), index, count, mode, finished);
    }
}

void MainWindow::HoldFirstPage()
{
    first_page_held_ = true;
    first_page_.reset();
    first_page_timer_.stop();
}

void MainWindow::UpdateLastRead()
{
    const QList<ReadingHistory::Entry>& entries = history_.GetEntries();
    thumbnails_->SetLastRead(entries.isEmpty() ? std::nullopt : std::optional(entries.first()));
}

std::optional<VfsNode> MainWindow::GetCurrentImage() const
{
    if (IsReadingMode()) {
        const int current = reading_->GetCurrentPage();
        return current >= 0 ? std::optional(reading_->GetPages().at(current)) : std::nullopt;
    }
    if (!IsPreviewMode()) {
        const VfsNode* current = thumbnails_->GetCurrentNode();
        return current != nullptr && current->kind == NodeKind::Image ? std::optional(*current)
                                                                      : std::nullopt;
    }
    // In the double page, the first page of the spread (docs/milestones/
    // M13-double-page.md, 雙頁時的對象).
    if (const QList<int> spread = preview_->GetSpreadPages(); !spread.isEmpty()) {
        return preview_->GetPages().at(spread.first());
    }
    const VfsPath page = preview_->GetPagePath();
    if (page.host.isEmpty()) {
        return std::nullopt;
    }
    // Opened before its folder is listed: its size and date come with the
    // listing (UpdateImageInfo() again).
    VfsNode node;
    node.path = page;
    node.name = page.GetName();
    node.kind = NodeKind::Image;
    return node;
}

std::optional<VfsNode> MainWindow::GetInfoImage() const
{
    // In the reading mode, until the page at the middle of the view is
    // another.
    if (IsReadingMode() && info_page_) {
        for (const VfsNode& page : reading_->GetPages()) {
            if (page.path == *info_page_) {
                return page;
            }
        }
    }
    if (IsPreviewMode() && info_page_) {
        const QList<VfsNode>& pages = preview_->GetPages();
        for (const int page : preview_->GetSpreadPages()) {
            if (pages.at(page).path == *info_page_) {
                return pages.at(page);
            }
        }
    }
    return GetCurrentImage();
}

void MainWindow::ToggleImageInfo()
{
    if (image_info_ == nullptr) {
        image_info_ = new ImageInfoDialog(image_loader_, *scheduler_, this);
        image_info_->setObjectName(QStringLiteral("imageInfoDialog"));
        // Its key closes it from the dialog too, and also with no image to
        // describe (R2-U160, M31.5).
        image_info_->addAction(image_info_action_);
        connect(image_info_, &ImageInfoDialog::ShownChanged, this, &MainWindow::UpdateImageInfoKey);
    }
    // From the context menu over a page beside another: that page, also
    // once the menu is closed (M13-04).
    info_page_ = context_page_;
    const std::optional<VfsNode> image = GetInfoImage();
    // Open with that image already: closed (R2-U160, M31.5). Another one
    // (the other page of a spread, from its context menu: M13-04) is shown
    // instead, and a file only in the cloud, not read, is read (M25).
    if (image_info_->isVisible() && !image_info_->IsLeftInTheCloud() &&
        image_info_->GetImagePath() == (image ? std::optional(image->path) : std::nullopt)) {
        image_info_->close();
        return;
    }
    image_info_->SetImage(image, true);  // asked for: a file only in the cloud too (M25)
    image_info_->show();
    // Not activated: the keys stay in the window (R2-U160, M31.5).
    image_info_->raise();
}

void MainWindow::UpdateImageInfo()
{
    if (image_info_action_ == nullptr) {
        return;  // still being made
    }
    UpdateImageInfoKey();
    const std::optional<VfsNode> image = GetInfoImage();
    if (info_page_ && (!image || image->path != *info_page_)) {
        info_page_.reset();  // not shown any more: the current image again
    }
    // Following the thumbnails' selection: a file only in the cloud left
    // alone, as their thumbnails are (docs/milestones/M31-bug-fixes.md); the
    // page shown in the modes of pages is read anyway.
    if (image_info_ != nullptr && image_info_->isVisible()) {
        image_info_->SetImage(image, IsViewerMode());
    }
}

void MainWindow::UpdateImageInfoKey()
{
    image_info_action_->setEnabled(GetCurrentImage().has_value() ||
                                   (image_info_ != nullptr && image_info_->isVisible()));
}

void MainWindow::ShowErrorList()
{
    error_list_->show();
    error_list_->raise();
    error_list_->activateWindow();
}

void MainWindow::ToggleErrorList()
{
    if (error_list_->isVisible()) {
        error_list_->close();
        return;
    }
    ShowErrorList();
}

void MainWindow::UpdateErrorList()
{
    UpdateErrorListRows();
    UpdateErrorCheck();
}

void MainWindow::UpdateErrorListRows()
{
    // The results of a search of the subfolders shown: theirs too (docs/
    // milestones/M31-bug-fixes.md).
    const QList<VfsNode> results =
        thumbnails_->IsShowingSubfolderResults() ? thumbnails_->GetShownNodes() : QList<VfsNode>();
    if (navigator_.IsListing()) {
        error_list_->SetLocation(navigator_.GetLocation(), {}, std::nullopt, results);
    } else {
        error_list_->SetLocation(navigator_.GetLocation(), navigator_.GetItems(),
                                 navigator_.GetError(), results);
    }
}

void MainWindow::UpdateErrorCheck()
{
    if (error_list_->isVisible() && !navigator_.IsListing() && !navigator_.GetError()) {
        thumbnail_service_->Check(navigator_.GetItems(), thumbnails_->GetThumbnailBox());
    } else {
        thumbnail_service_->CancelCheck();
    }
}

void MainWindow::OnErrorCountChanged(int count)
{
    error_count_->setText(QString::number(count));
    error_count_->setToolTip((count == 1 ? tr("%1 error here: click to see the list")
                                         : tr("%1 errors here: click to see the list"))
                                 .arg(count));
    error_count_->setVisible(count > 0);
}

void MainWindow::ShowErrorItem(const VfsPath& path)
{
    if (path == navigator_.GetLocation()) {
        return;  // the location's own error: shown in the thumbnails already
    }
    activateWindow();
    if (IsPreviewMode()) {
        for (const VfsNode& page : preview_->GetPages()) {
            if (page.path == path) {
                preview_->ShowPage(path);
                return;
            }
        }
        LeaveViewer();
    } else if (IsReadingMode()) {
        const QList<VfsNode>& pages = reading_->GetPages();
        for (int i = 0; i < pages.size(); ++i) {
            if (pages.at(i).path == path) {
                reading_->GoToPage(i);
                return;
            }
        }
        LeaveViewer();
    }
    thumbnails_->SelectItems(QList<VfsPath>{path});
}

void MainWindow::UpdateHistoryMenu()
{
    history_menu_->clear();
    // The newest; the whole history has the rest (docs/milestones/
    // M30-startup-history.md, 設計重點 3.2).
    const QList<ReadingHistory::Entry> entries =
        history_.GetEntries().mid(0, kRecentHistoryEntries);
    if (entries.isEmpty()) {
        history_menu_->addAction(tr("No Reading History"))->setEnabled(false);
    }
    // A name that more entries of the menu have shows the folder above it
    // too (two works with a 第01卷 each).
    QHash<QString, int> name_counts;
    for (const ReadingHistory::Entry& entry : entries) {
        ++name_counts[entry.location.GetName()];
    }
    for (qsizetype i = 0; i < entries.size(); ++i) {
        const ReadingHistory::Entry& entry = entries[i];
        QString name = entry.location.GetName();
        const std::optional<VfsPath> parent = entry.location.GetParent();
        if (name_counts.value(name) > 1 && parent) {
            name = parent->GetName() + QDir::separator() + name;
        }
        // Numbered 1-9 and 0 for the keys; the page read to where a key's
        // text would be.
        QAction* action = history_menu_->addAction(
            QStringLiteral("&%1 %2\t%3")
                .arg(QString::number((i + 1) % 10), name.replace(u'&', QStringLiteral("&&")),
                     HistoryPageText(entry)));
        action->setToolTip(PlainToolTip(entry.location.ToDisplayString()));
        connect(action, &QAction::triggered, this, [this, entry] { OpenHistoryEntry(entry); });
    }
    history_menu_->addSeparator();
    history_menu_->addAction(all_history_action_);
    // Asked first, as there may be many (設計重點 3.3).
    QAction* clear =
        history_menu_->addAction(tr("&Clear Reading History…"), this, &MainWindow::ClearHistory);
    clear->setObjectName(QStringLiteral("actionClearHistory"));
    clear->setEnabled(!entries.isEmpty());
}

void MainWindow::ShowAllHistory()
{
    if (history_dialog_ == nullptr) {
        history_dialog_ = new ReadingHistoryDialog(history_, this);
        history_dialog_->setObjectName(QStringLiteral("readingHistoryDialog"));
        // Closed by then: in front of the window, it would hide what opens.
        connect(history_dialog_, &ReadingHistoryDialog::OpenRequested, this,
                [this](const VfsPath& location) {
                    if (const ReadingHistory::Entry* entry = history_.Find(location)) {
                        const ReadingHistory::Entry chosen = *entry;  // a copy: it may move
                        OpenHistoryEntry(chosen);
                    }
                });
    }
    history_dialog_->show();
    history_dialog_->raise();
    history_dialog_->activateWindow();
}

void MainWindow::ConnectWelcome()
{
    WelcomeView* welcome = thumbnails_->GetWelcomeView();
    // As the File menu's (its keys, Ctrl+Shift+O and Ctrl+O).
    connect(welcome, &WelcomeView::OpenFolderRequested, open_folder_, &QAction::trigger);
    connect(welcome, &WelcomeView::OpenFileRequested, open_file_, &QAction::trigger);
    // As the History menu's: its page, in the mode it was read in.
    connect(welcome, &WelcomeView::EntryRequested, this, [this](const VfsPath& location) {
        if (const ReadingHistory::Entry* entry = history_.Find(location)) {
            const ReadingHistory::Entry chosen = *entry;  // a copy: it may move
            OpenHistoryEntry(chosen);
        }
    });
    connect(welcome, &WelcomeView::AllHistoryRequested, this, &MainWindow::ShowAllHistory);
    connect(welcome, &WelcomeView::UserGuideRequested, this, &MainWindow::OpenUserGuide);
    connect(welcome, &WelcomeView::ShortcutsRequested, this, [this] { OpenSettings(true); });
    connect(welcome, &WelcomeView::SettingsRequested, this, &MainWindow::OnSettings);
    const auto list_books = [this, welcome] {
        welcome->SetEntries(history_.GetEntries());
    };
    list_books();
    connect(&history_, &ReadingHistory::Changed, welcome, list_books);
    welcome->SetAllHistoryKey(all_history_action_->shortcut());
    connect(all_history_action_, &QAction::changed, welcome,
            [this, welcome] { welcome->SetAllHistoryKey(all_history_action_->shortcut()); });
}

void MainWindow::OpenUserGuide()
{
    SystemOpen::OpenWeb(this, UserGuideUrl(startup_language_),
                        tr("The user guide could not be opened."));
}

void MainWindow::ClearHistory()
{
    const auto count = static_cast<int>(history_.GetEntries().size());
    if (count > 0 && ConfirmClearReadingHistory(this, count)) {
        history_.Clear();
    }
}

void MainWindow::UpdateBookmarksMenu()
{
    bookmarks_menu_->clear();
    bookmarks_menu_->addAction(add_bookmark_);
    bookmarks_menu_->addAction(bookmark_manager_action_);
    bookmarks_menu_->addAction(show_bookmarks_bar_);
    const QList<BookmarkStore::Item>& items = bookmarks_.GetBar().children;
    if (!items.isEmpty()) {
        bookmarks_menu_->addSeparator();
        // Opened, dragged and dropped as from the bar.
        bookmark_bar_->FillMenu(bookmarks_menu_, BookmarkStore::kBar, items);
    }
}

void MainWindow::OpenHistoryEntry(const ReadingHistory::Entry& entry)
{
    // Its page once listed (OnItemsReady()); the views follow the location
    // meanwhile, as when a folder is opened.
    navigator_.Navigate(entry.location);
    history_jump_ = entry;  // after Navigate(): OnLocationChanged() drops it
}

void MainWindow::ShowHistoryPage(const ReadingHistory::Entry& entry)
{
    if (navigator_.GetError()) {
        return;  // the thumbnails say why
    }
    const QList<VfsNode> images = navigator_.GetImages();
    if (images.isEmpty()) {
        ShowToast(tr("There are no images in this folder"));
        return;
    }
    const auto named = std::find_if(images.cbegin(), images.cend(), [&entry](const VfsNode& image) {
        return image.path.GetName() == entry.page_name;
    });
    // Read to the end: from its first page again (M30-15).
    const VfsNode& page =
        entry.finished ? images.first()
        : named != images.cend()
            ? *named
            : images.at(std::clamp(entry.page_index, 0, static_cast<int>(images.size()) - 1));
    if (entry.mode == ReadingHistory::Mode::Reading) {
        EnterReading(page.path);  // as read last (M14)
    } else {
        EnterPreview(page.path);
    }
}

void MainWindow::UpdateLocationField()
{
    UpdateBookmarkStar();  // also while a path is typed
    // A path being typed stays until Enter, Esc or the focus elsewhere.
    if (location_->isModified()) {
        return;
    }
    const VfsPath page = IsReadingMode() ? reading_->GetCurrentPath() : preview_->GetPagePath();
    const VfsPath shown = IsViewerMode() && !page.host.isEmpty() ? page : navigator_.GetLocation();
    const QString text = shown.ToDisplayString();
    if (text == location_->text()) {
        return;  // a selection made there stays
    }
    // Clicked into, the whole path selected to type over it: the new path
    // too (the page changed meanwhile).
    const bool all_selected = location_->hasFocus() && location_->hasSelectedText() &&
                              location_->selectedText() == location_->text();
    location_->setText(text);
    if (all_selected) {
        location_->selectAll();
    } else {
        location_->setCursorPosition(0);
    }
}

std::optional<MainWindow::BookmarkTarget> MainWindow::GetBookmarkTarget() const
{
    if (!IsViewerMode()) {
        const VfsPath location = navigator_.GetLocation();
        if (location.host.isEmpty()) {
            return std::nullopt;  // the prompt to open something
        }
        return BookmarkTarget{location, std::nullopt, location.GetName()};
    }
    // The page as the reading history has it (RecordPage()): the current
    // page of the reading mode; in the double page, the first of the spread.
    int index = -1;
    VfsPath page;
    int count = 0;
    BookmarkStore::Mode mode = BookmarkStore::Mode::Preview;
    if (IsReadingMode()) {
        index = reading_->GetCurrentPage();
        if (index < 0) {
            return std::nullopt;
        }
        page = reading_->GetPages().at(index).path;
        count = reading_->GetPageCount();
        mode = BookmarkStore::Mode::Reading;
    } else {
        const int shown = preview_->GetPageIndex();
        if (shown < 0) {
            return std::nullopt;
        }
        const QList<int> spread = preview_->GetSpreadPages();
        index = spread.isEmpty() ? shown : spread.first();
        page = preview_->GetPages().at(index).path;
        count = preview_->GetPageCount();
    }
    const std::optional<VfsPath> book = page.GetParent();
    if (!book) {
        return std::nullopt;
    }
    return BookmarkTarget{*book, BookmarkStore::Page{page.GetName(), index, mode},
                          PageBookmarkName(*book, index, count)};
}

QString MainWindow::PageBookmarkName(const VfsPath& book, qsizetype index, qsizetype count)
{
    // The book and the page: "第01卷 (3/10)" (M18-13; the menu of the reading
    // history writes them as before).
    return tr("%1 (%2/%3)", "the bookmark of a page: its book, the page, the pages")
        .arg(book.GetName(), QString::number(index + 1), QString::number(count));
}

void MainWindow::StartItemDrag(const QList<VfsNode>& nodes, const QPixmap& image,
                               const QPoint& global)
{
    QList<VfsPath> paths;
    for (const VfsNode& node : nodes) {
        paths << node.path;
    }
    bookmark_bar_->StartAddDrag(BookmarksForDrag(nodes),
                                std::unique_ptr<QMimeData>(ThumbnailModel::MimeOf(paths)), image,
                                global);
}

QList<BookmarkBar::NewBookmark> MainWindow::BookmarksForDrag(const QList<VfsNode>& nodes) const
{
    QList<BookmarkBar::NewBookmark> adds;
    // An image's page: as the preview mode counts them (the search aside).
    const QList<VfsNode> pages = navigator_.GetImages();
    const BookmarkStore::Mode mode = settings_.GetOpenImageMode() == ViewMode::Reading
                                         ? BookmarkStore::Mode::Reading
                                         : BookmarkStore::Mode::Preview;
    for (const VfsNode& node : nodes) {
        if (node.kind == NodeKind::Folder || node.kind == NodeKind::Archive) {
            adds.append({node.name, node.path, std::nullopt});  // as the context menu's
            continue;
        }
        if (node.kind != NodeKind::Image) {
            continue;  // other files: nothing to open
        }
        const auto page = std::find_if(pages.cbegin(), pages.cend(), [&node](const VfsNode& at) {
            return IsSameLocation(at.path, node.path);
        });
        const std::optional<VfsPath> book = node.path.GetParent();
        if (!book) {
            continue;
        }
        if (page != pages.cend()) {
            const qsizetype index = page - pages.cbegin();
            adds.append({PageBookmarkName(*book, index, pages.size()), *book,
                         BookmarkStore::Page{node.name, int(index), mode}});
        } else if (const auto result = thumbnails_->GetResultPage(node.path)) {
            // A result in a subfolder: its page in its own folder (docs/
            // milestones/M31-bug-fixes.md).
            adds.append({PageBookmarkName(*book, result->first, result->second), *book,
                         BookmarkStore::Page{node.name, result->first, mode}});
        }
    }
    return adds;
}

void MainWindow::StartTreeDrag(const QModelIndex& index, const QPixmap& image, const QPoint& global)
{
    const std::optional<VfsNode> item = folder_model_->ItemOf(index);
    if (!item) {
        return;
    }
    std::unique_ptr<QMimeData> payload(ThumbnailModel::MimeOf({item->path}));
    if (folder_model_->IsRoot(index) || HoldsLocation(item->path)) {
        ThumbnailModel::MarkNotMovable(payload.get());
    }
    // As its menu bookmarks it (CreateFolderTreeMenu()).
    bookmark_bar_->StartAddDrag(
        QList<BookmarkBar::NewBookmark>{{item->name, item->path, std::nullopt}}, std::move(payload),
        image, global);
}

void MainWindow::OnMoveRefused(const QList<VfsPath>& items)
{
    // The other refusals are as the cursor showed them (M18.3-02).
    if (std::any_of(items.cbegin(), items.cend(),
                    [this](const VfsPath& item) { return HoldsLocation(item); })) {
        ShowToast(tr("Cannot move: this is the current location or one of its parent folders"));
    }
}

void MainWindow::UpdateBookmarkStar()
{
    if (bookmark_star_ == nullptr) {
        return;  // the toolbar not made yet
    }
    const std::optional<BookmarkTarget> target = GetBookmarkTarget();
    const bool bookmarked =
        target && bookmarks_.FindBookmark(target->location,
                                          target->page ? std::optional<QString>(target->page->name)
                                                       : std::nullopt) != nullptr;
    bookmark_star_->setEnabled(target.has_value());
    add_bookmark_->setEnabled(target.has_value());
    bookmark_star_->setIcon(bookmarked ? filled_star_icon_ : star_icon_);
    bookmark_star_->setToolTip(
        WithKey(bookmarked ? tr("Edit Bookmark") : tr("Bookmark This Location"),
                add_bookmark_->shortcut()));
}

void MainWindow::BookmarkCurrentLocation()
{
    if (const std::optional<BookmarkTarget> target = GetBookmarkTarget()) {
        Bookmark(*target, std::nullopt);
    }
}

void MainWindow::Bookmark(const BookmarkTarget& target, std::optional<QPoint> top_left)
{
    // Already bookmarked: edited, not bookmarked twice (as a browser does).
    const BookmarkStore::Item* existing = bookmarks_.FindBookmark(
        target.location, target.page ? std::optional<QString>(target.page->name) : std::nullopt);
    const bool added = existing == nullptr;
    const BookmarkStore::Id id =
        added ? bookmarks_.AddBookmark(target.name, target.location, target.page,
                                       bookmarks_.GetLastFolder())
              : existing->id;
    ShowBookmarkBubble(id, added, top_left);
}

void MainWindow::ShowBookmarkBubble(BookmarkStore::Id id, bool added,
                                    std::optional<QPoint> top_left)
{
    auto* bubble = new BookmarkBubble(bookmarks_, *bookmark_prompts_, id, added, this);
    // A click on the star closes it only (it would open again; Chrome's
    // closes so), and on the bookmarks bar, whose buttons may move as the
    // bubble's changes are applied.
    QRegion no_replay;
    for (const QToolButton* button : location_->findChildren<QToolButton*>()) {
        if (button->defaultAction() == bookmark_star_ && button->isVisible()) {
            no_replay += QRect(button->mapToGlobal(QPoint(0, 0)), button->size());
        }
    }
    if (bookmarks_toolbar_->isVisible()) {
        no_replay +=
            QRect(bookmarks_toolbar_->mapToGlobal(QPoint(0, 0)), bookmarks_toolbar_->size());
    }
    bubble->SetNoReplayArea(no_replay);
    // The star stands for the location: its Remove takes away all of its
    // bookmarks (M18-12, as Chrome's), the star empty again.
    bubble->SetRemoveAllOfTheLocation(true);
    if (top_left) {
        bubble->ShowAt(*top_left, Qt::TopLeftCorner);
        return;
    }
    // Below the star; the toolbar hidden (the viewer's bars hidden, full
    // screen), at the top right of the window.
    const QPoint corner =
        location_->isVisible()
            ? location_->mapToGlobal(QPoint(location_->width() - 1, location_->height()))
            : mapToGlobal(QPoint(width() - 1, 0));
    bubble->ShowAt(corner);
}

void MainWindow::OpenBookmark(BookmarkStore::Id id)
{
    const BookmarkStore::Item* item = bookmarks_.Find(id);
    if (item == nullptr || item->folder) {
        return;
    }
    if (!item->page) {
        OpenLocation(item->location);  // as 檔案 → 開啟資料夾
        return;
    }
    // As a book of the reading history: its page, by its name (or its
    // index when renamed), in the mode it was seen in.
    ReadingHistory::Entry entry;
    entry.location = item->location;
    entry.page_name = item->page->name;
    entry.page_index = item->page->index;
    entry.mode = item->page->mode;
    OpenHistoryEntry(entry);
}

void MainWindow::ShowBookmarkManager()
{
    if (bookmark_manager_ == nullptr) {
        bookmark_manager_ = new BookmarkManagerDialog(
            bookmarks_, *bookmark_prompts_,
            [this](const BookmarkStore::Item& item) { return bookmark_bar_->IconOf(item); }, this);
        bookmark_manager_->setObjectName(QStringLiteral("bookmarkManager"));
        connect(bookmark_manager_, &BookmarkManagerDialog::OpenRequested, this,
                [this](BookmarkStore::Id id) {
                    bookmark_manager_->close();
                    OpenBookmark(id);
                });
    }
    bookmark_manager_->show();
    bookmark_manager_->raise();
    bookmark_manager_->activateWindow();
}

void MainWindow::OnLocationEntered()
{
    // Nothing typed (the path as shown): nothing opened again, which could
    // take the page to another mode (the mode for images).
    const std::optional<VfsPath> location =
        location_->isModified() ? vfs_.ParseTyped(location_->text(), navigator_.GetLocation())
                                : std::nullopt;
    // The keys to the view, as from a browser's address bar; the field shows
    // where they are from now on (nothing opened: where they were).
    location_->setModified(false);
    FocusView();
    if (location) {
        OpenLocation(*location);
    }
    UpdateLocationField();
}

void MainWindow::RestoreLocationField()
{
    if (location_->isModified()) {
        location_->setModified(false);
        UpdateLocationField();
    }
}

void MainWindow::FocusView()
{
    views_->currentWidget()->setFocus();
}

void MainWindow::OnSortChanged()
{
    SortOptions sort;
    if (sort_by_modified_->isChecked()) {
        sort.key = SortKey::Modified;
    } else if (sort_by_size_->isChecked()) {
        sort.key = SortKey::Size;
    }
    sort.descending = sort_descending_->isChecked();
    sort.natural = sort_natural_->isChecked();
    const bool natural_changed = sort.natural != navigator_.GetSortOptions().natural;
    settings_.SetSortOptions(sort);
    navigator_.SetSortOptions(sort, GetCurrentPath());
    folder_model_->SetSortOptions(sort);  // the tree's order (設計重點 4.3)
    if (natural_changed) {
        // The covers, the first image by name (docs/milestones/
        // M29-search-covers-sort.md, 設計重點 5.3): found again.
        thumbnail_service_->SetNumbersByValue(sort.natural);
        // Those shown as the results of a search of the subfolders too (code
        // review).
        thumbnails_->RefreshContainerThumbnails();
    }
    ScheduleSave();  // not only when the window closes (M23)
}

void MainWindow::OnGroupingChanged()
{
    const SearchGrouping grouping{group_by_folder_->isChecked(), group_descending_->isChecked()};
    settings_.SetSearchGrouping(grouping);
    thumbnails_->SetSearchGrouping(grouping);
    UpdateGroupActions();
    ScheduleSave();
}

QMenu* MainWindow::AddGroupMenu(QMenu* menu)
{
    // docs/milestones/M29-search-covers-sort.md, M29-05: expanding and
    // collapsing beside it, not in it.
    QMenu* group = menu->addMenu(tr("&Group By"));
    group->setObjectName(QStringLiteral("menuGroup"));
    group->addAction(group_by_folder_);
    group->addSeparator();
    group->addAction(group_descending_);
    return group;
}

void MainWindow::UpdateGroupActions()
{
    // Only for the results of a search of the subfolders (設計重點 2.5), in
    // the thumbnails: not shown otherwise (M29-18); expanding and collapsing
    // the groups while grouped, which the panel enables once they are laid
    // out.
    const bool results = thumbnails_->IsShowingSubfolderResults();
    group_by_folder_->setEnabled(results);
    group_descending_->setEnabled(results && group_by_folder_->isChecked());
    const bool thumbnails = !IsViewerMode();
    if (view_group_menu_ != nullptr) {
        view_group_menu_->menuAction()->setVisible(thumbnails && results);
    }
    for (const KeyAction action : {KeyAction::ExpandAllGroups, KeyAction::CollapseAllGroups}) {
        thumbnails_->GetAction(action)->setVisible(thumbnails && thumbnails_->IsGrouped());
    }
}

QMenu* MainWindow::CreateContextMenu(bool on_item)
{
    auto* menu = new QMenu(this);
    QAction* show_in_file_manager = file_actions_->GetAction(KeyAction::ShowInExplorer);
    if (on_item) {
        menu->addAction(thumbnails_->GetAction(KeyAction::OpenSelected));
        menu->addAction(file_actions_->GetAction(KeyAction::OpenExternally));
        menu->addMenu(file_actions_->GetOpenWithMenu());  // M30
        menu->addAction(show_in_file_manager);
        AddContainingFolderAction(menu);
        AddBookmarkItemAction(menu);
        menu->addSeparator();
        menu->addAction(file_actions_->GetAction(KeyAction::Cut));
        menu->addAction(file_actions_->GetAction(KeyAction::Copy));
        menu->addAction(file_actions_->GetAction(KeyAction::CopyImage));
        menu->addSeparator();
        menu->addAction(file_actions_->GetAction(KeyAction::MoveToTrash));
        menu->addAction(file_actions_->GetAction(KeyAction::Rename));
        menu->addSeparator();
        menu->addAction(image_info_action_);
        if (const VfsNode* node = thumbnails_->GetCurrentNode();
            node != nullptr && node->kind == NodeKind::Archive && node->path.inner.isEmpty()) {
            menu->addSeparator();
            AddNameEncodingMenu(menu, node->path.host);
        }
        return menu;
    }
    menu->addAction(file_actions_->GetAction(KeyAction::Paste));
    menu->addAction(file_actions_->GetAction(KeyAction::Undo));
    // Back since its letter is D (R3-U31, M31.5; R was Refresh's, M29.5).
    menu->addAction(file_actions_->GetAction(KeyAction::Redo));
    menu->addSeparator();
    menu->addAction(file_actions_->GetAction(KeyAction::NewFolder));  // M10-03
    menu->addSeparator();
    QMenu* sizes = menu->addMenu(tr("&Thumbnail Size"));
    sizes->addAction(thumbnails_->GetAction(KeyAction::ZoomIn));
    sizes->addAction(thumbnails_->GetAction(KeyAction::ZoomOut));
    sizes->addSeparator();
    sizes->addActions(thumbnail_sizes_->actions());
    menu->addAction(show_filenames_);
    QMenu* sort = menu->addMenu(tr("&Sort By"));
    sort->addActions(sort_keys_->actions());
    sort->addSeparator();
    sort->addAction(sort_natural_);
    sort->addAction(sort_descending_);
    // The results only (M29-18): grouping them; the groups shown, expanding
    // and collapsing them (M29-05).
    if (thumbnails_->IsShowingSubfolderResults()) {
        AddGroupMenu(menu);
    }
    if (thumbnails_->IsGrouped()) {
        menu->addSeparator();
        menu->addAction(thumbnails_->GetAction(KeyAction::ExpandAllGroups));
        menu->addAction(thumbnails_->GetAction(KeyAction::CollapseAllGroups));
    }
    menu->addSeparator();
    // In an archive: the encoding of its names. Not in a folder named like
    // one, listed as a folder (M17's review).
    if (const QString host = navigator_.GetLocation().host;
        !host.isEmpty() && KindFromFileName(QFileInfo(host).fileName()) == NodeKind::Archive &&
        QFileInfo(host).isFile()) {
        AddNameEncodingMenu(menu, host);
    }
    menu->addAction(refresh_);
    menu->addAction(show_in_file_manager);  // nothing selected: the folder itself
    return menu;
}

void MainWindow::AddContainingFolderAction(QMenu* menu)
{
    const VfsNode* node = thumbnails_->GetCurrentNode();
    if (node == nullptr || !thumbnails_->IsShowingSubfolderResults()) {
        return;
    }
    const std::optional<VfsPath> folder = node->path.GetParent();
    if (!folder) {
        return;
    }
    QAction* action = menu->addAction(tr("Open Containing &Folder"));
    action->setObjectName(QStringLiteral("actionOpenContainingFolder"));
    connect(action, &QAction::triggered, this, [this, folder = *folder, item = node->path] {
        if (IsSameLocation(folder, navigator_.GetLocation())) {
            // In the location itself: the search closed, the item there.
            thumbnails_->CloseSearch();
            thumbnails_->SelectItems(QList<VfsPath>{item});
            return;
        }
        navigator_.Navigate(folder, item);  // the search kept for coming back
    });
}

void MainWindow::AddBookmarkItemAction(QMenu* menu)
{
    const VfsNode* node = thumbnails_->GetCurrentNode();
    if (node == nullptr || (node->kind != NodeKind::Folder && node->kind != NodeKind::Archive)) {
        return;
    }
    // As the star says it (UpdateBookmarkStar()).
    const bool bookmarked = bookmarks_.FindBookmark(node->path, std::nullopt) != nullptr;
    QAction* action = menu->addAction(bookmarked ? tr("Edit Boo&kmark…") : tr("&Add Bookmark…"));
    action->setObjectName(QStringLiteral("actionBookmarkItem"));
    const BookmarkTarget target{node->path, std::nullopt, node->name};
    // The bubble where the menu was opened (the mouse), once it is gone.
    connect(action, &QAction::triggered, this,
            [this, target, menu] { Bookmark(target, menu->pos()); });
}

void MainWindow::AddNameEncodingMenu(QMenu* menu, const QString& host)
{
    using Encoding = FilenameDecoder::Encoding;
    const ArchiveBackend::NameEncoding known = archives_.GetNameEncoding(host);
    QMenu* encodings = menu->addMenu(tr("File Name Encodin&g"));
    encodings->setObjectName(QStringLiteral("menuNameEncoding"));
    // Names all in Unicode or UTF-8 need none. Until the archive is opened
    // (for its cover, or entered) that is not known: one can be chosen.
    encodings->menuAction()->setEnabled(known.legacy_names.value_or(true));
    auto* group = new QActionGroup(encodings);
    const auto add = [&](const QString& text, std::optional<Encoding> encoding) {
        QAction* action = encodings->addAction(text);
        action->setCheckable(true);
        action->setChecked(known.chosen == encoding);
        group->addAction(action);
        connect(action, &QAction::triggered, this,
                [this, host, encoding] { SetNameEncoding(host, encoding); });
    };
    add(known.automatic ? tr("Automatic (%1)").arg(FilenameDecoder::DisplayNameOf(*known.automatic))
                        : tr("Automatic"),
        std::nullopt);
    add(tr("Japanese (Shift-JIS)"), Encoding::ShiftJis);
    add(tr("Traditional Chinese (Big5)"), Encoding::Big5);
    add(tr("Simplified Chinese (GBK)"), Encoding::Gbk);
    add(tr("Korean (EUC-KR)"), Encoding::EucKr);
    add(QStringLiteral("UTF-8"), Encoding::Utf8);
}

void MainWindow::SetNameEncoding(const QString& host,
                                 std::optional<FilenameDecoder::Encoding> encoding)
{
    archives_.SetNameEncoding(host, encoding);
    // Its cover may be another image now: its names sort differently.
    VfsNode archive;
    archive.path = VfsPath{host, QString()};
    thumbnails_->RefreshThumbnails({archive});
    // The paths in it may change: in it, from its top again, its errors
    // gone with the location (LocationChanged()); no old path of it stays in
    // the history (M17's review: Back went to one, not found).
    navigator_.ResetPathsInArchives(host);
}

QMenu* MainWindow::CreatePreviewContextMenu(std::optional<QPoint> global_pos)
{
    auto* menu = new QMenu(this);
    // Over a page beside another, the file operations are of that page while
    // the menu is open, and the image information opened from it (docs/
    // milestones/M13-double-page.md, 雙頁時的對象; M13-04). The image
    // information open already stays as it is.
    if (global_pos && preview_->GetGeometry().GetSlotCount() == 2) {
        const int page = preview_->GetPageAt(preview_->viewport()->mapFromGlobal(*global_pos));
        if (page >= 0) {
            context_page_ = preview_->GetPages().at(page).path;
            file_actions_->SetPreviewPage(preview_->GetPages().at(page));
            UpdatePreviewFrame();
            // Not once the window is being destroyed (the views first).
            connect(menu, &QObject::destroyed, this, [this, preview = QPointer(preview_)] {
                if (preview.isNull()) {
                    return;
                }
                context_page_.reset();
                UpdatePreviewStatus();  // back on the page shown
            });
        }
    }
    // docs/milestones/M27-display-and-switching.md, 圖 6: the menus' actions
    // (the Go menu's folders, the View menu's turning, the Bookmarks menu's).
    menu->addAction(preview_->GetAction(KeyAction::NextImage));
    menu->addAction(preview_->GetAction(KeyAction::PreviousImage));
    menu->addAction(preview_->GetAction(KeyAction::NextFolder));
    menu->addAction(preview_->GetAction(KeyAction::PreviousFolder));
    // How the page shows, then the modes, a group each since M32.5
    // (docs/milestones/M32.5-interface-structure.md, 工作項目 3), as in the
    // reading mode's menu.
    menu->addSeparator();
    menu->addMenu(display_mode_menu_);
    menu->addMenu(rotate_flip_menu_);  // the View menu's
    if (preview_->IsAnimated()) {
        // docs/milestones/M12-animation.md, 介面 (M7's decision).
        menu->addAction(preview_->GetAction(KeyAction::ToggleAnimation));
    }
    menu->addAction(full_screen_);
    menu->addSeparator();
    // As the reading mode's preview mode (M14): the menu's own, unchecked.
    QAction* to_reading = menu->addAction(MenuTextWithKey(*reading_mode_), this, [this] {
        SwitchToReading();
        UpdateModeWidgets();
    });
    to_reading->setObjectName(QStringLiteral("actionToReadingMode"));
    ShowKeyOfLeaving(KeyContext::PreviewMode);
    menu->addAction(back_to_thumbnails_);
    menu->addSeparator();
    menu->addAction(add_bookmark_);
    menu->addAction(file_actions_->GetAction(KeyAction::ShowInExplorer));
    menu->addAction(file_actions_->GetAction(KeyAction::CopyImage));
    menu->addAction(image_info_action_);
    menu->addSeparator();
    menu->addAction(file_actions_->GetAction(KeyAction::MoveToTrash));
    // A click on the page that closes it does not turn the page (M23; the
    // event filter, for every menu since M31.5); one elsewhere (the toolbar,
    // the slider) does what it does there.
    return menu;
}

void MainWindow::ShowKeyOfLeaving(KeyContext context)
{
    QString text = tr("Back to &Thumbnails");
    const QKeySequence key = shortcuts_.GetShortcut(context, KeyAction::LeaveMode);
    if (!key.isEmpty()) {
        text += u'\t' + key.toString(QKeySequence::NativeText);
    }
    back_to_thumbnails_->setText(text);
}

QMenu* MainWindow::CreateReadingContextMenu(std::optional<QPoint> global_pos)
{
    auto* menu = new QMenu(this);
    // Over a page, the file operations are of that page while the menu is
    // open, and the image information opened from it (docs/milestones/
    // M14-reading-mode.md, 檔案操作); beside the column, of the page at the
    // middle of the view.
    if (global_pos) {
        const int page = reading_->GetPageAt(reading_->viewport()->mapFromGlobal(*global_pos));
        if (page >= 0) {
            context_page_ = reading_->GetPages().at(page).path;
            file_actions_->SetPreviewPage(reading_->GetPages().at(page));
            UpdatePreviewFrame();
            // Not once the window is being destroyed (the views first).
            connect(menu, &QObject::destroyed, this, [this, reading = QPointer(reading_)] {
                if (reading.isNull()) {
                    return;
                }
                context_page_.reset();
                UpdatePreviewStatus();  // back on the page at the middle
            });
        }
    }
    // docs/milestones/M27-display-and-switching.md, 圖 7: the menus' actions
    // (the Go menu's folders, the View menu's page width, the Bookmarks
    // menu's).
    menu->addAction(reading_->GetAction(KeyAction::NextFolder));
    menu->addAction(reading_->GetAction(KeyAction::PreviousFolder));
    // How the pages show, then the modes, a group each since M32.5
    // (docs/milestones/M32.5-interface-structure.md, 工作項目 3), as in the
    // preview mode's menu.
    menu->addSeparator();
    menu->addMenu(page_width_menu_);
    if (reading_->IsAnimated()) {
        // As the preview mode's (M12, 介面), for the one playing (M16.5).
        menu->addAction(reading_->GetAction(KeyAction::ToggleAnimation));
    }
    menu->addAction(full_screen_);
    menu->addSeparator();
    // M14, 圖 4. The preview mode with its key, unchecked (the menu's own).
    QAction* to_preview = menu->addAction(MenuTextWithKey(*preview_mode_), this, [this] {
        SwitchToPreview();
        UpdateModeWidgets();
    });
    to_preview->setObjectName(QStringLiteral("actionToPreviewMode"));
    ShowKeyOfLeaving(KeyContext::ReadingMode);
    menu->addAction(back_to_thumbnails_);
    menu->addSeparator();
    menu->addAction(add_bookmark_);
    menu->addAction(file_actions_->GetAction(KeyAction::ShowInExplorer));
    menu->addAction(file_actions_->GetAction(KeyAction::CopyImage));
    menu->addAction(image_info_action_);
    menu->addSeparator();
    menu->addAction(file_actions_->GetAction(KeyAction::MoveToTrash));
    return menu;
}

void MainWindow::OnContextMenuRequested(const QPoint& global_pos, bool on_item)
{
    const std::unique_ptr<QMenu> menu(CreateContextMenu(on_item));
    menu->exec(global_pos);
}

void MainWindow::OnThumbnailSizeChanged(int size)
{
    UpdateErrorCheck();  // the thumbnails of the other size
    settings_.SetThumbnailSize(size);
    ScheduleSave();
    QAction* step = nullptr;
    for (QAction* action : thumbnail_sizes_->actions()) {
        if (action->data().toInt() == size) {
            step = action;
        }
    }
    if (step != nullptr) {
        step->setChecked(true);
    } else if (QAction* checked = thumbnail_sizes_->checkedAction()) {
        checked->setChecked(false);  // a size between the steps
    }
}

void MainWindow::ScheduleSave()
{
    save_timer_.start();
}

void MainWindow::SaveSettings()
{
    save_timer_.stop();
    QString error;
    if (settings_.Save(&error)) {
        settings_failing_ = false;
        return;
    }
    qCWarning(lcUi).noquote() << "Cannot save the settings:" << error;
    // Refused: told at the start. Otherwise once, until written again
    // (docs/milestones/M31-bug-fixes.md).
    if (!settings_.IsSaveRefused() && !settings_failing_) {
        settings_failing_ = true;
        ShowToast(tr("The settings cannot be saved to %1. The reason is in the log: Help, Open "
                     "Log Folder.")
                      .arg(QDir::toNativeSeparators(settings_.GetFilePath())),
                  true);
    }
}

void MainWindow::UpdateItemCounts()
{
    // While searching, the items found, and how many there are in all
    // (docs/milestones/M16.6-thumbnail-search.md, 圖 1). Not with nothing
    // listed (the welcome, an empty folder, listing, failed), whose messages
    // the search leaves as they are (code review).
    const bool searching = thumbnails_->IsFiltered() && !navigator_.GetItems().isEmpty();
    const QList<VfsNode> items = searching ? thumbnails_->GetShownNodes() : navigator_.GetItems();
    int folders = 0;
    int archives = 0;
    int images = 0;
    int others = 0;
    for (const VfsNode& node : items) {
        switch (node.kind) {
            case NodeKind::Folder:
                ++folders;
                break;
            case NodeKind::Archive:
                ++archives;
                break;
            case NodeKind::Image:
                ++images;
                break;
            case NodeKind::Other:
                ++others;
                break;
        }
    }
    // Only English and Chinese are translated: the singular and plural English
    // texts are chosen here, and Chinese translates both the same way.
    QStringList parts;
    if (folders > 0) {
        parts << (folders == 1 ? tr("%1 folder") : tr("%1 folders")).arg(folders);
    }
    if (archives > 0) {
        parts << (archives == 1 ? tr("%1 archive") : tr("%1 archives")).arg(archives);
    }
    if (images > 0) {
        parts << (images == 1 ? tr("%1 image") : tr("%1 images")).arg(images);
    }
    if (others > 0) {
        parts << (others == 1 ? tr("%1 other file") : tr("%1 other files")).arg(others);
    }
    QString text = parts.join(tr(", ", "between the item counts in the status bar"));
    if (!thumbnails_->IsSearchOpen()) {
        toasts_->Remove(ThumbnailPanel::LimitNotice());  // the search closed (M29-09)
    }
    if (searching && thumbnails_->IsShowingSubfolderResults()) {
        // Where they were found, as far down as the setting goes (docs/
        // milestones/M29-search-covers-sort.md, 設計重點 2.4); while walking,
        // that it goes on; stopped at the limit, that some were not searched.
        const QString name = subfolder_search_.GetRoot().GetName();
        const int levels = subfolder_search_.GetLevels();
        QString where;
        if (subfolder_search_.IsRunning() || thumbnails_->IsLookingIntoFolders()) {
            where = tr("searching…");
        } else if (subfolder_search_.IsPartial()) {
            const QList<SubfolderSearch::Folder>& walked = subfolder_search_.GetFolders();
            where = PartlySearched(subfolder_search_.GetRoot(),
                                   !walked.isEmpty() && walked.first().in_archive);
        } else {
            where = levels == 1 ? tr("in \"%1\" and its subfolders 1 level down").arg(name)
                                : tr("in \"%1\" and its subfolders %2 levels down")
                                      .arg(name, QString::number(levels));
        }
        text = tr("Search results: %1 (%2)").arg(text.isEmpty() ? tr("no items") : text, where);
    } else if (searching) {
        // The folders looked into for whether they hold images (M29-01):
        // that it goes on.
        const qsizetype total = navigator_.GetItems().size();
        const QString all = thumbnails_->IsLookingIntoFolders() ? tr("searching…")
                            : total == 1                        ? tr("1 item in all")
                                                                : tr("%1 items in all").arg(total);
        text = tr("Search results: %1 (%2)").arg(text.isEmpty() ? tr("no items") : text, all);
    }
    item_counts_->setText(text);
}

QString MainWindow::PartlySearched(const VfsPath& root, bool in_archive)
{
    // docs/milestones/M29-search-covers-sort.md, M29-20: what the location
    // is; a drive named as Windows names it, without the separator.
    if (in_archive && root.inner.isEmpty()) {
        return tr("search range limit reached: only part of archive \"%1\" was searched")
            .arg(root.GetName());
    }
    const QString& host = root.host;
    if (root.inner.isEmpty() && host.size() == 3 && host.at(0).isLetter() && host.at(1) == u':' &&
        host.at(2) == u'/') {
        return tr("search range limit reached: only part of drive \"%1\" was searched")
            .arg(host.left(2));
    }
    return tr("search range limit reached: only part of folder \"%1\" was searched")
        .arg(root.GetName());
}

void MainWindow::DoMouseAction(KeyContext mode, MouseInput input)
{
    const std::optional<KeyAction> action = settings_.GetMouseAction(mode, input);
    if (!action.has_value()) {
        return;  // none
    }
    QAction* qaction = FindAction(mode, *action);
    if (qaction != nullptr && qaction->isEnabled()) {
        qaction->trigger();
    }
}

QAction* MainWindow::FindAction(KeyContext mode, KeyAction action) const
{
    // The view's: the mode's own, and zooming in and out, the folders and the
    // animation, which work there by the global keys and their group's
    // (M26.5).
    QAction* view_action =
        mode == KeyContext::ReadingMode ? reading_->GetAction(action) : preview_->GetAction(action);
    if (view_action != nullptr) {
        return view_action;
    }
    if (const auto found = global_actions_.find(action); found != global_actions_.end()) {
        return found->second;
    }
    return file_actions_->GetAction(action);
}

void MainWindow::UpdateNavigationActions()
{
    // In the modes of pages, back and up return to the thumbnails.
    const bool preview = IsViewerMode();
    go_back_->setEnabled(preview || navigator_.CanGoBack());
    go_forward_->setEnabled(!preview && navigator_.CanGoForward());
    go_up_->setEnabled(preview || navigator_.CanGoUp());
    // Nothing to refresh, and no folders beside, before one is open.
    const bool open = !navigator_.GetLocation().host.isEmpty();
    refresh_->setEnabled(open);
    for (const KeyAction action : {KeyAction::NextFolder, KeyAction::PreviousFolder}) {
        thumbnails_->GetAction(action)->setEnabled(open);
    }
    // Nothing to reveal in the tree either (docs/milestones/M28.5-left-bar.md,
    // 設計重點 8.4): its menu's item, the panel's title not to be clicked.
    if (locate_ != nullptr) {
        locate_->setEnabled(open);
        folder_panel_->SetTitleClickable(open);
    }
}

std::optional<VfsPath> MainWindow::GetCurrentPath() const
{
    const VfsNode* node = thumbnails_->GetCurrentNode();
    return node != nullptr ? std::optional(node->path) : std::nullopt;
}

void MainWindow::OnOpenFile()
{
    QString patterns;
    for (const QString& extension : ImageExtensions() + ArchiveExtensions()) {
        patterns += QStringLiteral("*.%1 ").arg(extension);
    }
    const QString filters = tr("Images and archives (%1)").arg(patterns.trimmed()) +
                            QStringLiteral(";;") + tr("All files (*)");
    const QString file =
        QFileDialog::getOpenFileName(this, tr("Open File"), GetDialogFolder(), filters);
    if (!file.isEmpty()) {
        OpenPaths({file});
    }
}

void MainWindow::OnOpenFolder()
{
    const QString folder =
        QFileDialog::getExistingDirectory(this, tr("Open Folder"), GetDialogFolder());
    if (!folder.isEmpty()) {
        OpenPaths({folder});
    }
}

QString MainWindow::GetDialogFolder() const
{
    const QString current = navigator_.GetLocation().host;
    return current.isEmpty() ? QDir::homePath() : current;
}

void MainWindow::OnOpenLogFolder()
{
    const QString folder = paths_.GetLogDir();
    QDir().mkpath(folder);
    // A message when it cannot be opened (no file manager: WSL, M20-R4).
    SystemOpen::Open(this, folder, tr("The log folder could not be opened."));
}

void MainWindow::OnAbout()
{
    AboutDialog dialog(EnvironmentInfo::Collect(), paths_, this);
    dialog.exec();
}

bool MainWindow::AskToRestart(const QStringList& settings)
{
    QMessageBox box(QMessageBox::Question, tr("Restart Tsuzuku"), QString(), QMessageBox::NoButton,
                    this);
    // Lines that do not wrap, the settings on a line of their own: the box
    // is as wide as they need.
    box.setTextFormat(Qt::RichText);
    box.setText(tr("Restart Tsuzuku now?").toHtmlEscaped());
    box.setInformativeText(
        QStringLiteral("<p style=\"white-space: nowrap\">%1<br>%2</p>")
            .arg(tr("These settings take effect after a restart:").toHtmlEscaped(),
                 settings.join(tr(", ")).toHtmlEscaped()));
    QPushButton* now = box.addButton(tr("&Restart Now"), QMessageBox::AcceptRole);
    QPushButton* later = box.addButton(tr("&Later"), QMessageBox::RejectRole);
    box.setDefaultButton(now);
    box.setEscapeButton(later);
    box.exec();
    return box.clickedButton() == now;
}

void MainWindow::OnSettings()
{
    OpenSettings(false);
}

void MainWindow::OpenSettings(bool shortcuts_tab)
{
    SettingsDialog dialog(settings_, startup_language_, &shortcuts_, this);
    if (shortcuts_tab) {
        dialog.ShowShortcutsPage();
    }
    connect(&dialog, &SettingsDialog::SettingsChanged, this, &MainWindow::ApplySettings);
    // The thumbnails' searches and the folder tree's finds both (M29.5-07).
    dialog.SetSearchHistoryClear(
        !search_history_.GetEntries().isEmpty() || !tree_find_history_.GetEntries().isEmpty(),
        [this] {
            search_history_.Clear();
            tree_find_history_.Clear();
        });
    const QString language_before = settings_.GetLanguage();
    const int log_files_before = settings_.GetMaxLogFiles();
    settings_open_ = true;
    dialog.exec();
    settings_open_ = false;
    ApplySettings();  // the font size, if it changed

    // The settings that apply after a restart (M6.5-01): asked when one of
    // them was changed now, naming all that wait for it. Not while a file
    // operation runs in the background: closing would cancel it.
    const bool changed_now = settings_.GetLanguage() != language_before ||
                             settings_.GetMaxLogFiles() != log_files_before;
    QStringList waiting;
    if (EffectiveUiLanguage(settings_.GetLanguage()) != startup_language_) {
        waiting << tr("Language");
    }
    if (settings_.GetMaxLogFiles() != startup_max_log_files_) {
        waiting << tr("Log files kept");
    }
    if (changed_now && !waiting.isEmpty() && !file_actions_->IsBusy() && AskToRestart(waiting)) {
        qCInfo(lcApp) << "Restarting for the settings that apply after a restart";
        emit RestartRequested();
    }
}

void MainWindow::ApplySettings()
{
    // The theme and the font restyle and lay out every widget: only when
    // they changed.
    if (settings_.GetTheme() != applied_theme_) {
        applied_theme_ = settings_.GetTheme();
        ApplyTheme(applied_theme_);
    }
    if (!settings_open_ && settings_.GetFontSize() != applied_font_size_) {
        applied_font_size_ = settings_.GetFontSize();
        ApplyFontSize(applied_font_size_);
    }
    thumbnails_->SetThumbnailSize(settings_.GetThumbnailSize());        // nothing when the same
    show_filenames_->setChecked(settings_.GetShowFilenames());          // toggled only when not
    thumbnails_->SetFilenameFontSize(settings_.GetFilenameFontSize());  // at once (M6-02)
    if (settings_.GetSearchLevels() != subfolder_search_.GetLevels()) {
        toasts_->Remove(ThumbnailPanel::LimitNotice());  // walked again as far as set (M29-09)
    }
    thumbnails_->SetSearchLevels(settings_.GetSearchLevels());  // the walks from now on
    // Once the settings close: a lower count passed on the way, as the
    // slider is moved, does not drop the entries past it (docs/milestones/
    // M30-startup-history.md, 設計重點 3.1).
    if (!settings_open_) {
        history_.SetMaxEntries(settings_.GetReadingHistoryLimit());
    }
    debug_overlay_->setChecked(settings_.GetShowDebugOverlay());
    file_actions_->OnSettingsChanged();
    scheduler_->SetThreadCount(TaskScheduler::Lane::Read, settings_.GetReadThreadCount());
    scheduler_->SetThreadCount(TaskScheduler::Lane::Decode, settings_.GetThreadCount());
    scheduler_->SetMemoryBudget(qint64(settings_.GetDecodeMemoryLimitMb()) << 20);
    thumbnail_service_->SetMaxCacheBytes(qint64(settings_.GetThumbnailMemoryLimitMb()) << 20);
    preview_->SetCacheMaxBytes(qint64(settings_.GetPageMemoryLimitMb()) << 20);
    reading_->UpdateAnimationRoom();  // the cache is shared (M16.5)
    ArchiveDataCache::Instance().SetMaxBytes(qint64(settings_.GetArchiveMemoryLimitMb()) << 20);
    preview_->SetPreloadPages(settings_.GetPreloadPages());
    const qint64 max_pixels = qint64(settings_.GetMaxImageMegapixels()) * 1'000'000;
    if (max_pixels != image_loader_.GetMaxPixels()) {
        const bool raised = max_pixels > image_loader_.GetMaxPixels();
        image_loader_.SetMaxPixels(max_pixels);
        preview_->ClearCache();  // the pages that were too large may not be now
        if (raised) {
            // Nor the thumbnails: made again as they are asked for (M24).
            thumbnail_service_->ForgetFailures(LoadError::Reason::TooLarge);
        }
    }
    const ArchiveOptions archive_options{settings_.GetDetectFilenameEncoding(),
                                         settings_.GetFallbackFilenameEncoding()};
    if (!(archive_options == archives_.GetOptions())) {
        // The archives are opened again; the names in them, and so the paths
        // of the folders and pages in them, may change. In an archive: its
        // root, in the thumbnails. The history goes to the archives' roots.
        archives_.SetOptions(archive_options);
        const VfsPath location = navigator_.GetLocation();
        if (!location.inner.isEmpty() ||
            (!location.host.isEmpty() &&
             KindFromFileName(location.GetName()) == NodeKind::Archive)) {
            LeaveViewer();
        }
        navigator_.ResetPathsInArchives();
    }
    if (settings_.GetShowHiddenItems() != file_system_.GetShowHidden()) {
        // Listed again, with the hidden items or without (docs/milestones/
        // M29-search-covers-sort.md, 設計重點 6): the items or the pages, the
        // page shown kept or the one in its place; the folder tree's folders.
        file_system_.SetShowHidden(settings_.GetShowHiddenItems());
        folder_model_->RefreshListed(navigator_.GetLocation());
        thumbnails_->RefreshSubfolderSearch();  // what it found, walked again
        folder_images_check_.RecheckAll();      // the hidden images count or not (M29-01)
        // A hidden item selected, or the page shown, not kept listed as one
        // to select is (ContentNavigator): the one in its place (M28.5 文件
        // 的設計重點 13.5); the pages find it by their own path.
        const auto unless_hidden =
            [this](const std::optional<VfsPath>& path) -> std::optional<VfsPath> {
            for (const VfsNode& node : navigator_.GetItems()) {
                if (path && node.path == *path && node.hidden) {
                    return std::nullopt;
                }
            }
            return path;
        };
        if (IsPreviewMode()) {
            navigator_.Refresh(unless_hidden(preview_->GetPagePath()));
        } else if (IsReadingMode()) {
            navigator_.Refresh(unless_hidden(reading_->GetCurrentPath()));
        } else {
            navigator_.Refresh(unless_hidden(GetCurrentPath()));
        }
    }
    ApplyPreviewSettings();
    ApplyReadingSettings();
    // The left bar's panel as set (all restored to the defaults, M28.5).
    folder_panel_->GetPinAction()->setChecked(settings_.GetLeftPanelPinned());
    panel_width_ = settings_.GetLeftPanelWidth();
    UnfloatControlBars();  // auto-hidden or not, as they are now
    UpdateControlBars();
    UpdateLayoutMenu();
    // Only when the setting changed, so that --verbose stays until then.
    if (settings_.GetLogLevel() != applied_log_level_) {
        applied_log_level_ = settings_.GetLogLevel();
        Logger::SetLevel(applied_log_level_);
    }
    // The crash dumps, on or off from now on (M10).
    if (settings_.GetWriteCrashDump() != applied_write_crash_dump_) {
        applied_write_crash_dump_ = settings_.GetWriteCrashDump();
        if (applied_write_crash_dump_) {
            QString error;
            if (!CrashHandler::Install(paths_.GetLogDir(), Logger::GetCurrentFile(),
                                       CrashHandler::kDumpsKept, &error)) {
                qCInfo(lcApp).noquote() << "Crash dumps are not written:" << error;
            }
        } else {
            CrashHandler::Uninstall();
        }
    }
    ScheduleSave();
}

const TaskScheduler& MainWindow::GetScheduler() const
{
    return *scheduler_;
}

const ThumbnailService& MainWindow::GetThumbnailService() const
{
    return *thumbnail_service_;
}

}  // namespace tsuzuku
