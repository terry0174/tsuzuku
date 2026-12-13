#include "ui/ReadingPanel.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QContextMenuEvent>
#include <QEvent>
#include <QFont>
#include <QFontMetricsF>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QResizeEvent>
#include <QShowEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iterator>
#include <utility>

#include "core/AnimationSpeed.h"
#include "core/KeyboardShortcutManager.h"
#include "image/Resampler.h"
#include "ui/AnimationText.h"
#include "ui/ErrorText.h"
#include "ui/Icons.h"
#include "ui/PageErrorView.h"
#include "ui/WindowSight.h"
#include "vfs/ContentNavigator.h"

namespace tsuzuku {

namespace {

// A little more than a physical pixel's rounding: a view 0.5 logical pixels
// short of a whole physical pixel at 1.5 is not one short.
constexpr qreal kTolerance = 1e-6;
// ↓ and ↑ scroll a tenth of the view, at least this many logical pixels (as
// in the preview mode).
constexpr double kMinScrollStep = 20.0;
// Space scrolls a view but this part of it, which stays in view.
constexpr double kScreenOverlap = 0.1;
// A line of the wheel, in logical pixels: as in the web browsers on Windows,
// 100 for its 3 lines.
constexpr double kWheelLinePixels = 100.0 / 3.0;
// A glide goes a part of the rest of the way at each tick: about two-thirds
// of it in this long (the time constant of an exponential).
constexpr double kGlideMs = 40.0;
constexpr int kGlideTickMs = 16;
// From further than this many views, a glide starts this many views away.
constexpr qint64 kGlideViews = 2;
// Ctrl+= and Ctrl+- go to the next of these widths: by 10% up to the width
// that fits, then the preview mode's zoom steps (M14-01).
constexpr int kWidthSteps[] = {20, 30, 40, 50, 60, 70, 80, 90, 100, 125, 150, 200, 300, 400};
// The pull on past an end springs back in this long (docs/milestones/
// M27-display-and-switching.md, 設計重點 7.5); its timer ticks this often
// meanwhile, and while it is pulled (whether it is let go).
constexpr qint64 kSpringBackAnimationMs = 200;
constexpr int kPullTickMs = 16;
// The pull's progress bar: this many lines of the font wide, at most this
// part of the view's width; a fifth of a line high, at least this many
// logical pixels; its track the text's colour at this opacity.
constexpr qreal kPullBarLines = 12;
constexpr qreal kPullBarMaxWidth = 0.6;
constexpr qreal kPullBarMinHeight = 4;
constexpr float kPullTrackOpacity = 0.25F;
// The animation's page at another size (the window's edge dragged): its
// frames made again once the size has rested this long, as the preview
// mode's pages (M12).
constexpr int kRetargetDelayMs = 100;
// The end block: this many lines of its font high.
constexpr qreal kEndLines = 6;
// The page width's menu, before and after 100% (docs/milestones/
// M14-reading-mode.md, 圖 4; those wider, M14-01).
constexpr int kMenuWidthsWider[] = {200, 150};
constexpr int kMenuWidths[] = {90, 80, 70, 60, 50};
// The debug overlay's lines again this often while it is shown; the frames
// per second over this long.
constexpr int kOverlayIntervalMs = 250;
constexpr qint64 kFrameWindowMs = 1000;

}  // namespace

ReadingPanel::ReadingPanel(ContentNavigator& navigator, const ImageLoader& loader,
                           TaskScheduler& scheduler, std::shared_ptr<ImageCache> cache,
                           QWidget* parent)
    : QAbstractScrollArea(parent),
      navigator_(navigator),
      loader_(loader, scheduler),
      scanner_(loader, scheduler),
      cache_(cache ? std::move(cache) : std::make_shared<ImageCache>())
{
    setObjectName(QStringLiteral("readingPanel"));
    setFrameShape(QFrame::NoFrame);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    connect(&navigator_, &ContentNavigator::LocationChanged, this,
            &ReadingPanel::OnLocationChanged);
    connect(&navigator_, &ContentNavigator::ItemsReady, this, &ReadingPanel::OnItemsReady);
    connect(&navigator_, &ContentNavigator::SiblingFound, this, &ReadingPanel::OnSiblingFound);
    connect(&navigator_, &ContentNavigator::FolderNotFound, this, &ReadingPanel::OnFolderNotFound);
    connect(&navigator_, &ContentNavigator::FolderSearchCanceled, this,
            &ReadingPanel::OnFolderSearchCanceled);
    // Its listing counts as loading (IsLoading()): told when it starts and
    // ends, as the window asks (code review).
    connect(&navigator_, &ContentNavigator::BusyChanged, this, &ReadingPanel::CheckLoading);
    connect(&scanner_, &PageSizeScanner::ShapesRead, this, &ReadingPanel::OnShapesRead);
    connect(&loader_, &ReadingLoader::PageLoaded, this, &ReadingPanel::OnPageLoaded);
    connect(&loader_, &ReadingLoader::BandScaled, this, &ReadingPanel::OnBandScaled);
    sight_ = new WindowSight(this);
    connect(sight_, &WindowSight::Changed, this, &ReadingPanel::OnSightChanged);
    player_ = std::make_unique<AnimationPlayer>(loader, scheduler);
    retarget_delay_.setSingleShot(true);
    retarget_delay_.setInterval(kRetargetDelayMs);
    connect(&retarget_delay_, &QTimer::timeout, this, [this] {
        if (IsAnimated()) {
            player_->SetTarget(GetFrameTarget(animation_page_));
        }
    });
    connect(player_.get(), &AnimationPlayer::FrameChanged, this,
            &ReadingPanel::OnAnimationFrameChanged);
    connect(player_.get(), &AnimationPlayer::StateChanged, this, [this] {
        UpdateAnimationActions();
        emit AnimationChanged();
    });
    connect(player_.get(), &AnimationPlayer::IndicatorChanged, this,
            &ReadingPanel::AnimationWaitingChanged);
    connect(player_.get(), &AnimationPlayer::TooSlowToPlay, this,
            &ReadingPanel::OnAnimationTooSlow);
    // Damaged (docs/milestones/M24-core-fixes.md, M24-01): told each time it
    // is found, and listed with the errors once.
    connect(player_.get(), &AnimationPlayer::Damaged, this,
            [this](const LoadError& error, int frames_played) {
                emit NoticeShown(AnimationDamageText(error, frames_played));
                emit PageFailed(error);
            });
    // The frames playing count with the pages (M12, 記憶體與快取).
    connect(player_.get(), &AnimationPlayer::BytesChanged, this,
            [this] { cache_->SetReserved(player_->GetBytes()); });
    scroll_timer_.setTimerType(Qt::PreciseTimer);
    scroll_timer_.setInterval(kGlideTickMs);
    connect(&scroll_timer_, &QTimer::timeout, this, &ReadingPanel::OnScrollTick);
    pull_clock_.start();
    pull_timer_.setTimerType(Qt::PreciseTimer);
    pull_timer_.setInterval(kPullTickMs);
    connect(&pull_timer_, &QTimer::timeout, this, &ReadingPanel::OnPullTick);
    overlay_ = new DebugOverlay(viewport());
    overlay_->hide();
    measure_ = new PageErrorView(viewport());
    measure_->hide();
    overlay_timer_.setInterval(kOverlayIntervalMs);
    connect(&overlay_timer_, &QTimer::timeout, this, &ReadingPanel::UpdateDebugOverlay);
    frame_clock_.start();
    pages_ = navigator_.GetImages();
    UpdateLayoutOptions();
    UpdateLayout();
}

void ReadingPanel::SetShortcuts(KeyboardShortcutManager& shortcuts)
{
    const auto make = [this, &shortcuts](KeyAction action, auto handler) {
        QAction* qaction = shortcuts.CreateAction(KeyContext::ReadingMode, action, this);
        addAction(qaction);
        connect(qaction, &QAction::triggered, this, handler);
        actions_[action] = qaction;
        return qaction;
    };
    // Esc, PageDown and PageUp were fixed keys before M26, as in the preview
    // mode. Zooming in and out and the folders with the global keys, the
    // animation with its group's (M26.5).
    make(KeyAction::LeaveMode, &ReadingPanel::LeaveRequested);
    make(KeyAction::ScrollDown, &ReadingPanel::ScrollDown);
    make(KeyAction::ScrollUp, &ReadingPanel::ScrollUp);
    make(KeyAction::PageDown, &ReadingPanel::ScreenDown);
    make(KeyAction::PageUp, &ReadingPanel::ScreenUp);
    make(KeyAction::ScrollToTop, &ReadingPanel::ScrollToTop)->setText(tr("Fi&rst Page"));
    make(KeyAction::ScrollToBottom, &ReadingPanel::ScrollToBottom)->setText(tr("&Last Page"));
    make(KeyAction::NextImage, &ReadingPanel::NextPage)->setText(tr("&Next Page"));
    make(KeyAction::PreviousImage, &ReadingPanel::PreviousPage)->setText(tr("&Previous Page"));
    make(KeyAction::GoToPage, &ReadingPanel::GoToPageRequested)->setText(tr("&Go to Page"));
    make(KeyAction::NextFolder, &ReadingPanel::NextFolder)->setText(tr("Next F&older"));
    make(KeyAction::PreviousFolder, &ReadingPanel::PreviousFolder)->setText(tr("Previous Fol&der"));
    make(KeyAction::SwitchInterpolation, &ReadingPanel::InterpolationCycleRequested);
    make(KeyAction::ZoomIn, &ReadingPanel::ZoomIn)->setText(tr("Zoom &In"));
    make(KeyAction::ZoomOut, &ReadingPanel::ZoomOut)->setText(tr("Zoom &Out"));
    make(KeyAction::InputZoom, &ReadingPanel::ZoomInputRequested)
        ->setText(tr("&Type In the Width…"));
    make(KeyAction::ToggleControlBars, &ReadingPanel::ControlBarsToggleRequested)
        ->setText(tr("Show or Hide the &Control Bars"));
    // The animation playing (docs/milestones/M16.5-loading-and-reading-animation.md,
    // 閱讀模式的動畫), as in the preview mode.
    make(KeyAction::ToggleAnimation, &ReadingPanel::ToggleAnimation);
    make(KeyAction::NextFrame, &ReadingPanel::NextAnimationFrame)->setText(tr("&Next Frame"));
    make(KeyAction::PreviousFrame, &ReadingPanel::PreviousAnimationFrame)
        ->setText(tr("P&revious Frame"));
    make(KeyAction::SpeedUpAnimation, [this] { ChangeAnimationSpeed(1); })->setText(tr("&Faster"));
    make(KeyAction::SlowDownAnimation, [this] {
        ChangeAnimationSpeed(-1);
    })->setText(tr("S&lower"));
    make(KeyAction::ResetAnimationSpeed, [this] {
        ChooseAnimationSpeed(1.0);
    })->setText(tr("Rese&t Speed"));
    QAction* autoplay = make(KeyAction::ToggleAnimationAutoplay, [this](bool checked) {
        SetAnimationAutoplay(checked);
        emit NoticeShown(checked ? tr("Autoplay: on") : tr("Autoplay: off"));
        emit AnimationSettingsChanged();
    });
    autoplay->setText(tr("&Autoplay"));
    autoplay->setIcon(ThemedIcon(QStringLiteral("autoplay")));
    QAction* loop = make(KeyAction::ToggleAnimationLoop, [this](bool checked) {
        SetAnimationLoop(checked);
        emit NoticeShown(checked ? tr("Loop: on") : tr("Loop: off"));
        emit AnimationSettingsChanged();
    });
    loop->setText(tr("L&oop"));
    loop->setIcon(ThemedIcon(QStringLiteral("loop")));
    for (QAction* action : {autoplay, loop}) {
        action->setCheckable(true);
    }
    UpdateAnimationActions();

    // The page width's menu: fitting (Ctrl+0) is its 100%.
    width_actions_ = new QActionGroup(this);
    const auto width = [this](int percent) {
        auto* action = new QAction(QStringLiteral("%1%").arg(percent), width_actions_);
        action->setObjectName(QStringLiteral("actionPageWidth%1").arg(percent));
        action->setCheckable(true);
        connect(action, &QAction::triggered, this,
                [this, percent] { ChooseWidthPercent(percent); });
    };
    QAction* original = make(KeyAction::ZoomOriginal, &ReadingPanel::ChooseOriginalSize);
    original->setText(tr("&Original Size"));
    original->setCheckable(true);
    width_actions_->addAction(original);
    make(KeyAction::SwitchDisplayMode, &ReadingPanel::ToggleOriginalSize)
        ->setText(tr("&Toggle the Original Size"));
    for (const int percent : kMenuWidthsWider) {
        width(percent);
    }
    QAction* fit = make(KeyAction::ZoomFit, &ReadingPanel::ZoomFit);
    fit->setText(tr("&100% (Window Width)"));
    fit->setCheckable(true);
    width_actions_->addAction(fit);
    for (const int percent : kMenuWidths) {
        width(percent);
    }
    UpdateWidthActions();

    // The end block names the key of the next folder, as it is.
    const auto show_key = [this] {
        SetNextFolderKey(
            GetAction(KeyAction::NextFolder)->shortcut().toString(QKeySequence::NativeText));
    };
    show_key();
    // Global, the animation's in their group (M26.5).
    connect(&shortcuts, &KeyboardShortcutManager::ShortcutChanged, this,
            [this, show_key](KeyContext context, KeyAction action) {
                if (context == KeyContext::Global && action == KeyAction::NextFolder) {
                    show_key();
                }
                if (context == KeyContext::Animation) {
                    UpdateAnimationActions();  // the keys in the toolbar's tooltips
                }
            });
}

QAction* ReadingPanel::GetAction(KeyAction action) const
{
    const auto it = actions_.find(action);
    return it != actions_.end() ? it->second : nullptr;
}

QList<QAction*> ReadingPanel::GetWidthActions() const
{
    return width_actions_ != nullptr ? width_actions_->actions() : QList<QAction*>();
}

void ReadingPanel::ShowPage(const VfsPath& path)
{
    active_ = true;
    // This page, not the first of a folder gone to past the end, once it is
    // listed (M23, as the preview mode does).
    if (opening_folder_) {
        opening_folder_ = false;  // first: not waited for (OnFolderSearchCanceled())
        navigator_.CancelFolderSearch();
    }
    const int index = IndexOf(path);
    if (index < 0) {
        wanted_ = path;  // once listed
        CheckLoading();
        return;
    }
    wanted_ = VfsPath();
    scanner_.Scan(pages_, index, /*animated_too=*/false);
    UpdateLayout();
    GoToPage(index);
    LookUpNextFolder();
}

void ReadingPanel::Clear()
{
    CloseAnimation();
    active_ = false;
    wanted_ = VfsPath();
    jumped_ = -1;
    // No current page until it is shown again (M22): the pages may change
    // meanwhile, and the main window reads them by it when the reading mode
    // is entered again, before a page is shown. Not told: it is being left.
    current_ = -1;
    current_path_ = VfsPath();
    const bool was_loading = loading_;
    loading_ = false;
    StopScrolling();
    pull_.Reset();
    spring_start_ = -1;
    pull_timer_.stop();
    pull_shown_ = {};
    if (opening_folder_) {
        opening_folder_ = false;
        navigator_.CancelFolderSearch();  // not to go there in another mode
    }
    next_folder_.reset();
    previous_folder_.reset();
    loader_.Cancel();
    scanner_.Stop();
    loaded_.clear();
    asked_.clear();
    bands_.clear();
    UpdateErrorViews();
    cache_->SetKept({});
    viewport()->update();
    if (was_loading) {
        emit LoadingChanged();
    }
}

void ReadingPanel::GoToPage(int index)
{
    if (index < 0 || index >= GetPageCount()) {
        return;
    }
    StopScrolling();
    scrolling_down_ = true;  // read on from there
    scroll_ = layout_.ClampScroll(layout_.GetPageTop(index));
    jumped_ = index;
    jumped_scroll_ = scroll_;
    UpdateView();
}

VfsPath ReadingPanel::GetCurrentPath() const
{
    return current_ >= 0 && current_ < GetPageCount() ? pages_.at(current_).path : VfsPath();
}

void ReadingPanel::SetWidthPercent(int percent)
{
    width_percent_ =
        std::clamp(percent, ReadingLayout::kMinWidthPercent, ReadingLayout::kMaxWidthPercent);
    UpdateLayoutOptions();
    UpdateView();
    UpdateWidthActions();
}

void ReadingPanel::ZoomIn()
{
    const int from = GetShownWidthPercent();
    for (const int step : kWidthSteps) {
        if (step > from) {
            ChooseWidthPercent(step);
            return;
        }
    }
    if (original_size_) {
        ChooseWidthPercent(ReadingLayout::kMaxWidthPercent);
    }
}

void ReadingPanel::ZoomOut()
{
    const int from = GetShownWidthPercent();
    for (auto step = std::rbegin(kWidthSteps); step != std::rend(kWidthSteps); ++step) {
        if (*step < from) {
            ChooseWidthPercent(*step);
            return;
        }
    }
    if (original_size_) {
        ChooseWidthPercent(ReadingLayout::kMinWidthPercent);
    }
}

void ReadingPanel::SetOriginalSize(bool original)
{
    if (original == original_size_) {
        return;
    }
    original_size_ = original;
    UpdateLayoutOptions();
    UpdateView();
    UpdateWidthActions();
}

void ReadingPanel::ChooseOriginalSize()
{
    if (!original_size_) {
        SetOriginalSize(true);
        emit WidthPercentChanged();
    }
    UpdateWidthActions();  // checked again when chosen again
}

void ReadingPanel::ToggleOriginalSize()
{
    if (original_size_) {
        ChooseWidthPercent(width_percent_);
    } else {
        ChooseOriginalSize();
    }
}

void ReadingPanel::SetShrinkOnly(bool shrink_only)
{
    if (shrink_only == shrink_only_) {
        return;
    }
    shrink_only_ = shrink_only;
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetPageBackground(const PageBackground& background)
{
    if (background == background_) {
        return;
    }
    background_ = background;
    // Those shown, those kept to be shown again, and the one that measures.
    const QColor text = GetErrorTextColor();
    for (PageErrorView* view :
         viewport()->findChildren<PageErrorView*>(Qt::FindDirectChildrenOnly)) {
        view->SetTextColor(text);
    }
    viewport()->update();
}

PageColors ReadingPanel::GetPageColors() const
{
    return ColorsOfPages(background_.GetColor(), palette());
}

QColor ReadingPanel::GetErrorTextColor() const
{
    return background_.GetColor() ? GetPageColors().text : QColor();
}

int ReadingPanel::GetShownWidthPercent() const
{
    if (!original_size_) {
        return width_percent_;
    }
    const int page = std::max(current_, 0);
    if (page >= GetPageCount() || layout_.GetFitWidth() <= 0) {
        return ReadingLayout::kFitWidthPercent;
    }
    return std::clamp(
        static_cast<int>(std::lround(100.0 * layout_.GetPageWidth(page) / layout_.GetFitWidth())),
        ReadingLayout::kMinWidthPercent, ReadingLayout::kMaxWidthPercent);
}

void ReadingPanel::ZoomFit()
{
    ChooseWidthPercent(ReadingLayout::kFitWidthPercent);
}

void ReadingPanel::ChooseWidthPercent(int percent)
{
    const int before = width_percent_;
    const bool was_original = original_size_;
    original_size_ = false;  // a width chosen (M14-01)
    SetWidthPercent(percent);
    if (width_percent_ != before || was_original) {
        emit WidthPercentChanged();
    }
}

void ReadingPanel::SetMaxWidth(int pixels)
{
    max_width_ = std::max(pixels, 0);
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetPageGap(int pixels)
{
    gap_ = std::max(pixels, 0);
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::SetInterpolation(Interpolation interpolation)
{
    if (interpolation == loader_.GetInterpolation()) {
        return;
    }
    loader_.SetInterpolation(interpolation);
    UpdateView();  // scaled with it again
}

void ReadingPanel::SetPreloadPages(int pages)
{
    preload_pages_ = std::max(pages, 0);
    UpdateView();
}

void ReadingPanel::SetScroll(qint64 scroll)
{
    StopScrolling();
    scroll = layout_.ClampScroll(scroll);
    if (scroll != scroll_) {
        scrolling_down_ = scroll > scroll_;
    }
    scroll_ = scroll;
    UpdateView();
}

void ReadingPanel::SetScrollX(qint64 scroll_x)
{
    scroll_x_ = layout_.ClampScrollX(scroll_x);
    UpdateView();
}

qint64 ReadingPanel::GetScrollTarget() const
{
    return scroll_timer_.isActive() ? target_ : scroll_;
}

void ReadingPanel::ScrollDown()
{
    if (!GoOnPastEnd(1, static_cast<double>(GetScrollStep()) / GetRatio())) {
        ScrollBy(GetScrollStep());
    }
}

void ReadingPanel::ScrollUp()
{
    if (!GoOnPastEnd(-1, static_cast<double>(GetScrollStep()) / GetRatio())) {
        ScrollBy(-GetScrollStep());
    }
}

void ReadingPanel::ScreenDown()
{
    if (!GoOnPastEnd(1, static_cast<double>(GetScreenStep()) / GetRatio())) {
        ScrollBy(GetScreenStep());
    }
}

void ReadingPanel::ScreenUp()
{
    if (!GoOnPastEnd(-1, static_cast<double>(GetScreenStep()) / GetRatio())) {
        ScrollBy(-GetScreenStep());
    }
}

void ReadingPanel::ScrollToTop()
{
    JumpTo(0, 0);
}

void ReadingPanel::ScrollToBottom()
{
    JumpTo(GetPageCount() - 1, layout_.GetEndTop() - GetViewHeight());
}

void ReadingPanel::NextPage()
{
    // Past the end, a page pulls as a screen does.
    if (GoOnPastEnd(1, static_cast<double>(GetScreenStep()) / GetRatio())) {
        return;
    }
    // The next page's top; from the last page, the end.
    const qint64 from = GetScrollTarget();
    JumpTo(std::min(layout_.GetPageAt(from) + 1, GetPageCount() - 1),
           layout_.GetNextPageScroll(from));
}

void ReadingPanel::PreviousPage()
{
    if (GoOnPastEnd(-1, static_cast<double>(GetScreenStep()) / GetRatio())) {
        return;
    }
    // This page's top; at its top, the one before's.
    const qint64 from = GetScrollTarget();
    const int page = layout_.GetPageAt(from);
    JumpTo(page >= 0 && from > layout_.GetPageTop(page) ? page : std::max(page - 1, 0),
           layout_.GetPreviousPageScroll(from));
}

void ReadingPanel::SetSmoothScrolling(bool smooth)
{
    smooth_scrolling_ = smooth;
    if (!smooth && scroll_timer_.isActive()) {
        SetScroll(target_);  // where it went, at once
    }
}

void ReadingPanel::SetAtLastPage(AtLastPage at_last_page)
{
    if (at_last_page == at_last_page_) {
        return;
    }
    at_last_page_ = at_last_page;
    if (!pages_.isEmpty()) {
        LookUpNextFolder();
    }
    viewport()->update();
}

void ReadingPanel::SetNextFolderKey(const QString& key)
{
    next_folder_key_ = key;
    viewport()->update();
}

QString ReadingPanel::GetEndText() const
{
    QString text = tr("This is the last page");
    switch (at_last_page_) {
        case AtLastPage::NextFolder:
            if (!next_folder_) {
                break;  // being found
            }
            text += QLatin1Char('\n');
            if (!next_folder_->folder) {
                text += SiblingNotFoundText(1, *next_folder_);
            } else if (next_folder_key_.isEmpty()) {
                text += tr("Next: %1 (keep scrolling down)").arg(next_folder_->folder->GetName());
            } else {
                text += tr("Next: %1 (%2, or keep scrolling down)")
                            .arg(next_folder_->folder->GetName(), next_folder_key_);
            }
            break;
        case AtLastPage::FirstPage:
            text += QLatin1Char('\n') + tr("Keep scrolling down to go back to the first page");
            break;
        case AtLastPage::Stay:
            break;
    }
    return text;
}

QString ReadingPanel::GetStartText() const
{
    if (previous_folder_ && previous_folder_->folder) {
        return tr("Keep scrolling up to go to the previous folder: %1")
            .arg(previous_folder_->folder->GetName());
    }
    return tr("Keep scrolling up to go to the previous folder");  // being found
}

bool ReadingPanel::IsResting() const
{
    return !IsGliding() && pull_.IsPaused(Now());
}

void ReadingPanel::NextFolder()
{
    GoToFolder(1);
}

void ReadingPanel::PreviousFolder()
{
    GoToFolder(-1);
}

const LoadedPage* ReadingPanel::GetLoadedPage(int page) const
{
    const auto it = loaded_.constFind(page);
    return it != loaded_.cend() ? &*it : nullptr;
}

bool ReadingPanel::HasBand(int page, int band) const
{
    const auto it = bands_.constFind(page);
    return it != bands_.cend() && it->images.contains(band);
}

bool ReadingPanel::IsLoading() const
{
    if (!active_) {
        return false;
    }
    if (!wanted_.host.isEmpty() || opening_folder_ || navigator_.IsListing()) {
        return true;
    }
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        if (!loaded_.contains(page)) {
            return true;
        }
    }
    return false;
}

int ReadingPanel::GetPageAt(const QPoint& pos) const
{
    const QPointF in_view = QPointF(pos - GetViewRect().topLeft());
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        if (GetPageRect(page).contains(in_view)) {
            return page;
        }
    }
    return -1;
}

void ReadingPanel::SetDebugOverlayVisible(bool visible)
{
    overlay_visible_ = visible;
    overlay_->setVisible(visible);
    if (visible) {
        overlay_timer_.start();
        UpdateDebugOverlay();
    } else {
        overlay_timer_.stop();
        frame_times_.clear();  // counted while it is shown
    }
}

DebugOverlay::ReadingInfo ReadingPanel::GetDebugInfo() const
{
    DebugOverlay::ReadingInfo info;
    info.current = current_;
    info.page_count = GetPageCount();
    info.width_percent = width_percent_;
    info.original_size = original_size_;
    info.column_width = original_size_ ? layout_.GetContentWidth() : layout_.GetColumnWidth();
    info.scroll = scroll_;
    info.max_scroll = layout_.GetMaxScroll();
    // The frames drawn having moved, in the last second.
    DropOldFrames();
    info.frames_per_second = static_cast<int>(frame_times_.size());
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        DebugOverlay::ReadingPage shown;
        shown.index = page;
        const LoadedPage* loaded = GetLoadedPage(page);
        if (loaded == nullptr) {
            shown.loading = true;
        } else if (loaded->error) {
            shown.failed = true;
        } else {
            shown.source = from_cache_.contains(page) ? DebugOverlay::Source::Cache
                                                      : DebugOverlay::Source::Read;
            shown.read_ms = loaded->read_ms;
            shown.decode_ms = loaded->decode_ms;
            shown.scale_ms = loaded->scale_ms;
            shown.scaled = !loaded->scaled.isNull();
            if (const auto bands = bands_.constFind(page); bands != bands_.cend()) {
                shown.bands = static_cast<int>(bands->images.size());
                shown.band_count = ReadingLoader::GetBandCount(bands->size);
            }
        }
        info.pages.append(shown);
    }
    info.sizes_read = DebugOverlay::SizesRead{scanner_.GetReadCount(), GetPageCount()};
    info.preload_pages = preload_pages_;
    info.page_cache =
        DebugOverlay::CacheUsage{cache_->GetBytes(), cache_->GetMaxBytes(), cache_->GetCount()};
    return info;
}

void ReadingPanel::KeepPagePlace(bool keep)
{
    if (keep == kept_place_.has_value()) {
        return;
    }
    if (keep) {
        kept_place_ = QRect(viewport()->mapTo(window(), QPoint(0, 0)), viewport()->size());
    } else {
        kept_place_.reset();
    }
    UpdateLayoutOptions();
    UpdateView();
}

void ReadingPanel::Reload()
{
    reported_.clear();
    error_heights_.clear();
    loader_.Cancel();
    cache_->Clear();
    loaded_.clear();
    asked_.clear();
    bands_.clear();
    UpdateErrorViews();
    UpdateView();
}

void ReadingPanel::contextMenuEvent(QContextMenuEvent* event)
{
    // The right button doing an action (M26): the menu with Shift only.
    if (event->reason() == QContextMenuEvent::Mouse && !right_button_opens_menu_ &&
        !event->modifiers().testFlag(Qt::ShiftModifier)) {
        event->accept();
        return;
    }
    // From the keyboard (the menu key, Shift+F10): in the middle of the view.
    emit ContextMenuRequested(event->reason() == QContextMenuEvent::Keyboard
                                  ? viewport()->mapToGlobal(viewport()->rect().center())
                                  : event->globalPos());
    event->accept();
}

void ReadingPanel::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton) {
        // Pressed, as the side buttons (M26).
        emit MouseActionRequested(MouseInput::MiddleClick);
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QAbstractScrollArea::mousePressEvent(event);
        return;
    }
    // Held where it is: the current page is there (M23: still the page a
    // jump glided to).
    const bool gliding = IsGliding();
    StopScrolling();
    if (gliding) {
        UpdateView();
    }
    pressed_ = true;
    dragging_ = false;
    press_position_ = event->globalPosition();
    drag_y_ = press_position_.y();
    drag_rest_ = 0;
    drag_x_ = press_position_.x();
    drag_rest_x_ = 0;
    event->accept();
}

void ReadingPanel::mouseMoveEvent(QMouseEvent* event)
{
    if (pressed_ && !event->buttons().testFlag(Qt::LeftButton)) {
        // Let go where the panel did not see it (a dialog came up while it
        // was held): the mouse only moves over it now.
        pressed_ = false;
        dragging_ = false;
        UpdateCursor();
    }
    if (!pressed_) {
        QAbstractScrollArea::mouseMoveEvent(event);
        return;
    }
    // Moved as far as the system says, a drag: the column follows the mouse
    // from where it was pressed.
    const QPointF position = event->globalPosition();
    if (!dragging_ &&
        (position - press_position_).manhattanLength() >= QApplication::startDragDistance()) {
        dragging_ = true;
        UpdateCursor();
    }
    if (dragging_) {
        // By as much as it moved since: the pages above may change their size
        // meanwhile, and the view stays on what it shows.
        const double moved = (drag_y_ - position.y()) * GetRatio() + drag_rest_;
        const qint64 step = std::llround(moved);
        drag_rest_ = moved - static_cast<double>(step);
        drag_y_ = position.y();
        // Across too, when wider than the view (M14-01).
        const double across = (drag_x_ - position.x()) * GetRatio() + drag_rest_x_;
        const qint64 step_x = std::llround(across);
        drag_rest_x_ = across - static_cast<double>(step_x);
        drag_x_ = position.x();
        if (step_x != 0 && layout_.GetMaxScrollX() > 0) {
            scroll_x_ = layout_.ClampScrollX(scroll_x_ + step_x);
            if (step == 0) {
                UpdateView();
            }
        }
        if (step != 0) {
            SetScroll(scroll_ + step);
        }
    }
    event->accept();
}

void ReadingPanel::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::RightButton && !right_button_opens_menu_ &&
        !event->modifiers().testFlag(Qt::ShiftModifier)) {
        // When the menu would come on Windows (M26).
        emit MouseActionRequested(MouseInput::RightClick);
        event->accept();
        return;
    }
    if (event->button() != Qt::LeftButton || !pressed_) {
        QAbstractScrollArea::mouseReleaseEvent(event);
        return;
    }
    // Where it is: no inertia (docs/milestones/M14-reading-mode.md, 捲動).
    pressed_ = false;
    dragging_ = false;
    UpdateCursor();
    event->accept();
}

void ReadingPanel::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton) {
        mousePressEvent(event);  // the second of two quick presses
        return;
    }
    if (event->button() != Qt::LeftButton) {
        QAbstractScrollArea::mouseDoubleClickEvent(event);
        return;
    }
    event->accept();
    emit MouseActionRequested(MouseInput::DoubleClick);
}

void ReadingPanel::wheelEvent(QWheelEvent* event)
{
    event->accept();
    if (event->modifiers().testFlag(Qt::ControlModifier)) {
        // A step for each step of the wheel; a touchpad's small steps add up
        // to one. Away from the user (a positive delta) is wider.
        zoom_delta_ += event->angleDelta().y();
        const int steps = zoom_delta_ / QWheelEvent::DefaultDeltasPerStep;
        zoom_delta_ -= steps * QWheelEvent::DefaultDeltasPerStep;
        for (int i = 0; i < std::abs(steps); ++i) {
            if (steps > 0) {
                ZoomIn();
            } else {
                ZoomOut();
            }
        }
        return;
    }
    // Across (M14-01): a wheel, a touchpad across, or the wheel with Shift
    // when the pages are wider than the view (else down, as without it);
    // at once, by the steps of the wheel.
    QPoint angle = event->angleDelta();
    QPoint pixels = event->pixelDelta();
    if (event->modifiers().testFlag(Qt::ShiftModifier) && angle.x() == 0 && pixels.x() == 0 &&
        layout_.GetMaxScrollX() > 0) {
        angle = QPoint(angle.y(), 0);
        pixels = QPoint(pixels.y(), 0);
    }
    if (angle.x() != 0 || pixels.x() != 0) {
        constexpr double kDeltasPerStep = QWheelEvent::DefaultDeltasPerStep;
        const qint64 across =
            pixels.x() != 0 ? std::llround(pixels.x() * GetRatio())
                            : std::llround(static_cast<double>(angle.x()) *
                                           static_cast<double>(GetWheelStep()) / kDeltasPerStep);
        if (layout_.GetMaxScrollX() > 0) {
            scroll_x_ = layout_.ClampScrollX(scroll_x_ - across);
            UpdateView();
        }
        if (angle.y() == 0 && pixels.y() == 0) {
            return;
        }
    }
    // A touchpad that scrolls by itself (macOS, Wayland), its gesture's
    // events with a phase: its pixels, at once; at the end, on as the wheel
    // goes on. A wheel's pixels (Wayland gives them too, M19) go by its
    // steps below, as on Windows.
    if (!pixels.isNull() && (event->phase() != Qt::NoScrollPhase || angle.y() == 0)) {
        if (pixels.y() != 0 && !GoOnPastEnd(pixels.y() < 0 ? 1 : -1, std::abs(pixels.y()))) {
            SetScroll(scroll_ - std::llround(pixels.y() * GetRatio()));
        }
        return;
    }
    // Towards the user (a negative delta) is down; a touchpad's small steps
    // scroll a part of a step.
    if (const int delta = angle.y(); delta != 0) {
        constexpr double kDeltasPerStep = QWheelEvent::DefaultDeltasPerStep;
        const double up =
            static_cast<double>(delta) * static_cast<double>(GetWheelStep()) / kDeltasPerStep;
        if (!GoOnPastEnd(delta < 0 ? 1 : -1, std::abs(up) / GetRatio())) {
            ScrollBy(std::llround(-up));
        }
    }
}

void ReadingPanel::paintEvent(QPaintEvent* event)
{
    QPainter painter(viewport());
    const PageColors colors = GetPageColors();
    painter.fillRect(event->rect(), colors.background);
    if (scroll_ != last_painted_scroll_) {
        // Drawn having moved: a frame of the scrolling, for the debug overlay
        // while it is shown (code review: not kept without end meanwhile).
        last_painted_scroll_ = scroll_;
        if (overlay_visible_) {
            frame_times_.append(frame_clock_.elapsed());
            DropOldFrames();
        }
    }
    painter.translate(GetViewRect().topLeft());
    // The pages in what is drawn again only: a frame of an animation is its
    // page's rectangle (code review: every page in view was drawn).
    const QRectF exposed = QRectF(event->rect()).translated(-GetViewRect().topLeft());
    const qint64 drawn = GetDrawnScroll();
    const auto [first, last] = layout_.GetPagesBetween(drawn, drawn + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        const QRectF rect = GetPageRect(page);
        if (rect.intersects(exposed)) {
            DrawPage(painter, page, rect, colors);
        }
    }
    DrawEnd(painter, colors);
    DrawPull(painter, colors);
}

void ReadingPanel::resizeEvent(QResizeEvent* event)
{
    QAbstractScrollArea::resizeEvent(event);
    UpdateLayoutOptions();
    UpdateView();
}

bool ReadingPanel::event(QEvent* event)
{
    if (event->type() == QEvent::DevicePixelRatioChange) {
        error_heights_.clear();
        UpdateLayoutOptions();  // as PreviewPanel does (code review)
        UpdateView();
    }
    return QAbstractScrollArea::event(event);
}

void ReadingPanel::changeEvent(QEvent* event)
{
    QAbstractScrollArea::changeEvent(event);
    if (event->type() == QEvent::FontChange) {
        error_heights_.clear();
        UpdateLayoutOptions();
        UpdateView();
    }
}

void ReadingPanel::scrollContentsBy(int /*dx*/, int /*dy*/)
{
    // No scroll bars: nothing scrolls the viewport but the panel.
}

void ReadingPanel::OnLocationChanged()
{
    StopScrolling();
    // The pages go, and the pull with them (the folder pulled to, M27).
    pull_.Reset();
    spring_start_ = -1;
    pull_timer_.stop();
    pull_shown_ = {};
    CloseAnimation();  // its page still listed: its frames kept with it
    pages_.clear();
    loaded_.clear();
    asked_.clear();
    bands_.clear();
    UpdateErrorViews();
    reported_.clear();  // the errors of the location left are cleared too
    next_folder_.reset();
    previous_folder_.reset();
    jumped_ = -1;
    loader_.Cancel();
    scanner_.Stop();
    layout_.SetPages({});
    scroll_ = 0;
    SetMiddleAcross(0.5);
    current_path_ = VfsPath();
    if (current_ != -1) {
        current_ = -1;
        emit CurrentPageChanged();
    }
    viewport()->update();
}

void ReadingPanel::OnItemsReady()
{
    StopScrolling();
    // The pages may have moved (refreshed, a page deleted): opened again
    // once laid out (UpdateView()).
    CloseAnimation();
    // A folder gone to, listed: at its first page, or its last (M27-01).
    // While it is still being found, the folder listed is the one shown
    // (refreshed, or sorted again).
    const bool arrived = opening_folder_ && !navigator_.IsFindingFolder();
    bool at_last_page = false;
    if (arrived) {
        opening_folder_ = false;
        at_last_page = std::exchange(opening_at_last_page_, false);
    }
    // The page at the top of the view, to stay there in the new list.
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    const VfsPath anchor_path =
        anchor.page >= 0 && anchor.page < GetPageCount() ? pages_.at(anchor.page).path : VfsPath();
    // The page jumped to, while the view is there: its place may change.
    const int jumped = IsAtJump() ? jumped_ : -1;
    const VfsPath jumped_path = jumped >= 0 ? pages_.at(jumped).path : VfsPath();
    pages_ = navigator_.GetImages();
    error_heights_.clear();  // the files may be others
    loaded_.clear();         // their places may have changed
    asked_.clear();
    bands_.clear();
    UpdateErrorViews();
    if (!active_) {
        UpdateLayout();
        return;
    }
    // The page asked for before the location was listed: there now. Not in
    // the listing (gone meanwhile): from where the view is, no longer waited
    // for (code review).
    const int last = static_cast<int>(pages_.size()) - 1;
    const int wanted = arrived ? (at_last_page ? std::max(last, 0) : 0) : IndexOf(wanted_);
    wanted_ = VfsPath();
    if (pages_.isEmpty()) {
        UpdateLayout();
        UpdateView();
        emit NoPages();
        return;
    }
    LookUpNextFolder();
    const int near = wanted >= 0 ? wanted : std::max(IndexOf(anchor_path), 0);
    scanner_.Scan(pages_, near, /*animated_too=*/false);
    UpdateLayout();
    if (wanted >= 0) {
        GoToPage(wanted);
        if (arrived) {
            emit NoticeShown(navigator_.GetLocation().GetName());
        }
        return;
    }
    if (const int index = IndexOf(anchor_path); index >= 0) {
        scroll_ = layout_.GetScrollOf({.page = index, .fraction = anchor.fraction});
    }
    // While the view is at its top, the page jumped to stays the current
    // page where it is listed now; deleted, the page now in its place.
    jumped_ = -1;
    if (jumped >= 0) {
        const int index = IndexOf(jumped_path);
        const int page = index >= 0 ? index : jumped;
        if (page < GetPageCount() && layout_.ClampScroll(layout_.GetPageTop(page)) == scroll_) {
            jumped_ = page;
            jumped_scroll_ = scroll_;
        }
    }
    UpdateView();
}

void ReadingPanel::OnShapesRead()
{
    UpdateLayout();
    UpdateView();
}

void ReadingPanel::OnPageLoaded(int page, const LoadedPage& loaded)
{
    if (page < 0 || page >= GetPageCount() || pages_.at(page).path != loaded.path) {
        return;  // of another listing
    }
    // Asked for at another width (a step narrower and back at once), it may
    // arrive once the page as wide as the column is there: that one stays
    // (M23: drawn enlarged from this one until scrolled).
    if (const auto have = loaded_.constFind(page); have != loaded_.cend() &&
                                                   have->path == loaded.path && IsUsable(*have) &&
                                                   !IsUsable(loaded)) {
        return;
    }
    const QSize before = GetKnownSize(page);
    cache_->Insert(ImageCache::KeyFor(pages_.at(page)), loaded);
    UpdateAnimationRoom();  // a page kept arrived: the frames' room is less
    loaded_.insert(page, loaded);
    if (const auto asked = asked_.find(page); asked != asked_.end()) {
        asked->arrived = true;  // as asked for last: the loader drops the others
    }
    from_cache_.remove(page);  // read for the view
    if ((!loaded.size.isEmpty() && loaded.size != before) || loaded.error ||
        layout_.IsBlock(page)) {
        // Its size as decoded, or its error's block, or its size in place of
        // the block of an error that passed (M23: its size, as read from its
        // header, was known): the view stays where it is.
        UpdateLayout();
        UpdateView();
        return;
    }
    ScaleBandsAround();  // enlarged in bands: those near the view
    UpdateErrorViews();
    viewport()->update();
    CheckLoading();
    UpdateAnimation();
}

void ReadingPanel::OnBandScaled(int page, int band, QSize size, const QImage& image)
{
    const auto it = bands_.find(page);
    if (it == bands_.end() || it->size != size || image.isNull()) {
        return;  // shown at another size since, or drawn from the image
    }
    it->images.insert(band, image);
    viewport()->update();
}

void ReadingPanel::OnSiblingFound(int step, const SiblingResult& result)
{
    if (!active_ || at_last_page_ != AtLastPage::NextFolder) {
        return;
    }
    if (step > 0) {
        next_folder_ = result;
        viewport()->update();
        navigator_.FindSibling(-1);  // then the one before (one search at a time)
    } else {
        previous_folder_ = result;
    }
}

void ReadingPanel::OnFolderNotFound(int step)
{
    if (!opening_folder_) {
        return;  // the preview mode's search
    }
    opening_folder_ = false;
    CheckLoading();
    emit NoticeShown(SiblingNotFoundText(step, navigator_.GetFolderNotFound()));
}

void ReadingPanel::OnFolderSearchCanceled()
{
    if (!opening_folder_) {
        return;  // the preview mode's search, or ended already
    }
    opening_folder_ = false;
    CheckLoading();
}

bool ReadingPanel::GoOnPastEnd(int direction, double amount)
{
    if (!active_ || pages_.isEmpty() || IsGliding()) {
        return false;
    }
    const bool at_end = direction > 0 ? scroll_ >= layout_.GetMaxScroll() : scroll_ <= 0;
    if (!at_end) {
        return false;
    }
    // Whether it goes anywhere (docs/milestones/M27-display-and-switching.md,
    // 設計重點 7.1, 7.4): not while going to a folder already, nor staying at
    // the last page, nor with no folder there (known); up, with the next
    // folder only.
    const std::optional<SiblingResult>& sibling = direction > 0 ? next_folder_ : previous_folder_;
    const bool no_folder = at_last_page_ == AtLastPage::NextFolder && sibling && !sibling->folder;
    const bool goes = !opening_folder_ && !no_folder &&
                      (direction > 0 ? at_last_page_ != AtLastPage::Stay
                                     : at_last_page_ == AtLastPage::NextFolder);
    const qint64 now = Now();
    const bool paused = pull_.IsPaused(now);
    const PullShown before = GetPullShown();
    const bool was_pulled = pull_.GetProgress() > 0;
    // Going nowhere, an input of its run still: pulled the other way, it
    // springs back.
    if (pull_.Pull(direction, goes ? amount : 0.0, now)) {
        // Full: there at once (the wheel is not let go), the pages back.
        pull_.Reset();
        spring_start_ = -1;
        UpdatePullView();
        if (direction < 0) {
            GoToFolder(-1, previous_folder_page_ == PreviousFolderPage::LastPage);
        } else if (at_last_page_ == AtLastPage::FirstPage) {
            GoToPage(0);
            emit NoticeShown(tr("Back to the first page"));
        } else {
            GoToFolder(1);
        }
        return true;
    }
    if (pull_.GetProgress() > 0) {
        spring_start_ = -1;  // pulled again while springing back
        if (!pull_timer_.isActive()) {
            pull_timer_.start();  // springs back once let go
        }
    } else if (was_pulled) {
        SpringBack(before);  // the other way
    }
    // No folder before: said by each run that would pull (not the one that
    // got to the top), as the end block says it at the end.
    if (direction < 0 && no_folder && !opening_folder_ && paused) {
        emit NoticeShown(SiblingNotFoundText(-1, *previous_folder_));
    }
    UpdatePullView();
    return true;
}

void ReadingPanel::GoToFolder(int step, bool at_last_page)
{
    if (!active_ || opening_folder_) {
        return;  // on the way to a folder already: no second search
    }
    const bool finding = step > 0 ? navigator_.GoToNextSibling() : navigator_.GoToPreviousSibling();
    if (finding) {
        opening_folder_ = true;  // at its first page once listed: OnItemsReady()
        opening_at_last_page_ = at_last_page;
        CheckLoading();  // waited for (the window's loading indicator)
    }
}

qint64 ReadingPanel::Now() const
{
    return clock_for_testing_ ? clock_for_testing_() : pull_clock_.elapsed();
}

ReadingPanel::PullShown ReadingPanel::GetPullShown() const
{
    if (pull_.GetProgress() > 0) {
        return {.shift = pull_.GetDirection() *
                         std::llround(pull_.GetShift(static_cast<double>(GetViewHeight()))),
                .progress = pull_.GetProgress()};
    }
    if (spring_start_ < 0) {
        return {};
    }
    // Fast at first, slower as it gets there.
    const double done = std::clamp(
        static_cast<double>(Now() - spring_start_) / static_cast<double>(kSpringBackAnimationMs),
        0.0, 1.0);
    const double left = std::pow(1.0 - done, 3);
    return {.shift = std::llround(static_cast<double>(spring_from_.shift) * left),
            .progress = spring_from_.progress * left};
}

void ReadingPanel::SpringBack(const PullShown& from)
{
    pull_.Reset();
    spring_from_ = from;
    spring_start_ = from.shift != 0 ? Now() : -1;
    if (spring_start_ >= 0 && !pull_timer_.isActive()) {
        pull_timer_.start();
    }
}

void ReadingPanel::OnPullTick()
{
    if (pull_.GetProgress() > 0) {
        if (pull_.IsDueToSpringBack(Now())) {
            SpringBack(GetPullShown());
            UpdatePullView();
        }
        return;
    }
    if (spring_start_ >= 0 && Now() - spring_start_ < kSpringBackAnimationMs) {
        UpdatePullView();  // a step of it
        return;
    }
    spring_start_ = -1;  // back
    pull_timer_.stop();
    UpdatePullView();
}

void ReadingPanel::UpdatePullView()
{
    const PullShown shown = GetPullShown();
    if (shown.shift == pull_shown_.shift && shown.progress == pull_shown_.progress) {
        return;  // an input that pulled nothing
    }
    pull_shown_ = shown;
    UpdateErrorViews();  // over their pages, moved
    viewport()->update();
}

void ReadingPanel::LookUpNextFolder()
{
    next_folder_.reset();
    previous_folder_.reset();
    if (active_ && at_last_page_ == AtLastPage::NextFolder) {
        navigator_.FindSibling(1);
    }
}

void ReadingPanel::UpdateWidthActions()
{
    if (width_actions_ == nullptr) {
        return;
    }
    // The widths in the order of the actions (see SetShortcuts()), after the
    // original size's.
    QList<int> widths{0};
    widths.append(QList<int>(std::cbegin(kMenuWidthsWider), std::cend(kMenuWidthsWider)));
    widths.append(ReadingLayout::kFitWidthPercent);
    widths.append(QList<int>(std::cbegin(kMenuWidths), std::cend(kMenuWidths)));
    const QList<QAction*> actions = width_actions_->actions();
    QAction* checked = nullptr;
    for (qsizetype i = 0; i < widths.size() && i < actions.size(); ++i) {
        if (original_size_ ? widths.at(i) == 0 : width_percent_ == widths.at(i)) {
            checked = actions.at(i);
        }
    }
    if (checked != nullptr) {
        checked->setChecked(true);
    } else if (QAction* current = width_actions_->checkedAction()) {
        current->setChecked(false);  // a width between them
    }
}

void ReadingPanel::DropOldFrames() const
{
    const qint64 now = frame_clock_.elapsed();
    while (!frame_times_.isEmpty() && frame_times_.first() <= now - kFrameWindowMs) {
        frame_times_.removeFirst();
    }
}

void ReadingPanel::UpdateDebugOverlay()
{
    if (!overlay_visible_) {
        return;
    }
    overlay_->SetReadingInfo(GetDebugInfo());
    // In the top left corner, as far from its edges as the notices' text is
    // from theirs (as in the preview mode); over the error placeholders.
    const int margin = QFontMetrics(font()).height() / 2;
    overlay_->move(GetViewRect().topLeft() + QPoint(margin, margin));
    overlay_->raise();
}

void ReadingPanel::CheckLoading()
{
    const bool loading = IsLoading();
    if (loading == loading_) {
        return;
    }
    loading_ = loading;
    emit LoadingChanged();
    if (!loading) {
        emit PagesShown();
    }
}

void ReadingPanel::SetAnimationAutoplay(bool autoplay)
{
    player_->SetAutoplay(autoplay);
    UpdateAnimationActions();
}

void ReadingPanel::SetAnimationLoop(bool loop)
{
    player_->SetLoop(loop);
    UpdateAnimationActions();
}

void ReadingPanel::SetAnimationSpeed(double speed)
{
    player_->SetSpeed(speed);
    UpdateAnimationActions();
    emit AnimationChanged();  // the speed shown
}

void ReadingPanel::ToggleAnimation()
{
    step_awaited_ = false;  // playing: no frame is said
    if (IsAnimated()) {
        player_->TogglePlay();
    }
}

void ReadingPanel::NextAnimationFrame()
{
    StepAnimation(true);
}

void ReadingPanel::PreviousAnimationFrame()
{
    StepAnimation(false);
}

void ReadingPanel::StepAnimation(bool forward)
{
    if (!IsAnimated() || player_->GetFrameCount() <= 1) {
        return;
    }
    step_awaited_ = true;  // said once shown (it may be decoded first)
    if (forward) {
        player_->NextFrame();
    } else {
        player_->PreviousFrame();
    }
}

void ReadingPanel::ChangeAnimationSpeed(int steps)
{
    ChooseAnimationSpeed(StepAnimationSpeed(player_->GetSpeed(), steps));
}

void ReadingPanel::ChooseAnimationSpeed(double speed)
{
    SetAnimationSpeed(speed);
    emit NoticeShown(tr("Playback speed: %1").arg(AnimationSpeedText(player_->GetSpeed())));
    emit AnimationSettingsChanged();
}

int ReadingPanel::GetAnimationFrameOf(const VfsPath& path) const
{
    return IsAnimated() && player_->GetPath() == path ? player_->GetFrameIndex() : 0;
}

void ReadingPanel::UpdateAnimationActions()
{
    QAction* toggle = GetAction(KeyAction::ToggleAnimation);
    if (toggle == nullptr) {
        return;  // no keys yet (SetShortcuts())
    }
    const bool animated = IsAnimated();
    // The toolbar buttons' tooltips: their names with their keys, as in
    // "Pause (P)" (docs/milestones/M12-animation.md, 介面).
    const auto set_tool_tip = [](QAction* action, const QString& name) {
        const QString key = action->shortcut().toString(QKeySequence::NativeText);
        action->setToolTip(key.isEmpty() ? name
                                         : tr("%1 (%2)", "a button and its key").arg(name, key));
    };
    const bool playing = player_->IsPlaying();
    toggle->setText(playing ? tr("&Pause") : tr("&Play"));
    toggle->setIcon(ThemedIcon(playing ? QStringLiteral("pause") : QStringLiteral("play")));
    set_tool_tip(toggle, playing ? tr("Pause") : tr("Play"));
    toggle->setEnabled(animated);
    GetAction(KeyAction::NextFrame)->setEnabled(animated);
    GetAction(KeyAction::PreviousFrame)->setEnabled(animated);
    // At the ends of the speeds: no faster, no slower.
    const double speed = player_->GetSpeed();
    GetAction(KeyAction::SpeedUpAnimation)->setEnabled(speed < kAnimationSpeeds.back());
    GetAction(KeyAction::SlowDownAnimation)->setEnabled(speed > kAnimationSpeeds.front());
    GetAction(KeyAction::ResetAnimationSpeed)->setEnabled(!qFuzzyCompare(speed, 1.0));
    QAction* autoplay = GetAction(KeyAction::ToggleAnimationAutoplay);
    QAction* loop = GetAction(KeyAction::ToggleAnimationLoop);
    autoplay->setChecked(player_->GetAutoplay());
    loop->setChecked(player_->GetLoop());
    set_tool_tip(autoplay, tr("Autoplay"));
    set_tool_tip(loop, tr("Loop"));
}

void ReadingPanel::SetAnimationFramesAtOnce(int count)
{
    player_->SetFramesAtOnce(count);
}

void ReadingPanel::SetAnimationStopWhenTooSlow(bool stop)
{
    player_->SetStopWhenTooSlow(stop);
}

int ReadingPanel::ChooseAnimationPage() const
{
    if (!active_ || pages_.isEmpty()) {
        return -1;
    }
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    if (first < 0) {
        return -1;
    }
    const auto animated = [this](int page) {
        const auto it = loaded_.constFind(page);
        return it != loaded_.cend() && !it->error && it->image && it->image->frame_count >= 2;
    };
    const int middle_page = layout_.GetCurrentPage(scroll_);
    if (middle_page >= first && middle_page <= last && animated(middle_page)) {
        return middle_page;
    }
    // Not changed by scrolling a little: the one playing, while in view.
    if (animation_page_ >= first && animation_page_ <= last && animated(animation_page_)) {
        return animation_page_;
    }
    const qint64 middle = scroll_ + GetViewHeight() / 2;
    int nearest = -1;
    qint64 nearest_distance = 0;
    for (int page = first; page <= last; ++page) {
        if (!animated(page)) {
            continue;
        }
        const qint64 top = layout_.GetPageTop(page);
        const qint64 bottom = top + layout_.GetPageHeight(page);
        const qint64 distance = middle < top ? top - middle : std::max<qint64>(middle - bottom, 0);
        if (nearest < 0 || distance < nearest_distance) {
            nearest = page;
            nearest_distance = distance;
        }
    }
    return nearest;
}

void ReadingPanel::UpdateAnimation()
{
    const int page = ChooseAnimationPage();
    if (page == animation_page_) {
        if (page >= 0 && !(player_->GetTarget() == GetFrameTarget(page))) {
            retarget_delay_.start();  // shown at another size: once it rests
        }
        return;
    }
    CloseAnimation();
    if (page < 0) {
        return;
    }
    const LoadedPage& loaded = *loaded_.constFind(page);
    player_->SetMemoryLimit(GetAnimationRoom());  // first: it decides how frames are kept
    animation_page_ = page;
    // Its frames kept, when made for its size here; those made for another
    // (the preview mode's) are left for it (code review).
    const ImageCache::Key key = ImageCache::KeyFor(pages_.at(page));
    const FrameTarget target = GetFrameTarget(page);
    std::optional<KeptFrames> kept = cache_->TakeFrames(key);
    if (kept && !(kept->target == target)) {
        cache_->SetFrames(key, std::move(*kept));
        kept.reset();
    }
    player_->Open(loaded.path, loaded.image->frame_count, loaded.size, target, std::move(kept),
                  loaded.image->file);
    if (sight_->IsOutOfSight() && player_->IsPlaying()) {
        // Opened out of sight (minimized): it plays once the window is back.
        paused_out_of_sight_ = true;
        player_->Pause();
    }
    UpdateAnimationActions();
    emit AnimationChanged();
}

void ReadingPanel::CloseAnimation()
{
    if (animation_page_ < 0) {
        return;
    }
    const int page = animation_page_;
    animation_page_ = -1;
    paused_out_of_sight_ = false;
    step_awaited_ = false;
    retarget_delay_.stop();
    std::optional<KeptFrames> kept = player_->Close();
    if (kept && page < GetPageCount()) {
        cache_->SetFrames(ImageCache::KeyFor(pages_.at(page)), std::move(*kept));
    }
    cache_->SetReserved(0);
    viewport()->update();  // its first frame again
    UpdateAnimationActions();
    emit AnimationChanged();
}

FrameTarget ReadingPanel::GetFrameTarget(int page) const
{
    FrameTarget target;
    const auto it = loaded_.constFind(page);
    if (it == loaded_.cend()) {
        return target;
    }
    const QSize size(layout_.GetPageWidth(page), static_cast<int>(layout_.GetPageHeight(page)));
    const bool shrinking = size.width() < it->size.width();
    // Enlarged beforehand only when all of the page is in view, as in the
    // preview mode: else each frame would be made as large as the whole page
    // (code review).
    const bool fits = size.width() <= qRound(GetViewRect().width() * GetRatio()) &&
                      size.height() <= GetViewHeight();
    const bool enlarging = size.width() > it->size.width() && fits &&
                           Resampler::EnlargesBeforehand(GetInterpolation());
    if ((shrinking || enlarging) && !size.isEmpty()) {
        target.size = size;
        target.interpolation = Resampler::Resolve(GetInterpolation(), shrinking);
        target.device_pixel_ratio = GetRatio();
    }
    return target;
}

qint64 ReadingPanel::GetAnimationRoom() const
{
    // The pages kept not loaded yet, as large as the animation's page in the
    // cache: their loading keeps what is drawn (as PreviewPanel does, M12-02).
    qint64 page = 0;
    if (animation_page_ >= 0) {
        if (const LoadedPage* cached =
                cache_->Peek(ImageCache::KeyFor(pages_.at(animation_page_)))) {
            page = ImageCache::EstimateOf(*cached);  // not with the animation's own file
        }
    }
    const qint64 room =
        cache_->GetMaxBytes() - cache_->GetKeptBytes() - cache_->GetKeptMissing() * page;
    // Memory low: decoded while it plays (M19).
    return cache_->IsLowMemory() ? 0 : std::max<qint64>(room, 0);
}

void ReadingPanel::UpdateAnimationRoom()
{
    if (IsAnimated()) {
        player_->SetMemoryLimit(GetAnimationRoom());
    }
}

void ReadingPanel::OnAnimationFrameChanged()
{
    if (animation_page_ >= 0) {
        const QRectF rect = GetPageRect(animation_page_).translated(GetViewRect().topLeft());
        viewport()->update(rect.toAlignedRect());
    }
    if (step_awaited_) {
        step_awaited_ = false;
        emit NoticeShown(
            tr("Frame: %1 / %2").arg(player_->GetFrameIndex() + 1).arg(player_->GetFrameCount()));
    }
    emit AnimationChanged();
}

void ReadingPanel::OnAnimationTooSlow(double needed_per_second, double decoded_per_second)
{
    // As in the preview mode (docs/milestones/M12-animation.md, 解碼跟不上時).
    const QString needed = QString::number(needed_per_second, 'f', 0);
    const QString decoded = QString::number(decoded_per_second, 'f', 0);
    const QAction* play = GetAction(KeyAction::ToggleAnimation);  // its key, if any
    const QString key =
        play != nullptr ? play->shortcut().toString(QKeySequence::NativeText) : QString();
    emit NoticeShown(key.isEmpty()
                         ? tr("Decoding cannot keep up with this animation (%1 frames a second "
                              "needed, about %2 decoded), so it does not play by itself.")
                               .arg(needed, decoded)
                         : tr("Decoding cannot keep up with this animation (%1 frames a second "
                              "needed, about %2 decoded), so it does not play by itself. Press "
                              "%3 to play it.")
                               .arg(needed, decoded, key));
}

void ReadingPanel::OnSightChanged()
{
    if (sight_->IsOutOfSight()) {
        if (player_->IsPlaying()) {
            paused_out_of_sight_ = true;
            player_->Pause();  // nothing decoded meanwhile either
        }
    } else if (paused_out_of_sight_) {
        paused_out_of_sight_ = false;
        player_->Play();
    }
}

void ReadingPanel::OnScrollTick()
{
    const double elapsed = static_cast<double>(scroll_clock_.nsecsElapsed()) / 1e6;
    scroll_clock_.start();
    const qint64 rest = target_ - scroll_;
    if (rest != 0) {
        qint64 step =
            std::llround(static_cast<double>(rest) * (1.0 - std::exp(-elapsed / kGlideMs)));
        if (step == 0) {
            step = rest > 0 ? 1 : -1;  // the last pixels, one at a time
        }
        scroll_ += step;
    }
    if (scroll_ == target_) {
        StopScrolling();
    }
    UpdateView();
}

int ReadingPanel::IndexOf(const VfsPath& path) const
{
    if (path.host.isEmpty()) {
        return -1;
    }
    // On Windows, a path typed by the user may differ in case from the one
    // listed: the same file.
    for (int i = 0; i < GetPageCount(); ++i) {
        if (IsSameLocation(pages_.at(i).path, path)) {
            return i;
        }
    }
    return -1;
}

bool ReadingPanel::ScrollTo(qint64 target)
{
    target = layout_.ClampScroll(target);
    if (target == GetScrollTarget()) {
        return false;  // there, or going there
    }
    if (!smooth_scrolling_) {
        SetScroll(target);
        return true;
    }
    if (target != scroll_) {
        scrolling_down_ = target > scroll_;
    }
    const qint64 far = kGlideViews * GetViewHeight();
    scroll_ = std::clamp(scroll_, target - far, target + far);
    target_ = target;
    if (!scroll_timer_.isActive()) {
        scroll_clock_.start();
        scroll_timer_.start();
    }
    UpdateView();
    return true;
}

bool ReadingPanel::ScrollBy(qint64 distance)
{
    return ScrollTo(GetScrollTarget() + distance);
}

void ReadingPanel::JumpTo(int page, qint64 scroll)
{
    if (page < 0 || page >= GetPageCount()) {
        ScrollTo(scroll);  // no pages
        return;
    }
    jumped_ = page;
    jumped_scroll_ = layout_.ClampScroll(scroll);
    if (!ScrollTo(jumped_scroll_)) {
        UpdateView();  // there, or on its way, already: the current page now
    }
}

bool ReadingPanel::IsAtJump() const
{
    return jumped_ >= 0 && jumped_ < GetPageCount() && GetScrollTarget() == jumped_scroll_;
}

void ReadingPanel::StopScrolling()
{
    scroll_timer_.stop();
}

qint64 ReadingPanel::GetScrollStep() const
{
    return std::max<qint64>(std::llround(kMinScrollStep * GetRatio()), GetViewHeight() / 10);
}

qint64 ReadingPanel::GetScreenStep() const
{
    return std::max<qint64>(
        1, std::llround(static_cast<double>(GetViewHeight()) * (1.0 - kScreenOverlap)));
}

qint64 ReadingPanel::GetWheelStep() const
{
    // Windows set to scroll a screen at a time (WHEEL_PAGESCROLL) gives no
    // lines above 0.
    const int lines = QApplication::wheelScrollLines();
    const qint64 screen = GetScreenStep();
    if (lines <= 0) {
        return screen;
    }
    return std::min<qint64>(std::llround(lines * kWheelLinePixels * GetRatio()), screen);
}

void ReadingPanel::UpdateCursor()
{
    QWidget* view = viewport();
    if (!dragging_ && layout_.GetMaxScroll() <= 0 && layout_.GetMaxScrollX() <= 0) {
        if (view->testAttribute(Qt::WA_SetCursor)) {
            view->unsetCursor();  // nothing to drag
        }
        return;
    }
    const Qt::CursorShape shape = dragging_ ? Qt::ClosedHandCursor : Qt::OpenHandCursor;
    if (!view->testAttribute(Qt::WA_SetCursor) || view->cursor().shape() != shape) {
        view->setCursor(shape);
    }
}

void ReadingPanel::UpdateErrorViews()
{
    QHash<int, PageErrorView*> views;
    const auto [first, last] = layout_.GetPagesBetween(scroll_, scroll_ + GetViewHeight());
    for (int page = first; first >= 0 && page <= last; ++page) {
        const LoadedPage* loaded = GetLoadedPage(page);
        if (loaded == nullptr || !loaded->error) {
            continue;
        }
        PageErrorView* view = error_views_.take(page);
        if (view == nullptr) {
            if (spare_error_views_.isEmpty()) {
                view = new PageErrorView(viewport());
                view->SetTextColor(GetErrorTextColor());
            } else {
                view = spare_error_views_.takeLast();
            }
            view->SetError(*loaded->error);
        } else if (view->GetError().path != loaded->path) {
            view->SetError(*loaded->error);
        }
        // Over the whole block (M14-02): the error moves with the page.
        view->setGeometry(GetPageRect(page).translated(GetViewRect().topLeft()).toAlignedRect());
        view->show();
        views.insert(page, view);
        if (!reported_.contains(loaded->path)) {
            reported_.insert(loaded->path);
            emit PageFailed(*loaded->error);
        }
    }
    for (PageErrorView* view : std::as_const(error_views_)) {
        view->hide();  // no longer in view
        spare_error_views_.append(view);
    }
    error_views_ = std::move(views);
}

qint64 ReadingPanel::GetScrollOf(const ReadingLayout::Anchor& anchor, qint64 scroll) const
{
    return anchor.page >= 0 && anchor.page < layout_.GetPageCount() ? layout_.GetScrollOf(anchor)
                                                                    : layout_.ClampScroll(scroll);
}

void ReadingPanel::UpdateLayoutOptions()
{
    const qreal ratio = GetRatio();
    const QRect place = GetViewRect();
    const QSize view(static_cast<int>(std::floor(place.width() * ratio + kTolerance)),
                     static_cast<int>(std::floor(place.height() * ratio + kTolerance)));
    ReadingLayout::Options options;
    options.width_percent = width_percent_;
    options.original_size = original_size_;
    options.shrink_only = shrink_only_;
    options.max_width = max_width_ > 0 ? std::max(1, qRound(max_width_ * ratio)) : 0;
    options.gap = qRound(gap_ * ratio);
    options.end_height = GetEndHeight();
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    const ReadingLayout::Anchor target = layout_.GetAnchor(target_);
    const double across = GetMiddleAcross();
    const bool at_jump = IsAtJump();
    layout_.SetViewSize(view);
    layout_.SetOptions(options);
    layout_.SetBlocks(GetErrorBlocks());  // the errors at the column's width
    scroll_ = GetScrollOf(anchor, scroll_);
    target_ = GetScrollOf(target, target_);
    SetMiddleAcross(across);
    KeepJump(at_jump);
}

void ReadingPanel::UpdateLayout()
{
    QList<QSize> sizes;
    sizes.reserve(GetPageCount());
    for (int i = 0; i < GetPageCount(); ++i) {
        sizes.append(GetKnownSize(i));
    }
    const ReadingLayout::Anchor anchor = layout_.GetAnchor(scroll_);
    const ReadingLayout::Anchor target = layout_.GetAnchor(target_);
    const double across = GetMiddleAcross();
    const bool at_jump = IsAtJump();
    const qint64 scroll_before = scroll_;
    layout_.SetPages(sizes);
    layout_.SetBlocks(GetErrorBlocks());
    scroll_ = GetScrollOf(anchor, scroll_);
    target_ = GetScrollOf(target, target_);
    // The view kept on what it shows, the pages above it read: not a move
    // (M23: at the end, it said to pause again while a book's sizes came).
    last_scroll_ += scroll_ - scroll_before;
    SetMiddleAcross(across);  // the widest may be another (original size, only shrinking)
    KeepJump(at_jump);
}

void ReadingPanel::KeepJump(bool at_jump)
{
    // End, then the pages wider: the last page went below the view, and was
    // still the current page (M23).
    if (!at_jump) {
        return;
    }
    const qint64 target = GetScrollTarget();
    const auto [first, last] = layout_.GetPagesBetween(target, target + GetViewHeight());
    if (first >= 0 && jumped_ >= first && jumped_ <= last) {
        jumped_scroll_ = target;
    } else {
        jumped_ = -1;
    }
}

void ReadingPanel::UpdateView()
{
    scroll_ = layout_.ClampScroll(scroll_);
    if (scroll_ != last_scroll_) {
        last_scroll_ = scroll_;
        // Moved: an input of a run (the one that gets to an end pulls
        // nothing there), a glide's steps too (平滑捲動時捲完才算). Pulled,
        // the pages spring back at once (scrolled the other way).
        const PullShown before = GetPullShown();
        const bool was_pulled = pull_.GetProgress() > 0;
        pull_.Scrolled(Now());
        if (was_pulled) {
            SpringBack(before);
        }
    }
    pull_shown_ = GetPullShown();
    LoadPagesAround();
    ScaleBandsAround();
    UpdateErrorViews();
    UpdateCursor();
    viewport()->update();
    int current = layout_.GetCurrentPage(scroll_);
    if (IsAtJump()) {
        current = jumped_;  // there, or on its way
    } else {
        jumped_ = -1;  // moved since
    }
    // Also another page listed in its place (M23: one deleted).
    const VfsPath current_path =
        current >= 0 && current < GetPageCount() ? pages_.at(current).path : VfsPath();
    if (current != current_ || current_path != current_path_) {
        current_ = current;
        current_path_ = current_path;
        emit CurrentPageChanged();
    }
    emit ViewChanged();
    CheckLoading();
    UpdateAnimation();
}

void ReadingPanel::LoadPagesAround()
{
    if (!active_ || pages_.isEmpty()) {
        return;
    }
    // The pages in view with the view at scroll, from the top; below the last
    // page (its end), as if the page at the middle were.
    const qint64 view = GetViewHeight();
    const auto pages_in_view = [this, view](qint64 scroll) {
        auto pages = layout_.GetPagesBetween(scroll, scroll + view);
        if (pages.first < 0) {
            const int page = std::max(layout_.GetCurrentPage(scroll), 0);
            pages = {page, page};
        }
        return pages;
    };
    // Those in view where the view goes, then those on the way there (in
    // view meanwhile), nearest first.
    const auto [first, last] = pages_in_view(GetScrollTarget());
    const auto [now_first, now_last] = pages_in_view(scroll_);
    QList<int> order;
    for (int page = first; page <= last; ++page) {
        order.append(page);
    }
    for (int page = first - 1; page >= now_first; --page) {
        order.append(page);
    }
    for (int page = last + 1; page <= now_last; ++page) {
        order.append(page);
    }
    const qsizetype in_view = order.size();
    // Then those around them, nearest first: more on the side it scrolls to
    // (載入與記憶體), and that side first.
    const int top = std::min(first, now_first);
    const int bottom = std::max(last, now_last);
    const int behind = (preload_pages_ + 1) / 2;
    const auto add = [this, &order](int page) {
        if (page >= 0 && page < GetPageCount()) {
            order.append(page);
        }
    };
    for (int step = 1; step <= preload_pages_; ++step) {
        add(scrolling_down_ ? bottom + step : top - step);
        if (step <= behind) {
            add(scrolling_down_ ? top - step : bottom + step);
        }
    }
    // In the original size, as large as it is: a width of 0 (M14-01).
    const int width = original_size_ ? 0 : layout_.GetColumnWidth();
    const Interpolation interpolation = loader_.GetInterpolation();
    QList<ReadingLoader::PageRequest> requests;
    QList<ImageCache::Key> kept;
    QHash<int, LoadedPage> keep;
    QHash<int, Asked> asked;
    QSet<int> from_cache;
    for (qsizetype i = 0; i < order.size(); ++i) {
        const int page = order.at(i);
        const VfsNode& node = pages_.at(page);
        const ImageCache::Key key = ImageCache::KeyFor(node);
        kept.append(key);
        const auto loaded = loaded_.constFind(page);
        const bool have = loaded != loaded_.cend() && loaded->path == node.path;
        if (have && IsUsable(*loaded)) {
            keep.insert(page, *loaded);
            if (from_cache_.contains(page)) {
                from_cache.insert(page);
            }
            continue;
        }
        if (const LoadedPage* cached = cache_->Find(key); cached != nullptr && IsUsable(*cached)) {
            keep.insert(page, *cached);
            from_cache.insert(page);
            continue;
        }
        if (have) {
            keep.insert(page, *loaded);  // drawn as it is until it arrives again
        }
        // Asked for as now before: once arrived, as it is while it stays
        // near; else on its way, asked for again (where it is in the order).
        const auto before = asked_.constFind(page);
        if (before != asked_.cend() && before->width == width &&
            before->interpolation == interpolation) {
            asked.insert(page, *before);
            if (before->arrived && have) {
                continue;
            }
        } else {
            asked.insert(page, Asked{.width = width, .interpolation = interpolation});
        }
        requests.append(ReadingLoader::PageRequest{
            .page = page, .path = node.path, .width = width, .in_view = i < in_view});
    }
    loaded_ = std::move(keep);
    asked_ = std::move(asked);
    from_cache_ = std::move(from_cache);
    cache_->SetKept(kept);
    UpdateAnimationRoom();
    loader_.LoadPages(requests);
}

void ReadingPanel::ScaleBandsAround()
{
    if (!active_) {
        return;
    }
    // Within a view above and below where the view goes; on the way there,
    // those scaled already (in view meanwhile).
    const qint64 view = GetViewHeight();
    const qint64 destination = GetScrollTarget();
    const qint64 near_top = destination - view;
    const qint64 near_bottom = destination + 2 * view;
    const qint64 way_top = std::min(scroll_, destination);
    const qint64 way_bottom = std::max(scroll_, destination) + view;
    const Interpolation interpolation = loader_.GetInterpolation();
    QList<ReadingLoader::BandRequest> requests;
    QHash<int, Bands> keep;
    const auto [first, last] = layout_.GetPagesBetween(
        std::max<qint64>(std::min(near_top, way_top), 0), std::max(near_bottom, way_bottom));
    for (int page = first; first >= 0 && page <= last; ++page) {
        const LoadedPage* loaded = GetLoadedPage(page);
        if (loaded == nullptr || !loaded->scaled.isNull() || !loaded->image ||
            loaded->image->image.isNull()) {
            continue;
        }
        const QImage& image = loaded->image->image;
        const int width = layout_.GetPageWidth(page);  // its own in the original size
        if (ReadingLoader::ScalingFor(image.width(), width, interpolation) !=
            ReadingLoader::Scaling::Bands) {
            continue;
        }
        const QSize size(width, static_cast<int>(layout_.GetPageHeight(page)));
        Bands bands = bands_.value(page);
        if (bands.size != size || bands.interpolation != interpolation) {
            bands = Bands{.size = size, .interpolation = interpolation, .images = {}};
        }
        const qint64 page_top = layout_.GetPageTop(page);
        for (int band = 0; band < ReadingLoader::GetBandCount(size); ++band) {
            const QRect rect = ReadingLoader::GetBandRect(size, band);
            const qint64 band_top = page_top + rect.top();
            const qint64 band_bottom = band_top + rect.height();
            if (band_bottom <= near_top || band_top >= near_bottom) {
                if (band_bottom <= way_top || band_top >= way_bottom) {
                    bands.images.remove(band);  // beyond: let go
                }
                continue;
            }
            if (bands.images.contains(band)) {
                continue;
            }
            requests.append(ReadingLoader::BandRequest{
                .page = page,
                .band = band,
                .image = image,
                .size = size,
                .in_view = band_bottom > destination && band_top < destination + view});
        }
        keep.insert(page, std::move(bands));
    }
    bands_ = std::move(keep);
    // In view first, as the loader takes them.
    std::stable_partition(
        requests.begin(), requests.end(),
        [](const ReadingLoader::BandRequest& request) { return request.in_view; });
    loader_.ScaleBands(requests);
}

bool ReadingPanel::IsUsable(const LoadedPage& page) const
{
    if (page.error) {
        return ImageCache::IsLasting(*page.error);
    }
    if (original_size_) {
        // As large as it is (M14-01): decoded whole, not scaled.
        return !page.IsScaledWhole() && page.image && !page.image->image.isNull() &&
               page.image->image.width() == page.size.width();
    }
    const int width = layout_.GetColumnWidth();
    if (page.IsScaledWhole()) {
        // Not turned as the preview mode may have turned it (auto-rotate,
        // M27; code review: drawn squashed and sideways).
        return page.scaled_turns == 0 && page.scaled_size.width() == width &&
               page.interpolation ==
                   Resampler::Resolve(loader_.GetInterpolation(), /*shrinking=*/true);
    }
    if (!page.image || page.image->image.isNull()) {
        return false;
    }
    // As wide as the column (decoded smaller to it, or as large), or its full
    // size narrower: drawn from it. Decoded smaller to a narrower column
    // before, it would be blurred: loaded again.
    const int image_width = page.image->image.width();
    return image_width == width || (image_width < width && image_width == page.size.width());
}

QHash<int, qint64> ReadingPanel::GetErrorBlocks() const
{
    QHash<int, qint64> blocks;
    const qreal ratio = GetRatio();
    // As wide as a block is laid out (the column's; in the original size,
    // the width that fits).
    const int width = std::max(1, static_cast<int>(layout_.GetBlockWidth() / ratio));
    const int line = QFontMetrics(font()).height();
    for (int index = 0; index < GetPageCount(); ++index) {
        const auto loaded = loaded_.constFind(index);
        const LoadedPage* page = loaded != loaded_.cend()
                                     ? &*loaded
                                     : cache_->Peek(ImageCache::KeyFor(pages_.at(index)));
        if (page == nullptr || !page->error) {
            continue;
        }
        const auto key = std::make_pair(page->error->path, width);
        auto height = error_heights_.constFind(key);
        if (height == error_heights_.cend()) {
            measure_->SetError(*page->error);
            int measured = measure_->heightForWidth(width);
            if (measured < 0) {
                measured = measure_->sizeHint().height();
            }
            height = error_heights_.insert(key, measured);
        }
        blocks.insert(index, std::llround((*height + 2 * line) * ratio));
    }
    return blocks;
}

double ReadingPanel::GetMiddleAcross() const
{
    const qint64 most = layout_.GetMaxScrollX();
    const qint64 content = layout_.GetContentWidth();
    if (most <= 0 || content <= 0) {
        return 0.5;  // no wider than the view: in its middle
    }
    const qint64 view = content - most;
    return (static_cast<double>(scroll_x_) + static_cast<double>(view) / 2.0) /
           static_cast<double>(content);
}

void ReadingPanel::SetMiddleAcross(double fraction)
{
    const qint64 most = layout_.GetMaxScrollX();
    const qint64 content = layout_.GetContentWidth();
    const qint64 view = content - most;
    scroll_x_ = most > 0
                    ? layout_.ClampScrollX(std::llround(fraction * static_cast<double>(content) -
                                                        static_cast<double>(view) / 2.0))
                    : 0;
}

QSize ReadingPanel::GetKnownSize(int index) const
{
    if (const auto loaded = loaded_.constFind(index);
        loaded != loaded_.cend() && !loaded->size.isEmpty()) {
        return loaded->size;
    }
    if (const LoadedPage* cached = cache_->Peek(ImageCache::KeyFor(pages_.at(index)));
        cached != nullptr && !cached->size.isEmpty()) {
        return cached->size;
    }
    const QList<PageShape>& shapes = scanner_.GetShapes();
    return shapes.size() == pages_.size() ? shapes.at(index).size : QSize();
}

qreal ReadingPanel::GetRatio() const
{
    return viewport()->devicePixelRatioF();
}

qint64 ReadingPanel::GetViewHeight() const
{
    return static_cast<qint64>(std::floor(GetViewRect().height() * GetRatio() + kTolerance));
}

QRect ReadingPanel::GetViewRect() const
{
    if (!kept_place_) {
        return viewport()->rect();
    }
    return kept_place_->translated(-viewport()->mapTo(window(), QPoint(0, 0)));
}

QRectF ReadingPanel::GetShownRect() const
{
    const QRect view = GetViewRect();
    return QRectF(viewport()->rect().translated(-view.topLeft()))
        .intersected(QRectF(QPointF(0, 0), QSizeF(view.size())));
}

QRectF ReadingPanel::GetPageRect(int index) const
{
    const qreal ratio = GetRatio();
    return QRectF((layout_.GetContentLeft(scroll_x_) + layout_.GetPageLeft(index)) / ratio,
                  static_cast<qreal>(layout_.GetPageTop(index) - GetDrawnScroll()) / ratio,
                  layout_.GetPageWidth(index) / ratio,
                  static_cast<qreal>(layout_.GetPageHeight(index)) / ratio);
}

void ReadingPanel::DrawPage(QPainter& painter, int index, const QRectF& rect,
                            const PageColors& colors) const
{
    const auto it = loaded_.constFind(index);
    if (it == loaded_.cend()) {
        DrawBlock(painter, index, rect, colors);
        return;
    }
    const LoadedPage& page = *it;
    if (page.error) {
        // Its error placeholder over it says why.
        painter.fillRect(rect, colors.block);
        return;
    }
    if (index == animation_page_) {
        if (const PreparedFrame* frame = player_->GetShownFrame(); frame != nullptr) {
            DrawFrame(painter, *frame, rect);
            return;
        }
    }
    const qreal ratio = GetRatio();
    if (!page.scaled.isNull()) {
        if (page.scaled_size ==
            QSize(qRound(rect.width() * ratio), qRound(rect.height() * ratio))) {
            DrawUnscaled(painter, rect.topLeft(), page.scaled);  // 1:1
        } else {
            // Scaled for another width: stretched until it arrives again.
            painter.save();
            painter.setRenderHint(QPainter::SmoothPixmapTransform);
            painter.drawImage(rect, page.scaled);
            painter.restore();
        }
        return;
    }
    if (page.image && !page.image->image.isNull()) {
        DrawImage(painter, index, page.image->image, rect);
        return;
    }
    DrawBlock(painter, index, rect, colors);
}

void ReadingPanel::DrawFrame(QPainter& painter, const PreparedFrame& frame,
                             const QRectF& rect) const
{
    const qreal ratio = GetRatio();
    if (frame.image.size() == QSize(qRound(rect.width() * ratio), qRound(rect.height() * ratio))) {
        DrawUnscaled(painter, rect.topLeft(), frame.image);  // made for it: 1:1
        return;
    }
    // As decoded, or made for another width until the next frame: smoothly,
    // but by nearest neighbour as blocks of pixels.
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform,
                          GetInterpolation() != Interpolation::NearestNeighbor);
    painter.drawImage(rect, frame.image);
    painter.restore();
}

void ReadingPanel::DrawUnscaled(QPainter& painter, const QPointF& at, const QImage& image) const
{
    // As with the image's device pixel ratio set to the view's, without the
    // copy of the whole image that setting it makes when it differs (code
    // review: at 125 % and 150 %, on every paint).
    painter.drawImage(QRectF(at, QSizeF(image.size()) / GetRatio()), image);
}

void ReadingPanel::DrawImage(QPainter& painter, int index, const QImage& image,
                             const QRectF& rect) const
{
    const QRectF shown = rect.intersected(GetShownRect());
    if (shown.isEmpty()) {
        return;
    }
    const qreal ratio = GetRatio();
    const auto bands = bands_.constFind(index);
    const QSize size(qRound(rect.width() * ratio), qRound(rect.height() * ratio));
    if (bands == bands_.cend() || bands->size != size) {
        DrawPart(painter, image, rect, shown);  // enlarged as it is drawn
        return;
    }
    // The bands in view, 1:1; one not scaled yet enlarged as it is drawn.
    const int first =
        static_cast<int>((shown.top() - rect.top()) * ratio) / ReadingLoader::kBandHeight;
    const int last = static_cast<int>(std::ceil((shown.bottom() - rect.top()) * ratio) - 1) /
                     ReadingLoader::kBandHeight;
    for (int band = std::max(first, 0); band <= last; ++band) {
        const QRect part = ReadingLoader::GetBandRect(size, band);
        if (part.isEmpty()) {
            continue;
        }
        const QRectF place(rect.left(), rect.top() + part.top() / ratio, rect.width(),
                           part.height() / ratio);
        const auto scaled = bands->images.constFind(band);
        if (scaled != bands->images.cend()) {
            DrawUnscaled(painter, place.topLeft(), *scaled);
        } else {
            DrawPart(painter, image, rect, place.intersected(shown));
        }
    }
}

void ReadingPanel::DrawPart(QPainter& painter, const QImage& image, const QRectF& rect,
                            const QRectF& part) const
{
    if (part.isEmpty()) {
        return;
    }
    const qreal sx = image.width() / rect.width();
    const qreal sy = image.height() / rect.height();
    const QRectF source((part.left() - rect.left()) * sx, (part.top() - rect.top()) * sy,
                        part.width() * sx, part.height() * sy);
    painter.save();
    painter.setRenderHint(QPainter::SmoothPixmapTransform,
                          loader_.GetInterpolation() != Interpolation::NearestNeighbor);
    painter.drawImage(part, image, source);
    painter.restore();
}

int ReadingPanel::GetEndHeight() const
{
    return qRound(QFontMetricsF(font()).height() * kEndLines * GetRatio());
}

void ReadingPanel::DrawEnd(QPainter& painter, const PageColors& colors) const
{
    if (pages_.isEmpty()) {
        return;
    }
    const qreal ratio = GetRatio();
    const QRectF rect(0, static_cast<qreal>(layout_.GetEndTop() - GetDrawnScroll()) / ratio,
                      GetViewRect().width(), layout_.GetOptions().end_height / ratio);
    if (!rect.intersects(GetShownRect())) {
        return;
    }
    painter.save();
    painter.setPen(colors.text);
    painter.drawText(rect, Qt::AlignCenter | Qt::TextWordWrap, GetEndText());
    painter.restore();
}

void ReadingPanel::DrawPull(QPainter& painter, const PageColors& colors) const
{
    const qint64 shift = pull_shown_.shift;
    if (shift == 0 || pages_.isEmpty()) {
        return;
    }
    const qreal ratio = GetRatio();
    const qreal width = GetViewRect().width();
    const qreal height = static_cast<qreal>(std::abs(shift)) / ratio;
    // Exposed (on the background drawn already): below the end block pulled
    // up past it, above the first page pulled down before it.
    const qreal top = shift > 0 ? static_cast<qreal>(layout_.GetHeight() - GetDrawnScroll()) / ratio
                                : static_cast<qreal>(-GetDrawnScroll()) / ratio - height;
    const QRectF exposed(0, top, width, height);
    if (!exposed.intersects(GetShownRect())) {
        return;
    }
    const QFontMetricsF metrics(font());
    const qreal line = metrics.height();
    const QSizeF bar(std::min(line * kPullBarLines, width * kPullBarMaxWidth),
                     std::max(kPullBarMinHeight, line / 5));
    // The bar in the middle; before the first page, where it goes above it.
    const QString text = shift < 0 ? GetStartText() : QString();
    const qreal text_width = std::max(width - 2 * line, line);
    const qreal text_height = text.isEmpty()
                                  ? 0.0
                                  : metrics
                                        .boundingRect(QRectF(0, 0, text_width, line),
                                                      Qt::AlignHCenter | Qt::TextWordWrap, text)
                                        .height();
    const qreal block = text.isEmpty() ? bar.height() : text_height + line / 2 + bar.height();
    const qreal block_top = exposed.center().y() - block / 2;
    painter.save();
    painter.setClipRect(exposed, Qt::IntersectClip);
    if (!text.isEmpty()) {
        painter.setPen(colors.text);
        painter.drawText(QRectF((width - text_width) / 2, block_top, text_width, text_height),
                         Qt::AlignHCenter | Qt::TextWordWrap, text);
    }
    const QRectF bar_rect(QPointF((width - bar.width()) / 2, block_top + block - bar.height()),
                          bar);
    const qreal radius = bar.height() / 2;
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(Qt::NoPen);
    QColor track = colors.text;
    track.setAlphaF(kPullTrackOpacity);
    painter.setBrush(track);
    painter.drawRoundedRect(bar_rect, radius, radius);
    // How far it is pulled, in the theme's accent, its end straight.
    painter.setClipRect(QRectF(bar_rect.topLeft(),
                               QSizeF(bar_rect.width() * pull_shown_.progress, bar_rect.height())),
                        Qt::IntersectClip);
    painter.setBrush(palette().color(QPalette::Accent));
    painter.drawRoundedRect(bar_rect, radius, radius);
    painter.restore();
}

void ReadingPanel::DrawBlock(QPainter& painter, int index, const QRectF& rect,
                             const PageColors& colors) const
{
    painter.save();
    painter.fillRect(rect, colors.block);
    QColor ink = colors.text;
    ink.setAlphaF(0.5);
    painter.setPen(ink);
    QFont font = painter.font();
    if (font.pointSizeF() > 0) {
        font.setPointSizeF(font.pointSizeF() * 1.5);
    } else if (font.pixelSize() > 0) {
        font.setPixelSize(font.pixelSize() * 3 / 2);
    }
    painter.setFont(font);
    // Within the part of the block in view, so that a tall page's number
    // shows wherever it is scrolled to.
    const QRectF shown = rect.intersected(GetShownRect());
    painter.drawText(shown, Qt::AlignCenter, QString::number(index + 1));
    painter.restore();
}

}  // namespace tsuzuku
